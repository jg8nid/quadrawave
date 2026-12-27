// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <array>
#include <atomic>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <semaphore>
#include <span>
#include <string>

namespace qw {
using IqSample = std::complex<float>;
inline constexpr std::size_t iqBlockSize = 8192;
inline constexpr std::size_t iqQueueSize = 32;

enum class ReadKind { Samples, Timeout, Empty, Overflow, Corruption, EndOfStream };
struct ReadResult {
    ReadKind kind = ReadKind::Timeout;
    std::size_t count = 0;
    std::optional<long long> hardwareTimeNs;
    bool endAbrupt = false;
    bool endBurst = false;
    bool rtlTimestampWorkaround = false;
};
struct IqBlock {
    std::array<IqSample, iqBlockSize> samples;
    std::size_t count = 0;
    std::uint64_t firstSample = 0; // Counts samples returned by the backend, including queue drops.
    double sampleRateHz = 0;
    double centerHz = 0;
    double receiveHz = 0;
    std::optional<long long> hardwareTimeNs;
    bool discontinuity = false; // Unknown hardware loss is not included in firstSample.
    bool rtlTimestampWorkaround = false;
};

// Exactly one producer and one consumer. Slots remain owned by the consumer
// until releaseRead(); the producer never waits or overwrites unread samples.
template<std::size_t Capacity>
class BasicIqQueue {
    static_assert(Capacity>0 && Capacity<static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()));
public:
    IqBlock* tryWrite() noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= Capacity) return nullptr;
        return &blocks_[head % Capacity];
    }
    void publish() noexcept {
        head_.fetch_add(1, std::memory_order_release);
        available_.release();
    }
    // Blocking only on the consumer side. nullptr means finished and drained.
    const IqBlock* waitRead() noexcept {
        available_.acquire();
        const auto tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return nullptr;
        return &blocks_[tail % Capacity];
    }
    void releaseRead() noexcept { tail_.fetch_add(1, std::memory_order_release); }
    // Called once by the producer, after its final publish.
    void finish() noexcept { available_.release(); }
private:
    std::array<IqBlock, Capacity> blocks_{};
    alignas(64) std::atomic<std::uint64_t> head_{0};
    alignas(64) std::atomic<std::uint64_t> tail_{0};
    std::counting_semaphore<static_cast<std::ptrdiff_t>(Capacity + 1)> available_{0};
};
using IqQueue=BasicIqQueue<iqQueueSize>;

enum class IqRecordingFormat { Cf32, Ci16, Ci8 };
enum class RecordingPhase { Idle, Recording, Finalizing, Completed, Failed };
struct RecordingStatus {
    RecordingPhase phase = RecordingPhase::Idle;
    std::uint64_t samples = 0;
    std::uint8_t bytesPerSample = 0;
    std::string basePath, error;
    bool rtlTimestampWorkaround = false;
    [[nodiscard]] bool busy() const noexcept {
        return phase == RecordingPhase::Recording || phase == RecordingPhase::Finalizing;
    }
};
enum class DemodMode { AM, BroadcastFmMono, BroadcastFmStereo, USB, LSB, NBFM, ECSS, CW };
enum class EcssSideband { Both, Upper, Lower };
// These sequential values are persisted in settings and bookmark exports.
enum class DspAgcMode { Off=0, Fast=1, Middle=2, Slow=3 };
inline constexpr bool validDspAgcMode(int value) noexcept {
    return value==static_cast<int>(DspAgcMode::Off) || value==static_cast<int>(DspAgcMode::Fast) ||
           value==static_cast<int>(DspAgcMode::Middle) || value==static_cast<int>(DspAgcMode::Slow);
}
inline constexpr std::size_t demodModeCount=8;
inline constexpr DspAgcMode defaultDspAgc(DemodMode mode) {
    if(mode==DemodMode::CW)return DspAgcMode::Fast;
    return mode==DemodMode::AM || mode==DemodMode::USB || mode==DemodMode::LSB || mode==DemodMode::ECSS
        ? DspAgcMode::Slow : DspAgcMode::Off;
}
using DspAgcSettings=std::array<std::atomic<DspAgcMode>,demodModeCount>;
inline bool isSsb(DemodMode mode) { return mode==DemodMode::USB || mode==DemodMode::LSB; }
inline constexpr double ssbLowCutHz=50;
inline constexpr int defaultAmBandwidthHz=10000;
inline constexpr int defaultSsbBandwidthHz=2950;
inline bool passbandFits(DemodMode mode, double offset, double bandwidth, double halfWidth,double lowCut=ssbLowCutHz) {
    if(mode==DemodMode::USB) return offset+lowCut>=-halfWidth && offset+lowCut+bandwidth<=halfWidth;
    if(mode==DemodMode::LSB) return offset-lowCut-bandwidth>=-halfWidth && offset-lowCut<=halfWidth;
    return std::abs(offset)+bandwidth/2+(mode==DemodMode::ECSS?300:0)<=halfWidth;
}
inline bool isFm(DemodMode mode) { return mode==DemodMode::BroadcastFmMono || mode==DemodMode::BroadcastFmStereo; }
struct DemodStatus {
    bool active = false;
    std::uint64_t frames = 0, dropped = 0;
    double rms = 0;
    std::string error, audioError;
    bool audioSwitching=false;
    double bandwidthHz=0;
    std::string sink;
    DemodMode mode=DemodMode::AM;
    bool pilotLocked=false;
    bool squelchOpen=true;
    double channelPowerDbfs=-120;
    DspAgcMode dspAgcMode=DspAgcMode::Off;
    double dspAgcGainDb=0;
    bool carrierLocked=false;
    EcssSideband ecssSideband=EcssSideband::Both;
    double carrierOffsetHz=0;
    bool carrierHoldover=false;
    double sroPpm=0, afQueueMs=0;
    std::uint64_t afUnderruns=0;
    bool sroActive=false;
    double fmDeemphasisUs=50;
    std::optional<double> signalPowerDbfs;
    double ssbLowCut=ssbLowCutHz;
};
struct StreamStatus {
    bool active = false;
    bool rtlTimestampWorkaround = false;
    std::uint64_t received = 0, consumed = 0, queueDropped = 0;
    std::uint64_t overflows = 0, corruptions = 0, timeouts = 0, zeroReads = 0;
    double measuredRate = 0; // Most recent reporting interval.
    double averageRate = 0, elapsedSeconds = 0; // Entire acquisition, excluding stream teardown.
    double rms = 0;
    double iqPeak = 0; // Peak absolute I or Q component, held for one second.
    bool iqLevelAvailable = false;
    std::string error;
    RecordingStatus recording;
    RecordingStatus audioRecording;
    DemodStatus demod;
    bool demodRequested = false;
    bool playbackEnded = false;
};
}
