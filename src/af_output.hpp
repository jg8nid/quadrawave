// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "af_sink.hpp"
#include <memory>
#include <span>
#include <string>
#include <cstdint>
namespace qw {
inline constexpr const char* nullSink = "null";
inline constexpr const char* defaultSink = "default";
struct AfStatus {
    std::uint64_t frames=0, dropped=0;
    std::string error;
    bool switching=false;
    double correctionPpm=0, queuedMs=0;
    std::uint64_t underruns=0;
    bool sroActive=false;
};
class AfOutput {
public:
    explicit AfOutput(std::string sink,unsigned channels=1,AfSinkFactory factory={});
    ~AfOutput();
    void setSink(std::string sink);
    void enqueue(std::span<const float> samples, float volume);
    AfStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
