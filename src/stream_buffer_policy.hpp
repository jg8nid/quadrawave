// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <optional>
#include <cstddef>
#include <string>
#include <vector>
namespace qw {
// Metadata is reported by SoapySDR; unsupported/ambiguous arguments are ignored.
struct StreamBufferArgument {
    std::string key,units,description,defaultValue;
    bool integer=false;
    double minimum=0,maximum=0,step=0;
    std::vector<std::string> options;
};
struct StreamBufferChoice {std::string key;long long value=0;std::string units;};
std::optional<StreamBufferChoice> chooseStreamBuffer(const std::vector<StreamBufferArgument>& arguments,double sampleRate,std::size_t nativeBytesPerSample);
}
