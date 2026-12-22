#pragma once
#include <array>
#include <atomic>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <semaphore>
#include <span>
#include <string>

namespace qw {
using IqSample = std::complex<float>;
inline constexpr std::size_t iqBlockSize = 8192;
inline constexpr std::size_t iqQueueSize = 32;

enum class ReadKind { Samples, Timeout, Empty, Overflow, Corruption };
struct ReadResult {
    ReadKind kind = ReadKind::Timeout;
    std::size_t count = 0;
    std::optional<long long> hardwareTimeNs;
    bool endAbrupt = false;
    bool endBurst = false;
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
};

// Exactly one producer and one consumer. Slots remain owned by the consumer
// until releaseRead(); the producer never waits or overwrites unread samples.
class IqQueue {
public:
    IqBlock* tryWrite() noexcept {
        const auto head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= iqQueueSize) return nullptr;
        return &blocks_[head % iqQueueSize];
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
        return &blocks_[tail % iqQueueSize];
    }
    void releaseRead() noexcept { tail_.fetch_add(1, std::memory_order_release); }
    // Called once by the producer, after its final publish.
    void finish() noexcept { available_.release(); }
private:
    std::array<IqBlock, iqQueueSize> blocks_{};
    alignas(64) std::atomic<std::uint64_t> head_{0};
    alignas(64) std::atomic<std::uint64_t> tail_{0};
    std::counting_semaphore<iqQueueSize + 1> available_{0};
};

enum class RecordingPhase { Idle, Recording, Finalizing, Completed, Failed };
struct RecordingStatus {
    RecordingPhase phase = RecordingPhase::Idle;
    std::uint64_t samples = 0;
    std::string basePath, error;
    [[nodiscard]] bool busy() const noexcept {
        return phase == RecordingPhase::Recording || phase == RecordingPhase::Finalizing;
    }
};
struct DemodStatus {
    bool active = false;
    std::uint64_t frames = 0, dropped = 0;
    double rms = 0;
    std::string error;
};
struct StreamStatus {
    bool active = false;
    std::uint64_t received = 0, consumed = 0, queueDropped = 0;
    std::uint64_t overflows = 0, corruptions = 0, timeouts = 0, zeroReads = 0;
    double measuredRate = 0; // Most recent reporting interval.
    double averageRate = 0, elapsedSeconds = 0; // Entire acquisition, excluding stream teardown.
    double rms = 0;
    std::string error;
    RecordingStatus recording;
    DemodStatus demod;
    bool demodRequested = false;
};
}
