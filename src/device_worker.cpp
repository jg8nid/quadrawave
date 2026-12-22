#include "device_worker.hpp"
#include "sigmf_recorder.hpp"
#include "device_profile.hpp"
#include "am_demod.hpp"
#include "af_output.hpp"
#include <exception>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace qw {
namespace {
using Clock = std::chrono::steady_clock;
struct DemodConfig {
    std::string sink;
    double bandwidth;
};
class IqSession {
public:
    IqQueue queue;
    std::atomic<std::uint64_t> consumed{0};
    std::atomic<double> rms{0};
    std::atomic<float>& volume;
    std::atomic<std::shared_ptr<const DemodConfig>> config;
    DemodStatus demodStatus() const { std::lock_guard lock(mutex_); return status_; }
    explicit IqSession(std::atomic<float>& level): volume(level), consumer_([this] {
        std::unique_ptr<AmDemod> am;
        std::unique_ptr<AfOutput> audio;
        std::shared_ptr<const DemodConfig> current;
        double rate=0, offset=0;
        std::uint64_t expected=0;
        while (const auto* block = queue.waitRead()) {
            double power = 0;
            for (std::size_t i = 0; i < block->count; ++i)
                power += static_cast<double>(std::norm(block->samples[i]));
            rms.store(std::sqrt(power / static_cast<double>(block->count)), std::memory_order_relaxed);
            consumed.fetch_add(block->count, std::memory_order_relaxed);
            try {
                auto next = config.load();
                if(next != current) {
                    am.reset(); audio.reset(); current=std::move(next);
                    { std::lock_guard lock(mutex_); status_={}; }
                    if(current) {
                        am=std::make_unique<AmDemod>();
                        audio=std::make_unique<AfOutput>(current->sink);
                        rate=0;
                    }
                }
                if(am && audio) {
                    const double newOffset=block->receiveHz-block->centerHz;
                    if(rate!=block->sampleRateHz || offset!=newOffset || block->discontinuity ||
                        expected!=block->firstSample) {
                        rate=block->sampleRateHz; offset=newOffset;
                        am->configure(rate,offset,current->bandwidth);
                    }
                    expected=block->firstSample+block->count;
                    const auto samples=am->process(std::span(block->samples).first(block->count));
                    audio->enqueue(samples,volume.load());
                    const auto af=audio->status();
                    double sum=0;
                    for(float sample:samples) sum+=static_cast<double>(sample)*static_cast<double>(sample);
                    { std::lock_guard lock(mutex_);
                      status_={af.error.empty(),af.frames,af.dropped,
                          samples.empty()?0:std::sqrt(sum/static_cast<double>(samples.size())),af.error}; }
                    if(!af.error.empty()) { am.reset(); audio.reset(); }
                }
            } catch(const std::exception& e) {
                am.reset(); audio.reset();
                std::lock_guard lock(mutex_); status_.active=false; status_.error=e.what();
            } catch(...) {
                am.reset(); audio.reset();
                std::lock_guard lock(mutex_); status_.active=false; status_.error="Unknown AM error";
            }
            queue.releaseRead();
        }
        audio.reset();
        std::lock_guard lock(mutex_); status_.active=false;
    }) {}
    ~IqSession() { finish(); }
    void finish() {
        if (consumer_.joinable()) { queue.finish(); consumer_.join(); }
    }
private:
    mutable std::mutex mutex_;
    DemodStatus status_;
    std::jthread consumer_;
};
}

DeviceWorker::DeviceWorker(Callback callback)
    : callback_(std::move(callback)), thread_([this](std::stop_token stop) { run(stop); }) {}
DeviceWorker::~DeviceWorker() {
    thread_.request_stop();
    ready_.notify_all();
    thread_.join(); // Backend is destroyed on its owning thread before shutdown completes.
}
void DeviceWorker::submit(Command command) {
    std::lock_guard lock(mutex_);
    if (pending_) throw std::logic_error("A device command is already queued");
    pending_ = std::move(command);
    ready_.notify_one();
}
StreamStatus DeviceWorker::streamStatus() const {
    std::lock_guard lock(statusMutex_);
    return streamStatus_;
}
void DeviceWorker::run(std::stop_token stop) {
    std::unique_ptr<Backend> backend;
    std::vector<DeviceInfo> devices;
    bool opened = false;
    std::shared_ptr<const DemodConfig> demodConfig;
    std::string profileId;
    std::optional<Snapshot> cachedSnapshot;
    TuningController tuning;
    std::unique_ptr<IqSession> session;
    std::unique_ptr<SigmfRecorder> recorder;
    IqBlock discard;
    StreamStatus status;
    bool gap = false;
    auto started = Clock::now();
    auto lastReport = started;
    std::uint64_t lastReceived = 0;
    auto publish = [&](Clock::time_point now = Clock::now()) {
        if (session) {
            status.consumed = session->consumed.load(std::memory_order_relaxed);
            status.rms = session->rms.load(std::memory_order_relaxed);
            status.demod = session->demodStatus();
            status.elapsedSeconds = std::chrono::duration<double>(now - started).count();
            if (status.elapsedSeconds > 0)
                status.averageRate = static_cast<double>(status.received) / status.elapsedSeconds;
            const auto elapsed = std::chrono::duration<double>(now - lastReport).count();
            if (elapsed >= 0.25) {
                status.measuredRate = static_cast<double>(status.received - lastReceived) / elapsed;
                lastReceived = status.received;
                lastReport = now;
            }
        }
        if (recorder) status.recording = recorder->status();
        status.demodRequested = session && static_cast<bool>(demodConfig);
        std::lock_guard lock(statusMutex_);
        streamStatus_ = status;
    };
    auto halt = [&] {
        if (!session) return;
        const auto ended = Clock::now();
        std::exception_ptr failure;
        try { backend->stopStream(); } catch (...) { failure = std::current_exception(); }
        if (recorder) { recorder->finish(); recorder->join(); }
        session->config.store({});
        session->finish();
        status.active = false;
        publish(ended); // Preserve final counters; do not include teardown time.
        session.reset();
        status.demodRequested=false;
        publish(ended);

        if (failure) std::rethrow_exception(failure);
    };
    auto startIq = [&] {
        if (session) return;
        if (!opened || !cachedSnapshot) throw std::logic_error("No open device");
        const auto& caps = cachedSnapshot->tuning;
        if (!caps.centerHz || !std::isfinite(*caps.centerHz) ||
            !caps.sampleRateHz || !std::isfinite(*caps.sampleRateHz) || *caps.sampleRateHz <= 0)
            throw std::logic_error("IQ center and a valid sample rate are required");
        auto next = std::make_unique<IqSession>(volume_);
        backend->startStream();
        session = std::move(next);
        session->config.store(demodConfig);
        status = {};
        status.active = true;
        gap = false;
        started = Clock::now();
        lastReport = started;
        lastReceived = 0;
        publish();
    };
    while (!stop.stop_requested()) {
        std::optional<Command> command;
        {
            std::unique_lock lock(mutex_);
            if (!session && !ready_.wait(lock, stop, [this] { return pending_.has_value(); })) break;
            if (stop.stop_requested()) break;
            command = std::move(pending_);
            pending_.reset();
        }
        if (!command) {
            try {
                auto* slot = session->queue.tryWrite();
                auto& block = slot ? *slot : discard;
                const auto result = backend->readStream(block.samples);
                switch (result.kind) {
                case ReadKind::Timeout: ++status.timeouts; break;
                case ReadKind::Empty: ++status.zeroReads; break;
                case ReadKind::Overflow: ++status.overflows; gap = true; if (recorder) recorder->finish("Hardware overflow"); break;
                case ReadKind::Corruption: ++status.corruptions; gap = true; if (recorder) recorder->finish("Hardware data corruption"); break;
                case ReadKind::Samples:
                    if (result.count == 0 || result.count > block.samples.size())
                        throw std::runtime_error("Invalid IQ block size");
                    block.count = result.count;
                    block.firstSample = status.received;
                    block.centerHz = *cachedSnapshot->tuning.centerHz;
                    block.receiveHz = tuning.state().receiveHz.value_or(block.centerHz);
                    block.sampleRateHz = *cachedSnapshot->tuning.sampleRateHz;
                    block.hardwareTimeNs = result.hardwareTimeNs;
                    block.discontinuity = gap;
                    status.received += result.count;
                    if (recorder) recorder->enqueue(block); // Before DSP queue publication/reuse.
                    if (slot) { session->queue.publish(); gap = false; }
                    else { status.queueDropped += result.count; gap = true; }
                    if (result.endAbrupt) { ++status.overflows; gap = true; if (recorder) recorder->finish("Hardware overflow after block"); }
                    if (result.endBurst) throw std::runtime_error("RX stream ended unexpectedly");
                    break;
                }
                if (Clock::now() - lastReport >= std::chrono::milliseconds(250)) publish();
            } catch (...) {
                try { throw; }
                catch (const std::exception& e) { status.error = e.what(); }
                catch (...) { status.error = "Unknown IQ stream error"; }
                if (recorder) recorder->finish(status.error);
                demodConfig.reset();
                try { halt(); }
                catch (const std::exception& e) { status.error += std::string("; stop: ") + e.what(); }
                catch (...) { status.error += "; stream cleanup failed"; }
                publish();
            }
            continue;
        }
        Reply reply;
        bool refresh = true;
        bool resetTuning = false;
        bool refreshLive = false;
        bool restoreProfile = false;
        std::optional<TuningPlan> pendingTune;
        try {
            if (!backend) backend = makeBackend();
            const bool recordingBusy = recorder && recorder->status().busy();
            if (session && (command->operation == Operation::Write || command->operation == Operation::SelectChannel)) {
                const bool live = command->operation == Operation::Write && cachedSnapshot &&
                    std::any_of(cachedSnapshot->settings.begin(), cachedSnapshot->settings.end(), [&](const Setting& setting) {
                        return setting.id == command->id && setting.changePolicy == ChangePolicy::Live;
                    });
                if (live) { refresh=false; refreshLive=true; }
                else {
                    if(recordingBusy) { refresh=false; throw std::logic_error("Stop SigMF recording before changing this receiver setting"); }
                    halt();
                }
            }
            switch (command->operation) {
            case Operation::StartRecording:
                refresh = false;
                if (!opened || !cachedSnapshot) throw std::logic_error("No open device");
                if (recorder && recorder->status().busy()) throw std::logic_error("Recording is already active or finalizing");
                if (command->value.empty()) throw std::logic_error("Select a recording directory");
                if(!session) throw std::logic_error("IQ stream is not active; close and reopen the receiver");
                recorder = std::make_unique<SigmfRecorder>(command->value, cachedSnapshot->deviceName,
                    *cachedSnapshot->tuning.sampleRateHz, *cachedSnapshot->tuning.centerHz);
                publish();
                break;
            case Operation::StopRecording:
                refresh = false;
                if (recorder) recorder->finish();
                publish();
                break;
            case Operation::StartDemod:
                refresh=false;
                if(!session) throw std::logic_error("No active IQ stream");
                if(!std::isfinite(command->bandwidthHz) || command->bandwidthHz<2000 || command->bandwidthHz>12000 ||
                    !tuning.state().usableHalfWidthHz || !tuning.state().offsetHz ||
                    std::abs(*tuning.state().offsetHz)+command->bandwidthHz/2>*tuning.state().usableHalfWidthHz)
                    throw std::logic_error("AM passband is outside the usable IQ band");
                setVolume(command->volume);
                demodConfig=std::make_shared<DemodConfig>(DemodConfig{command->value,command->bandwidthHz});
                session->config.store(demodConfig);
                break;
            case Operation::StopDemod:
                refresh=false; demodConfig.reset();
                if(session) session->config.store({});
                break;
            case Operation::Scan:
                if (opened) throw std::logic_error("Close the device before scanning");
                devices.clear();
                devices = backend->scan();
                break;
            case Operation::Open:
                if (opened) throw std::logic_error("A device is already open");
                backend->open(command->index);
                opened = true;
                profileId = devices.at(command->index).profileId;
                restoreProfile = true;
                recorder.reset();
                demodConfig.reset();
                status = {}; lastReceived = 0; lastReport = Clock::now(); publish();
                resetTuning = true;
                break;
            case Operation::Close:
                demodConfig.reset();
                try { halt(); }
                catch (...) { opened = false; try { backend->close(); } catch (...) {} throw; }
                opened = false;
                backend->close();
                break;
            case Operation::SelectChannel:
                if (!opened) throw std::logic_error("No open device");
                backend->selectChannel(command->index);
                resetTuning = true;
                restoreProfile = true;
                break;
            case Operation::Write:
                if (!opened) throw std::logic_error("No open device");
                backend->write(command->id, command->value);
                break;
            case Operation::Tune:
            case Operation::CenterOnReceive: {
                if (!opened) throw std::logic_error("No open device");
                // Planning failures and in-band requests must not call the SDR.
                refresh = false;
                const bool forceCenter = command->operation == Operation::CenterOnReceive;
                if (forceCenter && !tuning.state().receiveHz) throw std::logic_error("No receive frequency is known");
                const double target = forceCenter ? *tuning.state().receiveHz : command->receiveHz;
                auto plan = tuning.plan(target, forceCenter);
                if(demodConfig && !plan.newCenterHz && tuning.state().centerHz && tuning.state().usableHalfWidthHz &&
                    std::abs(target-*tuning.state().centerHz)+demodConfig->bandwidth/2>*tuning.state().usableHalfWidthHz) {
                    plan=tuning.plan(target,true);
                    if(!plan.newCenterHz) throw std::logic_error("AM passband is outside the usable IQ band");
                }
                if (plan.newCenterHz) {
                    if(recordingBusy) throw std::logic_error("Stop SigMF recording before changing the IQ center");
                    refresh = true;
                    halt(); // Always re-query even if a driver setter fails.
                    backend->setCenterFrequency(*plan.newCenterHz);
                    pendingTune = plan;
                } else tuning.commit(plan);
                break;
            }
            }
        } catch (const std::exception& e) { reply.error = e.what(); }
        catch (...) { reply.error = "Unknown device error"; }
        if (refreshLive) {
            // Even if the setter failed after partially changing hardware, try
            // to read back the actual gain. Do not tear down a working stream.
            try { backend->refreshLiveSettings(*cachedSnapshot); }
            catch (const std::exception& e) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += e.what();
            } catch (...) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += "Unable to read back live receiver settings";
            }
        }
        reply.devices = devices;
        if (opened && refresh) {
            try {
                cachedSnapshot = backend->snapshot();
                if (restoreProfile) {
                    if (command->operation == Operation::Open) {
                        const auto channel = savedChannel(profileId);
                        if (channel && *channel < cachedSnapshot->channelCount && *channel != cachedSnapshot->channel) {
                            try { backend->selectChannel(*channel); }
                            catch (const std::exception& e) { cachedSnapshot->warnings.push_back(std::string("Restore RX channel: ") + e.what()); }
                            catch (...) { cachedSnapshot->warnings.push_back("Restore RX channel: failed"); }
                            auto warnings = std::move(cachedSnapshot->warnings);
                            cachedSnapshot = backend->snapshot();
                            cachedSnapshot->warnings.insert(cachedSnapshot->warnings.end(), warnings.begin(), warnings.end());
                        }
                    }
                    restoreDeviceProfile(*backend, *cachedSnapshot, profileId);
                    auto warnings = std::move(cachedSnapshot->warnings);
                    cachedSnapshot = backend->snapshot(); // Actual settings after restore.
                    cachedSnapshot->warnings.insert(cachedSnapshot->warnings.end(), warnings.begin(), warnings.end());
                }
                tuning.synchronize(cachedSnapshot->tuning, resetTuning);
            } catch (const std::exception& e) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += e.what();
                opened = false;
                try { backend->close(); } catch (...) {}
            } catch (...) {
                reply.error += "\nUnable to query device";
                opened = false;
                try { backend->close(); } catch (...) {}
            }
            if (opened && pendingTune && reply.error.empty()) {
                try { tuning.commit(*pendingTune); }
                catch (const std::exception& e) { reply.error = e.what(); }
            }
        }
        if (opened && !session && refresh) {
            try { startIq(); }
            catch (const std::exception& e) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += e.what(); opened=false; demodConfig.reset();
                try { backend->close(); } catch (...) {}
            }
        }
        if (opened) {
            reply.profileId = profileId;
            reply.saveProfile = cachedSnapshot && reply.error.empty() &&
                (command->operation == Operation::Write || command->operation == Operation::Tune ||
                 command->operation == Operation::CenterOnReceive || command->operation == Operation::SelectChannel);
            reply.device = cachedSnapshot;
            reply.tuning = tuning.state();
        } else {
            cachedSnapshot.reset();
            tuning.synchronize({}, true);
        }
        publish();
        if (!stop.stop_requested()) callback_(std::move(reply));
    }
    try { halt(); } catch (...) {}
}
}
