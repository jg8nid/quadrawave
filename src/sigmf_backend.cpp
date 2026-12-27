// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sigmf_backend.hpp"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

namespace qw {
namespace {
using Clock=std::chrono::steady_clock;
class SigmfBackend final : public Backend {
    QString base_;
    QFile data_;
    double rate_=0,center_=0;
    IqRecordingFormat format_=IqRecordingFormat::Cf32;
    std::size_t bytesPerSample_=8;
    std::uint64_t total_=0,read_=0;
    Clock::time_point next_{};
    bool streaming_=false;
    std::array<char,iqBlockSize*8> bytes_{};
public:
    explicit SigmfBackend(const std::string& path) : base_(QString::fromStdString(path)) {
        if(base_.endsWith(QStringLiteral(".sigmf-meta"))||base_.endsWith(QStringLiteral(".sigmf-data"))) base_.chop(11);
        else throw std::invalid_argument("Select a .sigmf-meta or .sigmf-data file");
        base_=QFileInfo(base_).absoluteFilePath();
    }
    std::vector<DeviceInfo> scan() override { return {{"SigMF: "+QFileInfo(base_).fileName().toStdString(),{}}}; }
    void open(std::size_t index) override {
        if(index!=0||data_.isOpen()) throw std::logic_error("Invalid SigMF receiver");
        QFile meta(base_+QStringLiteral(".sigmf-meta"));
        if(!meta.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open SigMF metadata: "+meta.errorString().toStdString());
        if(meta.size()>16*1024*1024) throw std::runtime_error("SigMF metadata is too large");
        QJsonParseError error;
        const auto doc=QJsonDocument::fromJson(meta.readAll(),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isObject()) throw std::runtime_error("Invalid SigMF JSON metadata");
        const auto root=doc.object(),global=root.value("global").toObject();
        const auto captures=root.value("captures").toArray();
        const auto datatype=global.value("core:datatype").toString();
        if(datatype==QStringLiteral("cf32_le")) {format_=IqRecordingFormat::Cf32;bytesPerSample_=8;}
        else if(datatype==QStringLiteral("ci16_le")) {format_=IqRecordingFormat::Ci16;bytesPerSample_=4;}
        else if(datatype==QStringLiteral("ci8")) {format_=IqRecordingFormat::Ci8;bytesPerSample_=2;}
        else throw std::runtime_error("Unsupported SigMF datatype (requires cf32_le, ci16_le or ci8)");
        // One continuous interleaved channel with a fixed IQ center.
        if(global.value("core:num_channels").toDouble(1)!=1||captures.size()!=1||
           global.value("core:offset").toDouble(0)!=0||global.value("core:trailing_bytes").toDouble(0)!=0||
           global.contains("core:dataset")) throw std::runtime_error("Unsupported SigMF layout (requires one channel and one capture)");
        const auto capture=captures[0].toObject();
        if(capture.value("core:sample_start").toDouble(-1)!=0||capture.value("core:header_bytes").toDouble(0)!=0)
            throw std::runtime_error("Unsupported SigMF capture offset or header");
        rate_=global.value("core:sample_rate").toDouble(); center_=capture.value("core:frequency").toDouble(-1);
        if(!std::isfinite(rate_)||rate_<1||rate_>100e6||!std::isfinite(center_)||center_<0)
            throw std::runtime_error("Invalid SigMF sample rate or center frequency");
        data_.setFileName(base_+QStringLiteral(".sigmf-data"));
        if(!data_.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open SigMF data: "+data_.errorString().toStdString());
        if(data_.size()<=0||data_.size()%static_cast<qint64>(bytesPerSample_)!=0) { data_.close(); throw std::runtime_error("Invalid SigMF data length"); }
        total_=static_cast<std::uint64_t>(data_.size()/static_cast<qint64>(bytesPerSample_));
    }
    void close() override { streaming_=false; data_.close(); }
    void selectChannel(std::size_t channel) override { if(channel!=0) throw std::out_of_range("SigMF has one RX channel"); }
    Snapshot snapshot() override {
        if(!data_.isOpen()) throw std::logic_error("No SigMF file attached");
        Snapshot s; s.deviceName="SigMF: "+QFileInfo(base_).fileName().toStdString();
        s.channelCount=1; s.tuning.centerHz=center_; s.tuning.sampleRateHz=rate_;
        s.playback=true; s.playbackSamples=total_; return s;
    }
    void write(const std::string&,const std::string&) override { throw std::logic_error("SigMF receiver settings are read-only"); }
    void refreshLiveSettings(Snapshot& s) override { s=snapshot(); }
    void setCenterFrequency(double) override { throw std::logic_error("SigMF center frequency is fixed"); }
    void startStream() override {
        if(!data_.isOpen()||!data_.seek(0)) throw std::runtime_error("Cannot rewind SigMF data");
        read_=0; streaming_=true; next_=Clock::now();
    }
    ReadResult readStream(std::span<IqSample> samples) override {
        if(!streaming_) throw std::logic_error("SigMF stream is not active");
        if(read_==total_) return {ReadKind::EndOfStream,0,{},false,false};
        const auto chunk=std::max<std::size_t>(1,static_cast<std::size_t>(rate_*.01));
        const auto count=std::min({static_cast<std::uint64_t>(samples.size()),static_cast<std::uint64_t>(iqBlockSize),static_cast<std::uint64_t>(chunk),total_-read_});
        if(count==0) return {ReadKind::Empty,0,{},false,false};
        const auto size=static_cast<qint64>(count*bytesPerSample_);
        qint64 got=0;
        while(got<size) {
            const auto n=data_.read(bytes_.data()+got,size-got);
            if(n<=0) throw std::runtime_error("SigMF data was truncated or could not be read");
            got+=n;
        }
        static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559);
        for(std::size_t i=0;i<count;++i) {
            if(format_==IqRecordingFormat::Cf32)
                samples[i]={std::bit_cast<float>(qFromLittleEndian<quint32>(bytes_.data()+8*i)),std::bit_cast<float>(qFromLittleEndian<quint32>(bytes_.data()+8*i+4))};
            else if(format_==IqRecordingFormat::Ci16)
                samples[i]={std::bit_cast<std::int16_t>(qFromLittleEndian<quint16>(bytes_.data()+4*i))/32768.0f,
                            std::bit_cast<std::int16_t>(qFromLittleEndian<quint16>(bytes_.data()+4*i+2))/32768.0f};
            else samples[i]={std::bit_cast<std::int8_t>(bytes_[2*i])/128.0f,std::bit_cast<std::int8_t>(bytes_[2*i+1])/128.0f};
        }
        // Pace against the nominal sample clock. After a long DSP/scheduler
        // stall, resume rather than bursting the whole backlog at once.
        const auto now=Clock::now();
        if(now-next_>std::chrono::milliseconds(50)) next_=now;
        next_+=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(static_cast<double>(count)/rate_));
        std::this_thread::sleep_until(next_);
        read_+=count;
        return {ReadKind::Samples,static_cast<std::size_t>(count),{},false,false};
    }
    void stopStream() override { streaming_=false; }
};
}
std::unique_ptr<Backend> makeSigmfBackend(const std::string& path) { return std::make_unique<SigmfBackend>(path); }
}
