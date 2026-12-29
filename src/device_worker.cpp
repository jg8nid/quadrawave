// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_worker.hpp"
#include "demod_bandwidth.hpp"
#include "iq_level.hpp"
#include "sigmf_recorder.hpp"
#include "audio_recorder.hpp"
#include "sigmf_backend.hpp"
#include "device_profile.hpp"
#include "am_demod.hpp"
#include "fm_demod.hpp"
#include "ssb_demod.hpp"
#include "cw_demod.hpp"
#include "ecss_demod.hpp"
#include "af_output.hpp"
#include "dsp_agc.hpp"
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
    std::uint64_t generation=0, sinkRevision=0;
    DemodMode mode=DemodMode::AM;
    double deemphasisUs=50;
    EcssSideband ecssSideband=EcssSideband::Both;
    double ssbLowCut=ssbLowCutHz;
};
OffsetPolicy offsetPolicy(const Command& command,const std::shared_ptr<const DemodConfig>& active) {
    const auto mode=active?active->mode:command.mode;
    const double width=active?active->bandwidth:command.bandwidthHz;
    const double low=active?active->ssbLowCut:command.ssbLowCut;
    const auto side=active?active->ecssSideband:command.ecssSideband;
    OffsetPolicy policy;policy.mode=command.offsetMode;policy.fixedHz=command.fixedOffsetHz;
    if(mode==DemodMode::USB){policy.passbandLowHz=low;policy.passbandHighHz=low+width;}
    else if(mode==DemodMode::LSB){policy.passbandLowHz=-low-width;policy.passbandHighHz=-low;}
    else if(mode==DemodMode::ECSS && side==EcssSideband::Upper){policy.passbandLowHz=0;policy.passbandHighHz=width/2;}
    else if(mode==DemodMode::ECSS && side==EcssSideband::Lower){policy.passbandLowHz=-width/2;policy.passbandHighHz=0;}
    else {policy.passbandLowHz=-width/2;policy.passbandHighHz=width/2;}
    return policy;
}
class IqSession {
public:
    IqQueue queue;
    std::atomic<std::uint64_t> consumed{0};
    std::atomic<float>& volume;
    std::atomic<double>& squelch;
    std::atomic<double>& cwPitch;
    DspAgcSettings& dspAgc;
    std::atomic<std::shared_ptr<const DemodConfig>> config;
    std::atomic<std::shared_ptr<AudioRecorder>> audioRecording;
    DemodStatus demodStatus() const { std::lock_guard lock(mutex_); return status_; }
    explicit IqSession(std::atomic<float>& level,std::atomic<double>& sql,std::atomic<double>& pitch,DspAgcSettings& agc,
        std::atomic<std::shared_ptr<const SpectrumFrame>>& spectrum,
        std::atomic<std::shared_ptr<const SpectrumConfig>>& spectrumConfig,
        std::atomic<std::shared_ptr<const SpectrumFrame>>& demodSpectrum,
        std::atomic<std::shared_ptr<const SpectrumConfig>>& demodSpectrumConfig,
        std::atomic<std::uint64_t>& demodEpoch,std::atomic<bool>& demodEnabled,
        std::atomic<std::shared_ptr<const AfFilterConfig>>& filterConfig,const AfSinkFactory& audioFactory)
        : volume(level), squelch(sql), cwPitch(pitch), dspAgc(agc), spectrumWorker_(spectrumConfig,spectrum),
          demodSpectrumWorker_(demodSpectrumConfig,demodSpectrum),consumer_([this,&audioFactory,&demodSpectrum,&demodEpoch,&demodEnabled,&filterConfig] {
        std::unique_ptr<Demodulator> demod;
        std::unique_ptr<AfOutput> audio;
        DspAgc afAgc;AfFilter afFilter;std::vector<float> output;
        std::shared_ptr<const DemodConfig> current;
        double rate=0, offset=0,observedPitch=-1;
        std::uint64_t expected=0,observed=0,epoch=++demodEpoch;
        IqBlock observation;
        const auto resetObservation=[&] {epoch=++demodEpoch;observed=0;demodSpectrum.store({});};
        while (const auto* block = queue.waitRead()) {
            consumed.fetch_add(block->count, std::memory_order_relaxed);
            spectrumWorker_.submit(*block); // Non-blocking display-only copy.
            try {
                auto next = config.load();
                if(next != current) {
                    if(next && current && next->generation==current->generation && demod && audio) {
                        // Live changes preserve the mixer, decimation and audio SRC.
                        if((next->bandwidth!=current->bandwidth || next->ssbLowCut!=current->ssbLowCut) && rate!=0 &&
                            rate==block->sampleRateHz && offset==block->receiveHz-block->centerHz) {
                            if(isSsb(next->mode))demod->setSsbPassband(next->bandwidth,next->ssbLowCut);
                            else if(next->bandwidth!=current->bandwidth)demod->setBandwidth(next->bandwidth);
                        }
                        if(next->ecssSideband!=current->ecssSideband) demod->setEcssSideband(next->ecssSideband);
                        if(next->bandwidth!=current->bandwidth || next->ssbLowCut!=current->ssbLowCut || next->ecssSideband!=current->ecssSideband) resetObservation();
                        if(next->deemphasisUs!=current->deemphasisUs) demod->setFmDeemphasis(next->deemphasisUs);
                        if(next->sinkRevision!=current->sinkRevision)
                            audio->setSink(next->sink); // AF worker reconnects asynchronously.
                        current=std::move(next);
                    } else {
                        demod.reset(); audio.reset(); current=std::move(next);resetObservation();
                        { std::lock_guard lock(mutex_); status_={}; }
                        if(current) {
                            if(isFm(current->mode))
                                demod=std::make_unique<FmDemod>(current->mode==DemodMode::BroadcastFmStereo,current->deemphasisUs);
                            else if(current->mode==DemodMode::NBFM) demod=std::make_unique<NbfmDemod>();
                            else if(isSsb(current->mode)) {demod=std::make_unique<SsbDemod>(current->mode==DemodMode::USB);demod->setSsbLowCut(current->ssbLowCut);}
                            else if(current->mode==DemodMode::ECSS) demod=std::make_unique<EcssDemod>(current->ecssSideband);
                            else if(current->mode==DemodMode::CW) demod=std::make_unique<CwDemod>();
                            else demod=std::make_unique<AmDemod>();
                            audio=std::make_unique<AfOutput>(current->sink,demod->channels(),audioFactory);
                            rate=0;
                        }
                    }
                }
                if(demod && audio) {
                    const double newOffset=block->receiveHz-block->centerHz;
                    if(rate!=0 && (block->discontinuity || expected!=block->firstSample))
                        if(auto rec=audioRecording.load()) rec->finish("IQ discontinuity");
                    if(rate!=block->sampleRateHz || offset!=newOffset || block->discontinuity ||
                        expected!=block->firstSample) {
                        rate=block->sampleRateHz; offset=newOffset;
                        demod->configureWithSsbLowCut(rate,offset,current->bandwidth,current->ssbLowCut);
                        resetObservation();afAgc.reset();afFilter.reset();
                    }
                    expected=block->firstSample+block->count;
                    demod->setSquelch(squelch.load());
                    if(current->mode==DemodMode::CW) {
                        const double pitchValue=cwPitch.load();demod->setCwPitch(pitchValue);
                        if(pitchValue!=observedPitch) {observedPitch=pitchValue;resetObservation();}
                    }
                    demod->setAudioCorrectionPpm(audio->status().correctionPpm);
                    const auto agcMode=dspAgc[static_cast<std::size_t>(current->mode)].load();
                    const bool carrierAgc=current->mode==DemodMode::AM || current->mode==DemodMode::ECSS;
                    if(carrierAgc) demod->setDspAgcMode(agcMode);
                    const auto raw=demod->process(std::span(block->samples).first(block->count));
                    const auto observedSamples=demod->demodSignal();
                    if(demodEnabled.load() && !observedSamples.empty()) {
                        if(epoch!=demodEpoch.load()) {epoch=demodEpoch.load();observed=0;}
                        observation.count=observedSamples.size();observation.firstSample=observed;
                        observation.centerHz=static_cast<double>(epoch);observation.sampleRateHz=demod->demodSignalRate();observation.discontinuity=false;
                        for(std::size_t i=0;i<observedSamples.size();++i)observation.samples[i]={observedSamples[i],0};
                        demodSpectrumWorker_.submit(observation);observed+=observedSamples.size();
                    }
                    const auto filtered=afFilter.process(raw,demod->channels(),*filterConfig.load());
                    const auto samples=afAgc.process(filtered,demod->channels(),carrierAgc?DspAgcMode::Off:agcMode,demod->squelchOpen());
                    applyAfVolume(samples,volume.load(),output);
                    if(auto rec=audioRecording.load()) rec->enqueue(output,demod->channels());
                    audio->enqueue(output,1.0f);
                    const auto af=audio->status();
                    double sum=0;
                    for(float sample:samples) sum+=static_cast<double>(sample)*static_cast<double>(sample);
                    { std::lock_guard lock(mutex_);
                      status_={true,af.frames,af.dropped,
                          samples.empty()?0:std::sqrt(sum/static_cast<double>(samples.size())),{},af.error,
                          af.switching,current->bandwidth,current->sink,current->mode,demod->pilotLocked(),demod->squelchOpen(),demod->channelPowerDbfs(),agcMode,carrierAgc?demod->carrierAgcGainDb():afAgc.gainDb(),demod->carrierLocked(),current->ecssSideband,demod->carrierOffsetHz(),demod->carrierHoldover(),af.correctionPpm,af.queuedMs,af.underruns,af.sroActive,current->deemphasisUs,demod->signalPowerDbfs(),current->ssbLowCut}; }
                }
            } catch(const std::exception& e) {
                if(auto rec=audioRecording.load())rec->finish(std::string("Demodulation error: ")+e.what());
                demod.reset(); audio.reset();resetObservation();
                std::lock_guard lock(mutex_); status_.active=false; status_.error=e.what();
            } catch(...) {
                if(auto rec=audioRecording.load())rec->finish("Unknown demodulation error");
                demod.reset(); audio.reset();resetObservation();
                std::lock_guard lock(mutex_); status_.active=false; status_.error="Unknown demodulation error";
            }
            queue.releaseRead();
        }
        audio.reset();
        std::lock_guard lock(mutex_); status_.active=false;
    }) {}
    ~IqSession() { finish(); }
    void finish() {
        if (consumer_.joinable()) { queue.finish(); consumer_.join(); }
        spectrumWorker_.finish();demodSpectrumWorker_.finish();
    }
private:
    mutable std::mutex mutex_;
    DemodStatus status_;
    SpectrumWorker spectrumWorker_;
    SpectrumWorker demodSpectrumWorker_;
    std::jthread consumer_;
};
}

DeviceWorker::DeviceWorker(Callback callback,AfSinkFactory audioFactory,BackendFactory backendFactory)
    : callback_(std::move(callback)), audioFactory_(std::move(audioFactory)), backendFactory_(std::move(backendFactory)), thread_([this](std::stop_token stop) { run(stop); }) {}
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
    std::unique_ptr<Backend> physicalBackend;
    bool replaying=false;
    std::vector<DeviceInfo> devices;
    bool opened = false;
    std::shared_ptr<const DemodConfig> demodConfig;
    std::uint64_t demodGeneration=0;
    std::string profileId;
    std::string resumeProfileId;
    std::optional<double> resumeReceiveHz;
    std::optional<Snapshot> cachedSnapshot;
    TuningController tuning;
    std::unique_ptr<IqSession> session;
    std::unique_ptr<SigmfRecorder> recorder;
    std::shared_ptr<AudioRecorder> audioRecorder;
    IqBlock discard;
    StreamStatus status;
    bool gap = false;
    auto started = Clock::now();
    auto lastReport = started;
    auto lastStatus = started;
    auto lastLevel = started;
    IqLevelMeter iqLevel;
    std::uint64_t lastReceived = 0;
    auto publish = [&](Clock::time_point now = Clock::now()) {
        lastStatus=now;
        if (session) {
            status.consumed = session->consumed.load(std::memory_order_relaxed);
            if(now-lastLevel>=std::chrono::milliseconds(250)) {
                const auto level=iqLevel.take(now);
                status.iqLevelAvailable=level.has_value();
                if(level) {status.rms=level->rms;status.iqPeak=level->peak;}
                lastLevel=now;
            }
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
        if (audioRecorder) status.audioRecording = audioRecorder->status();
        status.demodRequested = session && static_cast<bool>(demodConfig);
        std::lock_guard lock(statusMutex_);
        streamStatus_ = status;
    };
    auto halt = [&](bool drain=false, bool preserveAudioRecording=false) {
        if (!session) return;
        const auto ended = Clock::now();
        std::exception_ptr failure;
        try { backend->stopStream(); } catch (...) { failure = std::current_exception(); }
        if (recorder) { recorder->finish(); recorder->join(); }
        if(!drain) session->config.store({});
        session->finish();
        if(audioRecorder) {
            if(!preserveAudioRecording) {audioRecorder->finish();audioRecorder->join();}
            session->audioRecording.store({});
        }
        spectrum_.store({});demodSpectrum_.store({});++demodSpectrumEpoch_;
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
        auto next = std::make_unique<IqSession>(volume_,squelch_,cwPitch_,dspAgc_,spectrum_,spectrumConfig_,demodSpectrum_,demodSpectrumConfig_,demodSpectrumEpoch_,demodSpectrumEnabled_,afFilter_,audioFactory_);
        backend->startStream();
        session = std::move(next);
        session->config.store(demodConfig);
        if(audioRecorder && audioRecorder->status().busy()) session->audioRecording.store(audioRecorder);
        status = {};
        status.active = true;
        gap = false;
        started = Clock::now();
        lastLevel=started;
        iqLevel=IqLevelMeter{};
        lastReport = started;
        lastReceived = 0;
        publish();
    };
    const auto planForReceive = [&](double hz,bool force,OffsetPolicy policy) {
        if(replaying || !backend || !cachedSnapshot) return tuning.plan(hz,force,policy);
        auto planner=tuning;
        planner.synchronize(backend->tuningCapabilitiesForReceive(cachedSnapshot->tuning,hz));
        return planner.plan(hz,force,policy);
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
                // A file has no hardware clock forcing samples to be dropped.
                // Apply backpressure rather than skipping recorded samples.
                if(replaying && !slot) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); continue; }
                auto& block = slot ? *slot : discard;
                const auto result = backend->readStream(block.samples);
                if(result.rtlTimestampWorkaround) status.rtlTimestampWorkaround=true;
                switch (result.kind) {
                case ReadKind::EndOfStream:
                    if(!replaying) throw std::runtime_error("Unexpected end of RX stream");
                    if(playbackRepeat_.load() && status.received>0) {
                        halt(true,true);
                        startIq();
                    } else {
                        halt(true);
                        demodConfig.reset();
                        status.playbackEnded=true;
                        publish();
                    }
                    break;
                case ReadKind::Timeout: ++status.timeouts; break;
                case ReadKind::Empty: ++status.zeroReads; break;
                case ReadKind::Overflow: ++status.overflows; gap = true; if (recorder) recorder->finish("Hardware overflow"); break;
                case ReadKind::Corruption: ++status.corruptions; gap = true; if (recorder) recorder->finish("Hardware data corruption"); break;
                case ReadKind::Samples:
                    if (result.count == 0 || result.count > block.samples.size())
                        throw std::runtime_error("Invalid IQ block size");
                    block.count = result.count;
                    iqLevel.add(std::span<const IqSample>(block.samples.data(),result.count));
                    block.firstSample = status.received;
                    block.centerHz = *cachedSnapshot->tuning.centerHz;
                    block.receiveHz = tuning.state().receiveHz.value_or(block.centerHz);
                    block.sampleRateHz = *cachedSnapshot->tuning.sampleRateHz;
                    block.hardwareTimeNs = result.hardwareTimeNs;
                    block.rtlTimestampWorkaround = result.rtlTimestampWorkaround;
                    block.discontinuity = gap;
                    status.received += result.count;
                    if (recorder) recorder->enqueue(block); // Before DSP queue publication/reuse.
                    if (slot) { session->queue.publish(); gap = false; }
                    else { status.queueDropped += result.count; gap = true; }
                    if (result.endAbrupt) { ++status.overflows; gap = true; if (recorder) recorder->finish("Hardware overflow after block"); }
                    if (result.endBurst) throw std::runtime_error("RX stream ended unexpectedly");
                    break;
                }
                if (Clock::now() - lastStatus >= std::chrono::milliseconds(75)) publish();
            } catch (...) {
                try { throw; }
                catch (const std::exception& e) { status.error = e.what(); }
                catch (...) { status.error = "Unknown IQ stream error"; }
                if (recorder) recorder->finish(status.error);
                if (audioRecorder) audioRecorder->finish(status.error);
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
        bool appliedOffsetOnOpen=false;
        bool offsetRetunedForDemod=false;
        std::optional<TuningPlan> pendingTune;
        std::optional<OffsetPolicy> pendingOffsetPolicy;
        std::shared_ptr<DemodConfig> pendingBookmarkConfig;
        std::optional<double> restoredReceiveHz;
        try {
            if (!backend && command->operation!=Operation::OpenSigmf) backend = backendFactory_ ? backendFactory_() : makeBackend();
            if(opened && backend && tuning.state().receiveHz) backend->setReceiveFrequencyHint(*tuning.state().receiveHz);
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
            case Operation::OpenSigmf: {
                if(replaying) throw std::logic_error("Detach the receiver before opening SigMF");
                if(recordingBusy) throw std::logic_error("Recording is already active or finalizing");
                if(audioRecorder && audioRecorder->status().busy())
                    throw std::logic_error("Audio recording is already active or finalizing");
                auto file=makeSigmfBackend(command->value);
                file->open(0); // Validate before replacing the hardware backend.
                (void)file->snapshot();
                file->startStream(); // Verify that the recording can be rewound before stopping the receiver.
                file->stopStream();
                if(opened) {
                    const auto previousProfileId=profileId;
                    const auto previousReceiveHz=tuning.state().receiveHz;
                    halt();
                    backend->close();
                    opened=false;
                    resumeProfileId=previousProfileId;
                    resumeReceiveHz=previousReceiveHz;
                }
                physicalBackend=std::move(backend); backend=std::move(file); replaying=true;
                opened=true; profileId.clear(); recorder.reset(); audioRecorder.reset(); demodConfig.reset(); status={};
                resetTuning=true;
                break;
            }
            case Operation::ResumeReceiver: {
                if((opened && !replaying) || resumeProfileId.empty())
                    throw std::logic_error("The previous receiver could not be uniquely identified");
                if(audioRecorder && audioRecorder->status().busy())
                    throw std::logic_error("Audio recording is already active or finalizing");
                auto* receiver=replaying?physicalBackend.get():backend.get();
                if(!receiver) throw std::logic_error("The previous receiver could not be uniquely identified");
                const auto found=receiver->scan();
                const auto match=[&](const DeviceInfo& device){return device.profileId==resumeProfileId;};
                if(std::count_if(found.begin(),found.end(),match)!=1)
                    throw std::logic_error("The previous receiver could not be uniquely identified");
                const auto index=static_cast<std::size_t>(std::distance(found.begin(),std::find_if(found.begin(),found.end(),match)));
                try { receiver->open(index); }
                catch (...) { try {receiver->close();} catch (...) {} throw; }
                if(replaying) {
                    try { halt(); }
                    catch (...) { try {receiver->close();} catch (...) {} throw; }
                    backend->close();
                    backend=std::move(physicalBackend);replaying=false;
                }
                devices=found;
                profileId=std::exchange(resumeProfileId,{});
                restoredReceiveHz=std::exchange(resumeReceiveHz,std::nullopt);
                opened=true;recorder.reset();audioRecorder.reset();demodConfig.reset();status={};
                restoreProfile=true;resetTuning=true;
                break;
            }
            case Operation::RestartPlayback:
                refresh=false;
                if(!opened||!replaying) throw std::logic_error("No SigMF receiver attached");
                halt();
                startIq();
                break;
            case Operation::StartRecording:
                refresh = false;
                if(replaying) throw std::logic_error("Recording from SigMF playback is not supported");
                if (!opened || !cachedSnapshot) throw std::logic_error("No open device");
                if (recorder && recorder->status().busy()) throw std::logic_error("Recording is already active or finalizing");
                if (command->value.empty()) throw std::logic_error("Select a recording directory");
                if(!session) throw std::logic_error("IQ stream is not active; close and reopen the receiver");
                if(command->iqFormat!=IqRecordingFormat::Cf32 && command->iqFormat!=IqRecordingFormat::Ci16 && command->iqFormat!=IqRecordingFormat::Ci8)
                    throw std::logic_error("Invalid IQ recording format");
                recorder = std::make_unique<SigmfRecorder>(command->value, cachedSnapshot->deviceName,
                    *cachedSnapshot->tuning.sampleRateHz, *cachedSnapshot->tuning.centerHz,command->iqFormat);
                publish();
                break;
            case Operation::StopRecording:
                refresh = false;
                if (recorder) recorder->finish();
                publish();
                break;
            case Operation::StartAudioRecording:
                refresh=false;
                if(!session || !demodConfig || !session->demodStatus().active)throw std::logic_error("Start demodulation before recording audio");
                if(audioRecorder && audioRecorder->status().busy())throw std::logic_error("Audio recording is already active or finalizing");
                audioRecorder=std::make_shared<AudioRecorder>(command->value,demodConfig->mode==DemodMode::BroadcastFmStereo?2u:1u,command->audioFormat);
                session->audioRecording.store(audioRecorder);publish();
                break;
            case Operation::StopAudioRecording:
                refresh=false;
                if(audioRecorder) {if(session)session->audioRecording.store({});audioRecorder->finish();}
                publish();break;
            case Operation::StartDemod:
            case Operation::SetDemodBandwidth: {
                refresh=false;
                if(command->operation==Operation::SetDemodBandwidth && !demodConfig)
                    throw std::logic_error("Demodulation is not active");
                const bool rewind=command->operation==Operation::StartDemod && replaying && status.playbackEnded;
                if(!session && !rewind) throw std::logic_error("No active IQ stream");
                const auto mode=command->operation==Operation::StartDemod?command->mode:demodConfig->mode;
                if(!validDemodBandwidth(mode,command->bandwidthHz) ||
                   (isSsb(mode) && (!std::isfinite(command->ssbLowCut)||command->ssbLowCut<50||command->ssbLowCut>1000)))
                    throw std::logic_error("Invalid demodulation passband");
                if(mode==DemodMode::NBFM && (!cachedSnapshot->tuning.sampleRateHz || *cachedSnapshot->tuning.sampleRateHz<32000))
                    throw std::logic_error("NBFM requires at least 32 kS/s of IQ");
                if(mode==DemodMode::CW && (!cachedSnapshot->tuning.sampleRateHz || *cachedSnapshot->tuning.sampleRateHz<16000))
                    throw std::logic_error("CW requires at least 16 kS/s of IQ");
                if(isFm(mode) && (!cachedSnapshot->tuning.sampleRateHz || *cachedSnapshot->tuning.sampleRateHz<200000))
                    throw std::logic_error("BC FM requires at least 200 kS/s of IQ");
                if(isFm(mode) && command->operation==Operation::StartDemod && command->deemphasisUs!=50 && command->deemphasisUs!=75)
                    throw std::logic_error("Invalid FM de-emphasis");
                if(!replaying && command->offsetMode!=OffsetMode::Off && session && tuning.state().receiveHz) {
                    auto policyCommand=*command;
                    if(command->operation==Operation::SetDemodBandwidth) {policyCommand.mode=demodConfig->mode;policyCommand.ecssSideband=demodConfig->ecssSideband;}
                    const auto policy=offsetPolicy(policyCommand,{});
                    const auto plan=planForReceive(*tuning.state().receiveHz,false,policy);
                    if(plan.newCenterHz) {
                        if(recordingBusy)throw std::logic_error("Stop SigMF recording before changing the IQ center");
                        refresh=true;halt();backend->setCenterForReceive(*plan.newCenterHz,*tuning.state().receiveHz);
                        cachedSnapshot=backend->snapshot();tuning.synchronize(cachedSnapshot->tuning);tuning.commit(plan,policy);
                        startIq();offsetRetunedForDemod=true;
                    }
                }
                {
                    if(!tuning.state().usableHalfWidthHz || !tuning.state().offsetHz ||
                        !passbandFits(mode,*tuning.state().offsetHz,command->bandwidthHz,*tuning.state().usableHalfWidthHz,command->ssbLowCut))
                        throw std::logic_error("Demodulation passband is outside the usable IQ band");
                }
                if(command->operation==Operation::StartDemod) {
                    if(audioRecorder && audioRecorder->status().busy() && demodConfig && command->mode!=demodConfig->mode) {
                        if(session)session->audioRecording.store({});
                        audioRecorder->finish();
                    }
                    setVolume(command->volume);
                    demodConfig=std::make_shared<DemodConfig>(DemodConfig{command->value,command->bandwidthHz,++demodGeneration,0,command->mode,command->deemphasisUs,command->ecssSideband,command->ssbLowCut});
                } else {
                    auto changed=*demodConfig; changed.bandwidth=command->bandwidthHz;changed.ssbLowCut=command->ssbLowCut;
                    demodConfig=std::make_shared<DemodConfig>(std::move(changed));
                }
                if(rewind) { try { startIq(); } catch(...) { demodConfig.reset(); throw; } }
                else session->config.store(demodConfig);
                break;
            }
            case Operation::SetEcssSideband:
                refresh=false;
                if(!session || !demodConfig || demodConfig->mode!=DemodMode::ECSS)
                    throw std::logic_error("ECSS demodulation is not active");
                {
                    const auto side=static_cast<int>(command->ecssSideband);
                    if(side<0 || side>2)throw std::logic_error("Invalid ECSS sideband");
                    if(!replaying && command->offsetMode!=OffsetMode::Off && tuning.state().receiveHz) {
                        auto policyCommand=*command;policyCommand.mode=demodConfig->mode;policyCommand.bandwidthHz=demodConfig->bandwidth;
                        const auto policy=offsetPolicy(policyCommand,{});
                        const auto plan=planForReceive(*tuning.state().receiveHz,false,policy);
                        if(plan.newCenterHz) {
                            if(recordingBusy)throw std::logic_error("Stop SigMF recording before changing the IQ center");
                            refresh=true;halt();backend->setCenterForReceive(*plan.newCenterHz,*tuning.state().receiveHz);
                            cachedSnapshot=backend->snapshot();tuning.synchronize(cachedSnapshot->tuning);tuning.commit(plan,policy);
                            startIq();offsetRetunedForDemod=true;
                        }
                    }
                    auto changed=*demodConfig;
                    changed.ecssSideband=command->ecssSideband;
                    demodConfig=std::make_shared<DemodConfig>(std::move(changed));
                    session->config.store(demodConfig);
                }
                break;
            case Operation::SetFmDeemphasis:
                refresh=false;
                if(!session || !demodConfig || !isFm(demodConfig->mode))
                    throw std::logic_error("BC FM demodulation is not active");
                if(command->deemphasisUs!=50 && command->deemphasisUs!=75)
                    throw std::logic_error("Invalid FM de-emphasis");
                {
                    auto changed=*demodConfig;
                    changed.deemphasisUs=command->deemphasisUs;
                    // Same generation: apply coefficients in the DSP thread
                    // without rebuilding the demodulator or reopening AF.
                    demodConfig=std::make_shared<DemodConfig>(std::move(changed));
                    session->config.store(demodConfig);
                }
                break;
            case Operation::SetAfSink:
                refresh=false;
                if(!session || !demodConfig) throw std::logic_error("Demodulation is not active");
                {
                    auto changed=*demodConfig; changed.sink=command->value; ++changed.sinkRevision;
                    demodConfig=std::make_shared<DemodConfig>(std::move(changed));
                    session->config.store(demodConfig);
                }
                break;
            case Operation::StopDemod:
                refresh=false; demodConfig.reset();
                if(audioRecorder) {if(session)session->audioRecording.store({});audioRecorder->finish();}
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
                resumeProfileId.clear();resumeReceiveHz.reset();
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
                if(command->id=="agc" && (command->value=="false" || command->value=="0") && cachedSnapshot) {
                    backend->refreshLiveSettings(*cachedSnapshot);
                    const bool automatic=std::any_of(cachedSnapshot->settings.begin(),cachedSnapshot->settings.end(),[](const Setting& s){return s.id=="agc" && (s.value=="true"||s.value=="1");});
                    if(!automatic) restoreManualGain(*backend,*cachedSnapshot,profileId);
                }
                break;
            case Operation::Tune:
            case Operation::CenterOnReceive: {
                if (!opened) throw std::logic_error("No open device");
                // Planning failures and in-band requests must not call the SDR.
                refresh = false;
                const bool forceCenter = command->operation == Operation::CenterOnReceive;
                if (forceCenter && !tuning.state().receiveHz) throw std::logic_error("No receive frequency is known");
                const double target = forceCenter ? *tuning.state().receiveHz : command->receiveHz;
                auto policy=offsetPolicy(*command,command->bookmarkTune?nullptr:demodConfig);
                // Recorded IQ has a fixed center; hardware offset policies cannot
                // retune it and must not block tuning within the recorded band.
                if(replaying) policy.mode=OffsetMode::Off;
                auto plan = planForReceive(target, forceCenter,policy);
                const auto mode=command->bookmarkTune?command->mode:demodConfig?demodConfig->mode:command->mode;
                const auto width=command->bookmarkTune?command->bandwidthHz:demodConfig?demodConfig->bandwidth:command->bandwidthHz;
                const auto low=command->bookmarkTune?command->ssbLowCut:demodConfig?demodConfig->ssbLowCut:command->ssbLowCut;
                if((demodConfig || command->bookmarkTune) && !plan.newCenterHz && tuning.state().centerHz && tuning.state().usableHalfWidthHz &&
                    !passbandFits(mode,target-*tuning.state().centerHz,width,*tuning.state().usableHalfWidthHz,low)) {
                    plan=planForReceive(target,true,policy);
                    if(!plan.newCenterHz) throw std::logic_error("Demodulation passband is outside the usable IQ band");
                }
                if(command->bookmarkTune && tuning.state().usableHalfWidthHz) {
                    const auto center=plan.newCenterHz?plan.newCenterHz:tuning.state().centerHz;
                    if(!center || !passbandFits(mode,target-*center,width,*tuning.state().usableHalfWidthHz,low))
                        throw std::logic_error("Demodulation passband is outside the usable IQ band");
                    const auto rate=cachedSnapshot->tuning.sampleRateHz.value_or(0);
                    if((isFm(mode) && rate<200000)||(mode==DemodMode::NBFM && rate<32000)||(mode==DemodMode::CW && rate<16000))
                        throw std::logic_error("Sample rate is too low for the bookmark demodulation mode");
                    if(demodConfig) {
                        pendingBookmarkConfig=std::make_shared<DemodConfig>(*demodConfig);
                        pendingBookmarkConfig->mode=mode;pendingBookmarkConfig->bandwidth=width;pendingBookmarkConfig->ssbLowCut=low;
                        pendingBookmarkConfig->ecssSideband=command->ecssSideband;pendingBookmarkConfig->deemphasisUs=command->deemphasisUs;
                        pendingBookmarkConfig->generation=++demodGeneration;
                    }
                }
                if (!replaying && !plan.newCenterHz && backend->receiveModeNeedsRetune(target)) {
                    if(!tuning.state().centerHz) throw std::logic_error("No receive frequency is known");
                    plan=planForReceive(target,true,policy);
                    if(!plan.newCenterHz) plan.newCenterHz=*tuning.state().centerHz;
                    const auto caps=backend->tuningCapabilitiesForReceive(cachedSnapshot->tuning,target);
                    if(std::none_of(caps.centerRanges.begin(),caps.centerRanges.end(),[&](const auto& range) {
                        return *plan.newCenterHz>=range.minimum && *plan.newCenterHz<=range.maximum;
                    })) throw std::out_of_range("The receiver cannot center its IQ band on this frequency");
                }
                if (plan.newCenterHz) {
                    if(recordingBusy) throw std::logic_error("Stop SigMF recording before changing the IQ center");
                    refresh = true;
                    halt(); // Always re-query even if a driver setter fails.
                    backend->setCenterForReceive(*plan.newCenterHz,target);
                    pendingTune = plan;
                    pendingOffsetPolicy=policy;
                } else tuning.commit(plan,policy);
                break;
            }
            }
        } catch (const std::exception& e) { reply.error = e.what(); }
        catch (...) { reply.error = "Unknown device error"; }
        if (refreshLive) {
            // Read back all known settings, including dependent values.
            const auto previousGeometry=cachedSnapshot->tuning;
            try { backend->refreshLiveSettings(*cachedSnapshot); }
            catch (const std::exception& e) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += e.what();
            } catch (...) {
                if (!reply.error.empty()) reply.error += "\n";
                reply.error += "Unable to read back live receiver settings";
            }
            const auto& actual=cachedSnapshot->tuning;
            if(actual.centerHz!=previousGeometry.centerHz || actual.sampleRateHz!=previousGeometry.sampleRateHz ||
               actual.bandwidthHz!=previousGeometry.bandwidthHz) {
                const std::string reason="A live setting unexpectedly changed IQ geometry; stream restarted";
                if(!reply.error.empty()) reply.error+="\n";
                reply.error+=reason;
                if(recorder && recorder->status().busy()) recorder->finish(reason);
                try { halt(); }
                catch(const std::exception& e) { reply.error+="\n"+std::string(e.what()); }
                catch(...) { reply.error+="\nUnable to stop IQ stream"; }
                refresh=true;
                demodConfig.reset();
            }
        }
        reply.devices = devices;
        if (opened && refresh) {
            try {
                cachedSnapshot = backend->snapshot();
                if (restoreProfile) {
                    if (command->operation == Operation::Open || command->operation == Operation::ResumeReceiver) {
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
                if(restoreProfile && ((command->operation==Operation::Open && command->offsetMode!=OffsetMode::Off) || command->operation==Operation::ResumeReceiver) && tuning.state().receiveHz) {
                    try {
                        const auto saved=savedReceiveFrequency(profileId,cachedSnapshot->channel);
                        const auto target=restoredReceiveHz.value_or(saved.value_or(*tuning.state().receiveHz));
                        const auto initial=planForReceive(target,command->operation==Operation::Open,offsetPolicy(*command,demodConfig));
                        if(initial.newCenterHz) {
                            backend->setCenterForReceive(*initial.newCenterHz,target);
                            auto warnings=std::move(cachedSnapshot->warnings);cachedSnapshot=backend->snapshot();
                            cachedSnapshot->warnings.insert(cachedSnapshot->warnings.end(),warnings.begin(),warnings.end());
                            tuning.synchronize(cachedSnapshot->tuning);tuning.commit(initial,offsetPolicy(*command,demodConfig));
                        } else tuning.commit(initial,offsetPolicy(*command,demodConfig));
                        appliedOffsetOnOpen=true;
                    } catch(const std::exception& e) {
                        const auto warning=std::string("IQ offset not applied: ")+e.what();
                        auto warnings=std::move(cachedSnapshot->warnings);cachedSnapshot=backend->snapshot();
                        cachedSnapshot->warnings.insert(cachedSnapshot->warnings.end(),warnings.begin(),warnings.end());
                        cachedSnapshot->warnings.push_back(warning);tuning.synchronize(cachedSnapshot->tuning);
                    }
                }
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
                try { tuning.commit(*pendingTune,pendingOffsetPolicy.value_or(OffsetPolicy{})); }
                catch (const std::exception& e) { reply.error = e.what(); }
            }
        }
        if(opened && reply.error.empty() && pendingBookmarkConfig) {
            if(audioRecorder && audioRecorder->status().busy() && demodConfig && pendingBookmarkConfig->mode!=demodConfig->mode) {
                if(session)session->audioRecording.store({});
                audioRecorder->finish();
            }
            demodConfig=std::move(pendingBookmarkConfig);
            if(session)session->config.store(demodConfig);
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
            reply.saveProfile = !replaying && cachedSnapshot && reply.error.empty() &&
                (appliedOffsetOnOpen || offsetRetunedForDemod || command->operation == Operation::Write || command->operation == Operation::Tune ||
                 command->operation == Operation::CenterOnReceive || command->operation == Operation::SelectChannel);
            if(demodConfig) {
                reply.demodMode=demodConfig->mode;
                reply.demodBandwidthHz=demodConfig->bandwidth;
                if(isSsb(demodConfig->mode))reply.ssbLowCut=demodConfig->ssbLowCut;
                if(demodConfig->mode==DemodMode::ECSS)reply.ecssSideband=demodConfig->ecssSideband;
                reply.afSink=demodConfig->sink;
                if(isFm(demodConfig->mode)) reply.fmDeemphasisUs=demodConfig->deemphasisUs;
            }
            reply.device = cachedSnapshot;
            reply.tuning = tuning.state();
        } else {
            if(replaying) { backend=std::move(physicalBackend); replaying=false; status.playbackEnded=false; }
            cachedSnapshot.reset();
            tuning.synchronize({}, true);
        }
        reply.canResumeReceiver=!resumeProfileId.empty() && (replaying || !opened);
        publish();
        if (!stop.stop_requested()) callback_(std::move(reply));
    }
    try { halt(); } catch (...) {}
}
}
