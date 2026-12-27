// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "af_sink.hpp"
#include <stdexcept>

namespace qw {
// Allows DSP and internal Null output on platforms without an audio backend.
// Never pretend to accept audio or provide a playback clock for SRO control.
bool platformAfAvailable() noexcept { return false; }
std::vector<AfDevice> enumerateAfDevices() { return {}; }
std::unique_ptr<AfSink> makePlatformAfSink() {
    throw std::runtime_error("System audio output is not implemented on this build; select Null output");
}
}
