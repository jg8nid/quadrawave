// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_recorder.hpp"
#include "demodulator.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <limits>
#include <semaphore>
#include <stdexcept>
#include <thread>

namespace qw {
QByteArray audioWaveHeader(AudioFileFormat format,unsigned channels,std::uint64_t dataBytes) {
    if((channels!=1 && channels!=2) || (format!=AudioFileFormat::Wav && format!=AudioFileFormat::Rf64) ||
       dataBytes%(channels*2)!=0 || dataBytes>static_cast<std::uint64_t>(std::numeric_limits<qint64>::max())-80 ||
       (format==AudioFileFormat::Wav && dataBytes>0xffffffffULL-36)) throw std::invalid_argument("Invalid WAV format or size");
    const bool rf64=format==AudioFileFormat::Rf64;
    QByteArray header(rf64?80:44,'\0');auto* p=header.data();
    std::memcpy(p,rf64?"RF64":"RIFF",4);qToLittleEndian<quint32>(rf64?0xffffffffU:static_cast<quint32>(36+dataBytes),p+4);
    std::memcpy(p+8,"WAVE",4);
    int fmt=12;
    if(rf64) {
        std::memcpy(p+12,"ds64",4);qToLittleEndian<quint32>(28,p+16);
        qToLittleEndian<quint64>(72+dataBytes,p+20);qToLittleEndian<quint64>(dataBytes,p+28);
        qToLittleEndian<quint64>(dataBytes/(channels*2),p+36);qToLittleEndian<quint32>(0,p+44);
        fmt=48;
    }
    std::memcpy(p+fmt,"fmt ",4);qToLittleEndian<quint32>(16,p+fmt+4);qToLittleEndian<quint16>(1,p+fmt+8);
    qToLittleEndian<quint16>(static_cast<quint16>(channels),p+fmt+10);qToLittleEndian<quint32>(afRate,p+fmt+12);
    qToLittleEndian<quint32>(afRate*channels*2,p+fmt+16);qToLittleEndian<quint16>(static_cast<quint16>(channels*2),p+fmt+20);
    qToLittleEndian<quint16>(16,p+fmt+22);std::memcpy(p+fmt+24,"data",4);
    qToLittleEndian<quint32>(rf64?0xffffffffU:static_cast<quint32>(dataBytes),p+fmt+28);
    return header;
}
struct AudioRecorder::Impl {
    static constexpr std::size_t slotCount=64,slotSamples=65536;
    struct Slot {std::array<float,slotSamples> samples;std::size_t count=0;};
    QFile file;
    const unsigned channels;
    const AudioFileFormat format;
    std::array<Slot,slotCount> blocks;
    std::atomic<std::uint64_t> head{0},tail{0};
    std::counting_semaphore<slotCount+1> ready{0};
    // Only the DSP producer and finish() use this gate; the writer never does.
    std::mutex producerGate;
    mutable std::mutex stateMutex;
    std::atomic<bool> accepting{true},overflow{false};
    RecordingStatus state;
    std::thread writer;
    explicit Impl(const std::string& directory,unsigned n,AudioFileFormat f):channels(n),format(f) {
        if(n!=1 && n!=2)throw std::invalid_argument("Invalid audio channel count");
        const auto initialHeader=audioWaveHeader(format,channels,0);
        QDir dir(QString::fromStdString(directory));
        if(!dir.exists())throw std::runtime_error("Audio recording directory does not exist");
        const auto stamp=QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz");
        bool opened=false;
        for(int i=0;i<1000;++i) {
            const auto suffix=i?QStringLiteral("_%1").arg(i):QString{};
            file.setFileName(dir.filePath(QStringLiteral("audio_%1%2.wav").arg(stamp,suffix)));
            if(file.open(QIODevice::WriteOnly|QIODevice::NewOnly)){opened=true;break;}
            if(!QFile::exists(file.fileName()))break;
        }
        if(!opened)throw std::runtime_error("Cannot create audio recording: "+file.errorString().toStdString());
        state.phase=RecordingPhase::Recording;state.basePath=file.fileName().toStdString();
        if(file.write(initialHeader)!=initialHeader.size())throw std::runtime_error("Cannot write WAV header");
        writer=std::thread([this]{run();});
    }
    ~Impl(){finish({});join();}
    void finish(std::string reason) {
        std::lock_guard gate(producerGate);
        {std::lock_guard lock(stateMutex);if(!reason.empty() && state.error.empty())state.error=std::move(reason);
         if(state.phase==RecordingPhase::Recording)state.phase=RecordingPhase::Finalizing;}
        if(accepting.exchange(false))ready.release();
    }
    void join(){if(writer.joinable())writer.join();}
    void run() {
        std::uint64_t bytes=0;
        std::array<char,slotSamples*2> block{};
        for(;;) {
            ready.acquire();
            const auto pos=tail.load(std::memory_order_relaxed);
            if(pos==head.load(std::memory_order_acquire)) {if(!accepting.load())break;continue;}
            const auto& slot=blocks[pos%slotCount];
            const auto blockBytes=slot.count*2;
            const auto limit=format==AudioFileFormat::Wav?0xffffffffULL-36:static_cast<std::uint64_t>(std::numeric_limits<qint64>::max())-80;
            if(blockBytes>limit-bytes) {
                std::lock_guard lock(stateMutex);state.error="WAV file size limit reached";accepting=false;break;
            }
            for(std::size_t i=0;i<slot.count;++i) {
                const auto value=std::isfinite(slot.samples[i])?std::clamp(slot.samples[i],-1.f,1.f):0.f;
                const auto sample=static_cast<qint16>(std::lround(value<0?value*32768.f:value*32767.f));
                qToLittleEndian<qint16>(sample,block.data()+i*2);
            }
            if(file.write(block.data(),static_cast<qint64>(blockBytes))!=static_cast<qint64>(blockBytes)) {
                std::lock_guard lock(stateMutex);state.error="WAV write error";accepting=false;break;
            }
            bytes+=blockBytes;tail.store(pos+1,std::memory_order_release);
            {std::lock_guard lock(stateMutex);state.samples=bytes/(channels*2);}
        }
        const auto header=audioWaveHeader(format,channels,bytes);
        const bool ok=file.seek(0) && file.write(header)==header.size() && file.flush();file.close();
        std::lock_guard lock(stateMutex);
        if(overflow.load() && state.error.empty())state.error="Audio recording queue overflow or channel mismatch";
        if(!ok && state.error.empty())state.error="Cannot finalize WAV header";
        state.phase=state.error.empty()?RecordingPhase::Completed:RecordingPhase::Failed;
    }
};
AudioRecorder::AudioRecorder(const std::string& directory,unsigned channels,AudioFileFormat format):impl_(std::make_unique<Impl>(directory,channels,format)) {}
AudioRecorder::~AudioRecorder()=default;
void AudioRecorder::enqueue(std::span<const float> samples,unsigned channels) noexcept {
    auto& s=*impl_;if(!s.accepting.load(std::memory_order_relaxed) || samples.empty())return;
    std::unique_lock gate(s.producerGate,std::try_to_lock);
    if(!gate || !s.accepting.load())return; // finish() is stopping the recorder.
    const auto pos=s.head.load(std::memory_order_relaxed);
    if(channels!=s.channels || samples.size()%channels || samples.size()>Impl::slotSamples || pos-s.tail.load(std::memory_order_acquire)>=Impl::slotCount) {
        s.overflow=true;s.accepting=false;s.ready.release();return;
    }
    auto& slot=s.blocks[pos%Impl::slotCount];slot.count=samples.size();
    std::copy(samples.begin(),samples.end(),slot.samples.begin());
    s.head.store(pos+1,std::memory_order_release);s.ready.release();
}
void AudioRecorder::finish(std::string reason){impl_->finish(std::move(reason));}
void AudioRecorder::join(){impl_->join();}
RecordingStatus AudioRecorder::status() const {std::lock_guard lock(impl_->stateMutex);return impl_->state;}
}
