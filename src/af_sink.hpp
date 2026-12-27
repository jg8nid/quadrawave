// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace qw {
// All methods are called from the AF output thread, including destruction.
// Format: afRate (48 kHz), interleaved Float32 little-endian, mono or stereo.
// Pull capacity is dictated by the playback server/device, not a pipe or host
// timer. A write must accept the entire frame-aligned span or report failure.
// An underrun counter is monotonic for the lifetime of each opened stream.
class AfSink {
public:
    virtual ~AfSink()=default;
    virtual void open(const std::string& sink,unsigned channels,const std::function<bool()>& canceled)=0;
    virtual void poll()=0;
    virtual std::size_t writableBytes()=0;
    virtual void write(std::span<const char> bytes)=0;
    virtual std::uint64_t underruns() const noexcept=0;
};
using AfSinkFactory=std::function<std::unique_ptr<AfSink>()>;
struct AfDevice {
    std::string id;
    std::string name;
};
// Implemented by the platform selected in CMake. The device list contains
// hardware/virtual endpoints only; default and internal Null are GUI choices.
// Availability refers to a compiled-in backend, not a live audio server.
bool platformAfAvailable() noexcept;
std::vector<AfDevice> enumerateAfDevices();
std::unique_ptr<AfSink> makePlatformAfSink();
}
