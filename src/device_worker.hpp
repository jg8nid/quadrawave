#pragma once
#include "device_backend.hpp"
#include <condition_variable>
#include <atomic>
#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace qw {
enum class Operation { Scan, Open, Close, SelectChannel, Write, Tune, CenterOnReceive, StartRecording, StopRecording, StartDemod, StopDemod };
struct Command {
    Operation operation;
    std::size_t index = 0;
    std::string id, value;
    double receiveHz = 0.0;
    double bandwidthHz = 6000;
    float volume = 0.25f;
};
// Single command in flight: GUI is disabled while a command is running.
class DeviceWorker {
public:
    using Callback = std::function<void(Reply)>;
    explicit DeviceWorker(Callback callback);
    ~DeviceWorker();
    DeviceWorker(const DeviceWorker&) = delete;
    DeviceWorker& operator=(const DeviceWorker&) = delete;
    void submit(Command command);
    [[nodiscard]] StreamStatus streamStatus() const;
    void setVolume(float value) noexcept { volume_.store(std::clamp(value,0.0f,1.0f)); }
private:
    void run(std::stop_token stop);
    Callback callback_;
    std::mutex mutex_;
    mutable std::mutex statusMutex_;
    StreamStatus streamStatus_;
    std::condition_variable_any ready_;
    std::optional<Command> pending_;
    std::atomic<float> volume_{0.25f};
    std::jthread thread_; // Declared last: all shared state exists before it starts.
};
}
