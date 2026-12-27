// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sigmf_recorder.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace qw {
namespace {
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(IqSample) == 8);
int quantize(float value,int scale) {
    if(!std::isfinite(value))throw std::runtime_error("Non-finite IQ sample cannot be recorded as integer");
    const auto scaled=std::clamp(static_cast<double>(value)*scale,-static_cast<double>(scale),static_cast<double>(scale-1));
    return static_cast<int>(std::lround(scaled));
}
std::runtime_error fileError(const char* action, const QFileDevice& file) {
    return std::runtime_error(std::string(action) + ": " + file.errorString().toStdString());
}
}

struct SigmfRecorder::Impl {
    // About one second at 2.048 MS/s, independently of read sizes.
    BasicIqQueue<256> queue;
    // Only the producer accesses this unpublished slot. Coalescing short
    // device reads makes the queue capacity depend on samples, not reads.
    IqBlock* pending = nullptr;
    QString base;
    std::string hardware;
    double rate, center;
    IqRecordingFormat format;
    std::atomic<bool> ending{false}, done{false};
    std::atomic<std::uint64_t> written{0};
    std::atomic<bool> rtlTimestampWorkaround{false};
    mutable std::mutex mutex;
    std::string reason, error;
    QDateTime firstArrival; // producer sets before publishing first block
    bool first = true;
    std::optional<long long> nextTime;
    std::jthread thread;

    Impl(std::string directory, std::string hw, double sampleRate, double centerFreq,IqRecordingFormat sampleFormat)
        : base(QDir(QString::fromStdString(directory)).absoluteFilePath(
              QStringLiteral("quadrawave_") + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd_HHmmss_zzz")) +
              QStringLiteral("Z_") + QUuid::createUuid().toString(QUuid::Id128))),
          hardware(std::move(hw)), rate(sampleRate), center(centerFreq),format(sampleFormat),
          thread([this] { write(); }) {}

    void finish(std::string message) {
        if (ending.exchange(true)) return;
        { std::lock_guard lock(mutex); reason = std::move(message); }
        if (pending) {
            queue.publish();
            pending = nullptr;
        }
        queue.finish();
    }

    void write() noexcept {
        const auto part = base + QStringLiteral(".sigmf-data.part");
        const auto dataPath = base + QStringLiteral(".sigmf-data");
        const auto metaPath = base + QStringLiteral(".sigmf-meta");
        try {
            if (!QFileInfo(QFileInfo(base).absolutePath()).isDir())
                throw std::runtime_error("Recording directory does not exist");
            QFile data(part);
            if (!data.open(QIODevice::WriteOnly | QIODevice::NewOnly)) throw fileError("Open IQ recording", data);
            // For native little-endian IEEE float the standard complex layout
            // already is interleaved I,Q. Convert explicitly on big-endian.
            std::array<quint32, iqBlockSize * 2> littleEndian{};
            std::array<char,iqBlockSize*4> integerData{};
            while (const auto* block = queue.waitRead()) {
                const auto bytesPerSample=format==IqRecordingFormat::Cf32?8u:format==IqRecordingFormat::Ci16?4u:2u;
                const auto bytes = static_cast<qint64>(block->count * bytesPerSample);
                const char* source = reinterpret_cast<const char*>(block->samples.data());
                if(format==IqRecordingFormat::Cf32) {
                    if constexpr (std::endian::native != std::endian::little) {
                        for (std::size_t i = 0; i < block->count; ++i) {
                            littleEndian[2 * i] = qToLittleEndian(std::bit_cast<quint32>(block->samples[i].real()));
                            littleEndian[2 * i + 1] = qToLittleEndian(std::bit_cast<quint32>(block->samples[i].imag()));
                        }
                        source = reinterpret_cast<const char*>(littleEndian.data());
                    }
                } else {
                    for(std::size_t i=0;i<block->count;++i) {
                        const auto sample=block->samples[i];
                        if(format==IqRecordingFormat::Ci16) {
                            const auto real=static_cast<std::int16_t>(quantize(sample.real(),32768));
                            const auto imag=static_cast<std::int16_t>(quantize(sample.imag(),32768));
                            qToLittleEndian(std::bit_cast<quint16>(real),integerData.data()+4*i);
                            qToLittleEndian(std::bit_cast<quint16>(imag),integerData.data()+4*i+2);
                        } else {
                            integerData[2*i]=std::bit_cast<char>(static_cast<std::int8_t>(quantize(sample.real(),128)));
                            integerData[2*i+1]=std::bit_cast<char>(static_cast<std::int8_t>(quantize(sample.imag(),128)));
                        }
                    }
                    source=integerData.data();
                }
                qint64 offset = 0;
                while (offset < bytes) {
                    const auto n = data.write(source + offset, bytes - offset);
                    if (n <= 0) throw fileError("Write IQ recording", data);
                    offset += n;
                }
                written.fetch_add(block->count, std::memory_order_relaxed);
                queue.releaseRead();
            }
            if (!data.flush()) throw fileError("Flush IQ recording", data);
            data.close();
            if (data.error() != QFileDevice::NoError) throw fileError("Close IQ recording", data);
            std::string stopReason;
            { std::lock_guard lock(mutex); stopReason = reason; }
            if (written.load() == 0) {
                QFile::remove(part);
                throw std::runtime_error(stopReason.empty() ? "No IQ samples recorded" : stopReason);
            }
            QJsonObject global{
                {QStringLiteral("core:datatype"), format==IqRecordingFormat::Cf32?QStringLiteral("cf32_le"):format==IqRecordingFormat::Ci16?QStringLiteral("ci16_le"):QStringLiteral("ci8")},
                {QStringLiteral("core:version"), QStringLiteral("1.2.5")},
                {QStringLiteral("core:sample_rate"), rate},
                {QStringLiteral("core:num_channels"), 1},
                {QStringLiteral("core:hw"), QString::fromStdString(hardware)},
                {QStringLiteral("core:recorder"), QStringLiteral("Quadrawave")},
                {QStringLiteral("core:description"), QStringLiteral("First sample UTC estimated from host read arrival; not hardware UTC.") +
                    (format==IqRecordingFormat::Ci16?QStringLiteral(" IQ components scaled by 32768, rounded and clipped to signed 16-bit."):
                     format==IqRecordingFormat::Ci8?QStringLiteral(" IQ components scaled by 128, rounded and clipped to signed 8-bit."):QString{}) +
                    (rtlTimestampWorkaround.load(std::memory_order_relaxed) ? QStringLiteral(" Possible SoapyRTLSDR timestamp bug: compatibility correction applied; timestamp-only loss detection is not conclusive.") : QString{}) +
                    (stopReason.empty() ? QString{} : QStringLiteral(" Recording ended early: ") + QString::fromStdString(stopReason))}
            };
            QJsonObject capture{
                {QStringLiteral("core:sample_start"), 0},
                {QStringLiteral("core:frequency"), center},
                {QStringLiteral("core:datetime"), firstArrival.toString(Qt::ISODateWithMs)}
            };
            const auto metadata = QJsonDocument(QJsonObject{
                {QStringLiteral("global"), global},
                {QStringLiteral("captures"), QJsonArray{capture}},
                {QStringLiteral("annotations"), QJsonArray{}}
            }).toJson(QJsonDocument::Indented);
            // Write metadata to a temporary file first; never overwrite an
            // existing pair. Publish the data before committing the metadata.
            QSaveFile meta(metaPath);
            if (QFileInfo::exists(metaPath) || !meta.open(QIODevice::WriteOnly)) throw fileError("Open SigMF metadata", meta);
            if (meta.write(metadata) != metadata.size()) throw fileError("Write SigMF metadata", meta);
            if (!QFile::rename(part, dataPath)) throw std::runtime_error("Cannot finalize SigMF data file");
            if (!meta.commit()) {
                QFile::rename(dataPath, part);
                throw fileError("Finalize SigMF metadata", meta);
            }
            if (!stopReason.empty()) { std::lock_guard lock(mutex); error = std::move(stopReason); }
        } catch (const std::exception& e) {
            std::lock_guard lock(mutex); error = e.what();
        } catch (...) {
            std::lock_guard lock(mutex); error = "Unknown recording error";
        }
        done.store(true, std::memory_order_release);
    }
};

SigmfRecorder::SigmfRecorder(std::string directory, std::string hardware, double rate, double center,IqRecordingFormat format)
    : impl_(nullptr) {
    if(format!=IqRecordingFormat::Cf32 && format!=IqRecordingFormat::Ci16 && format!=IqRecordingFormat::Ci8)
        throw std::invalid_argument("Invalid IQ recording format");
    impl_=std::make_unique<Impl>(std::move(directory), std::move(hardware), rate, center,format);
}
SigmfRecorder::~SigmfRecorder() { finish(); join(); }
bool SigmfRecorder::accepting() const { return !impl_->ending.load() && !impl_->done.load(std::memory_order_acquire); }
void SigmfRecorder::finish(std::string reason) { impl_->finish(std::move(reason)); }
void SigmfRecorder::join() { if (impl_->thread.joinable()) impl_->thread.join(); }
void SigmfRecorder::enqueue(const IqBlock& block) {
    if (!accepting()) return;
    if(block.rtlTimestampWorkaround) impl_->rtlTimestampWorkaround.store(true,std::memory_order_relaxed);
    if (block.hardwareTimeNs && impl_->nextTime &&
        std::abs(static_cast<double>(*block.hardwareTimeNs) - static_cast<double>(*impl_->nextTime)) > 2.0e9 / impl_->rate) {
        finish("Hardware timestamp discontinuity");
        return;
    }
    if (block.hardwareTimeNs) impl_->nextTime = *block.hardwareTimeNs + std::llround(static_cast<double>(block.count) * 1e9 / impl_->rate);
    else impl_->nextTime.reset();
    std::size_t consumed=0;
    while(consumed<block.count) {
        if(!impl_->pending) {
            impl_->pending=impl_->queue.tryWrite();
            if(!impl_->pending) { finish("Recording queue full; stopped before dropping samples"); return; }
            impl_->pending->count=0;
            if(impl_->first) {
                impl_->firstArrival=QDateTime::currentDateTimeUtc();
                impl_->first=false;
            }
        }
        auto* slot=impl_->pending;
        const auto count=std::min(block.count-consumed,iqBlockSize-slot->count);
        std::copy_n(block.samples.begin()+static_cast<std::ptrdiff_t>(consumed),count,
                    slot->samples.begin()+static_cast<std::ptrdiff_t>(slot->count));
        consumed+=count;
        slot->count+=count;
        if(slot->count==iqBlockSize) {
            impl_->queue.publish();
            impl_->pending=nullptr;
        }
    }
}
RecordingStatus SigmfRecorder::status() const {
    RecordingStatus out;
    out.samples = impl_->written.load(std::memory_order_relaxed);
    out.bytesPerSample=impl_->format==IqRecordingFormat::Cf32?8:impl_->format==IqRecordingFormat::Ci16?4:2;
    out.basePath = impl_->base.toStdString();
    out.rtlTimestampWorkaround = impl_->rtlTimestampWorkaround.load(std::memory_order_relaxed);
    const bool done = impl_->done.load(std::memory_order_acquire);
    { std::lock_guard lock(impl_->mutex); out.error = done ? impl_->error : impl_->reason; }
    out.phase = done ? (out.error.empty() ? RecordingPhase::Completed : RecordingPhase::Failed)
                     : (impl_->ending.load() ? RecordingPhase::Finalizing : RecordingPhase::Recording);
    return out;
}
}
