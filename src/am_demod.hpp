#pragma once
#include "iq_stream.hpp"
#include <memory>
#include <span>
#include <vector>

namespace qw {
inline constexpr unsigned afRate = 48000;
// Stateful complex downconversion, anti-alias decimation, channel filtering,
// AM envelope/DC rejection, carrier normalization and streaming audio SRC.
class AmDemod {
public:
    AmDemod();
    ~AmDemod();
    AmDemod(const AmDemod&) = delete;
    AmDemod& operator=(const AmDemod&) = delete;
    void configure(double sampleRate, double offset, double bandwidth);
    std::span<const float> process(std::span<const IqSample> input);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
