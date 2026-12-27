// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <SoapySDR/Device.hpp>
#include <cstddef>
namespace qw {
// Device-specific metadata decides whether an adaptive argument is safe to use.
SoapySDR::Stream* setupRxStream(SoapySDR::Device& device,std::size_t channel);
}
