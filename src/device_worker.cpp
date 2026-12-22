#include "device_worker.hpp"
#include <exception>
#include <stdexcept>
#include <utility>

namespace qw {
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
void DeviceWorker::run(std::stop_token stop) {
    std::unique_ptr<Backend> backend;
    std::vector<DeviceInfo> devices;
    bool opened = false;
    std::optional<Snapshot> cachedSnapshot;
    TuningController tuning;
    while (!stop.stop_requested()) {
        std::optional<Command> command;
        {
            std::unique_lock lock(mutex_);
            if (!ready_.wait(lock, stop, [this] { return pending_.has_value(); })) break;
            if (stop.stop_requested()) break;
            command = std::move(pending_);
            pending_.reset();
        }
        Reply reply;
        bool refresh = true;
        bool resetTuning = false;
        std::optional<TuningPlan> pendingTune;
        try {
            if (!backend) backend = makeBackend();
            switch (command->operation) {
            case Operation::Scan:
                if (opened) throw std::logic_error("Close the device before scanning");
                devices.clear();
                devices = backend->scan();
                break;
            case Operation::Open:
                if (opened) throw std::logic_error("A device is already open");
                backend->open(command->index);
                opened = true;
                resetTuning = true;
                break;
            case Operation::Close:
                opened = false;
                backend->close();
                break;
            case Operation::SelectChannel:
                if (!opened) throw std::logic_error("No open device");
                backend->selectChannel(command->index);
                resetTuning = true;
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
                const auto plan = tuning.plan(target, forceCenter);
                if (plan.newCenterHz) {
                    refresh = true; // Always re-query even if a driver setter fails.
                    backend->setCenterFrequency(*plan.newCenterHz);
                    pendingTune = plan;
                } else tuning.commit(plan);
                break;
            }
            }
        } catch (const std::exception& e) { reply.error = e.what(); }
        catch (...) { reply.error = "Unknown device error"; }
        reply.devices = devices;
        if (opened && refresh) {
            try {
                cachedSnapshot = backend->snapshot();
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
        if (opened) {
            reply.device = cachedSnapshot;
            reply.tuning = tuning.state();
        } else {
            cachedSnapshot.reset();
            tuning.synchronize({}, true);
        }
        if (!stop.stop_requested()) callback_(std::move(reply));
    }
}
}
