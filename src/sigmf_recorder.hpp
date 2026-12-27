// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <chrono>
#include <memory>

namespace qw {
// One producer (device thread), which also calls finish, and one disk writer.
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
