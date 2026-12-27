// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "device_backend.hpp"
namespace qw {
// Read-only, fixed-center virtual receiver; file path may name either half
// of a SigMF pair. The backend is owned by the device worker thread.
std::unique_ptr<Backend> makeSigmfBackend(const std::string& path);
}
