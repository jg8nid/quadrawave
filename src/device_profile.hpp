// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "device_backend.hpp"

namespace qw {
// Device IDs are supplied by the backend; empty means persistence is disabled.
std::optional<std::size_t> savedChannel(const std::string& profileId);
std::optional<double> savedReceiveFrequency(const std::string& profileId,std::size_t channel);
void restoreDeviceProfile(Backend& backend, Snapshot& snapshot, const std::string& profileId);
void restoreManualGain(Backend& backend, Snapshot& snapshot, const std::string& profileId);
bool saveDeviceProfile(const Snapshot& snapshot, const std::string& profileId,std::optional<double> receiveHz={});
}
