// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <chrono>
#include <memory>
#include <vector>
#include <thread>

namespace qw {
inline constexpr std::size_t spectrumSize=4096; // Default, not a fixed frame size.
inline constexpr std::size_t maxSpectrumSize=256*1024;
enum class SpectrumWindow { Rectangular, Hann, Hamming, Blackman, BlackmanHarris, FlatTop };
struct SpectrumConfig {
    std::size_t size=spectrumSize;
    SpectrumWindow window=SpectrumWindow::Hann;
    bool removeDc=false;
    bool average=true;
    bool operator==(const SpectrumConfig&) const = default;
};
inline constexpr bool validSpectrumConfig(SpectrumConfig c) {
    return c.size>=spectrumSize && c.size<=maxSpectrumSize && (c.size&(c.size-1))==0 &&
        c.window>=SpectrumWindow::Rectangular && c.window<=SpectrumWindow::FlatTop;
}
struct SpectrumFrame {
    double centerHz{}, sampleRateHz{};
    SpectrumConfig config{};
    // FFT-shifted, coherent-gain corrected bin power, relative to |IQ|=1.
    std::vector<float> dbfs;
};
// One FFT-thread owner. Publish immutable snapshots, never queue GUI work.
class SpectrumAnalyzer {
public:
    using Clock=std::chrono::steady_clock;
    explicit SpectrumAnalyzer(SpectrumConfig config={});
    void configure(SpectrumConfig config);
    std::shared_ptr<const SpectrumFrame> push(const IqBlock& block,Clock::time_point now);
private:
    SpectrumConfig config_{};
    std::vector<IqSample> ring_,bins_;
    std::vector<float> window_,average_;
    std::size_t filled_=0,write_=0;
    double center_=0,rate_=0,windowSum_=0;
    std::uint64_t expected_=0;
    bool averaged_=false;
    Clock::time_point next_{},previousFrame_{};
};
// Bounded, lossy display-only queue. A slow FFT never holds up the IQ/DSP
// consumer, recorder or AF output. Sample indices detect dropped blocks.
class SpectrumWorker {
public:
    SpectrumWorker(std::atomic<std::shared_ptr<const SpectrumConfig>>& config,
                   std::atomic<std::shared_ptr<const SpectrumFrame>>& latest);
    ~SpectrumWorker();
    void submit(const IqBlock& block) noexcept;
    void finish();
private:
    IqQueue queue_;
    std::atomic<bool> stopping_{false};
    std::jthread thread_;
};
}
