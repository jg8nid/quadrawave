#pragma once
#include "iq_stream.hpp"
#include <chrono>
#include <memory>

namespace qw {
// One producer (device thread), one disk writer, independent of the DSP queue.
class SigmfRecorder {
public:
    SigmfRecorder(std::string directory, std::string hardware, double sampleRateHz, double centerHz,
                  IqRecordingFormat format=IqRecordingFormat::Cf32);
    ~SigmfRecorder();
    SigmfRecorder(const SigmfRecorder&) = delete;
    SigmfRecorder& operator=(const SigmfRecorder&) = delete;
    void enqueue(const IqBlock& block);
    void finish(std::string reason = {});
    void join();
    [[nodiscard]] RecordingStatus status() const;
    [[nodiscard]] bool accepting() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
