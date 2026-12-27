// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "iq_stream.hpp"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>

namespace {
void check(bool good) {
    if (!good) { std::cerr << "IQ queue test failed\n"; std::abort(); }
}
}
int main() {
    auto queue = std::make_unique<qw::IqQueue>();
    // Full queue must not overwrite an unread slot.
    for (std::size_t i = 0; i < qw::iqQueueSize; ++i) {
        auto* slot = queue->tryWrite();
        check(slot != nullptr);
        slot->firstSample = i;
        slot->count = 1;
        slot->samples[0] = {static_cast<float>(i), -0.5f};
        queue->publish();
    }
    check(queue->tryWrite() == nullptr);
    for (std::size_t i = 0; i < qw::iqQueueSize; ++i) {
        const auto* slot = queue->waitRead();
        check(slot && slot->firstSample == i && slot->count == 1 &&
              slot->samples[0] == qw::IqSample(static_cast<float>(i), -0.5f));
        queue->releaseRead();
    }
    constexpr std::size_t repetitions = 10000;
    std::jthread reader([&] {
        for (std::size_t i = 0; i < repetitions; ++i) {
            const auto* slot = queue->waitRead();
            check(slot && slot->firstSample == i && slot->count == 1 &&
                  slot->samples[0].real() == static_cast<float>(i));
            queue->releaseRead();
        }
        check(queue->waitRead() == nullptr);
    });
    for (std::size_t i = 0; i < repetitions; ++i) {
        qw::IqBlock* slot = nullptr;
        while (!(slot = queue->tryWrite())) std::this_thread::yield();
        slot->firstSample = i;
        slot->count = 1;
        slot->samples[0] = {static_cast<float>(i), 0.0f};
        queue->publish();
    }
    queue->finish();
    reader.join();
}
