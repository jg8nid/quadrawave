// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sigmf_backend.hpp"
#include "sigmf_recorder.hpp"
#include "rtl_timestamp_compat.hpp"
#include "test_support.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEndian>
#include <array>
#include <bit>
#include <limits>

namespace {
void playbackCf32Fixture(const QString& base) {
    QFile meta(base+".sigmf-meta");check(meta.open(QIODevice::WriteOnly),"Cannot write metadata");meta.write(R"({"global":{"core:datatype":"cf32_le","core:sample_rate":48000},"captures":[{"core:sample_start":0,"core:frequency":7100000}]})");meta.close();
    QFile data(base+".sigmf-data");check(data.open(QIODevice::WriteOnly),"Cannot write IQ data");char bytes[8];qToLittleEndian(std::bit_cast<quint32>(0.5f),bytes);qToLittleEndian(std::bit_cast<quint32>(-0.25f),bytes+4);data.write(bytes,8);data.close();
    auto backend=qw::makeSigmfBackend((base+".sigmf-meta").toStdString());backend->open(0);const auto snapshot=backend->snapshot();check(snapshot.playback&&snapshot.playbackSamples==1,"Incorrect SigMF snapshot");
    backend->startStream();std::array<qw::IqSample,8> samples{};const auto result=backend->readStream(samples);check(result.kind==qw::ReadKind::Samples&&result.count==1&&samples[0]==qw::IqSample(0.5f,-0.25f),"Incorrect SigMF IQ data");
    check(backend->readStream(samples).kind==qw::ReadKind::EndOfStream,"SigMF end not reported");backend->stopStream();backend->close();
}
void recordAndReplay(const QString& directory,qw::IqRecordingFormat format,const char* datatype,int bytesPerSample,const QByteArray& expected) {
    qw::SigmfRecorder recorder(directory.toStdString(),"test",48000,7100000,format);
    qw::IqBlock block{};block.count=4;
    block.samples[0]={-1.0f,1.0f};block.samples[1]={0.5f,-0.25f};block.samples[2]={2.0f,-2.0f};block.samples[3]={0.0f,1.0f/128.0f};
    recorder.enqueue(block);recorder.finish();recorder.join();
    const auto status=recorder.status();check(status.phase==qw::RecordingPhase::Completed,"Recording failed");
    check(status.samples==4 && status.bytesPerSample==bytesPerSample,"Incorrect recording counters");
    const auto base=QString::fromStdString(status.basePath);
    QFile meta(base+".sigmf-meta");check(meta.open(QIODevice::ReadOnly),"Missing recorded metadata");
    const auto global=QJsonDocument::fromJson(meta.readAll()).object().value("global").toObject();
    check(global.value("core:datatype").toString()==QString::fromLatin1(datatype),"Incorrect datatype in metadata");
    QFile data(base+".sigmf-data");check(data.open(QIODevice::ReadOnly),"Missing recorded data");const auto bytes=data.readAll();
    check(bytes.size()==4*bytesPerSample,"Incorrect data size");
    if(!expected.isEmpty())check(bytes==expected,"Incorrect integer bytes or interleaving");
    auto backend=qw::makeSigmfBackend((base+".sigmf-data").toStdString());backend->open(0);check(backend->snapshot().playbackSamples==4,"Incorrect playback length");backend->startStream();
    std::array<qw::IqSample,8> decoded{};const auto read=backend->readStream(decoded);check(read.count==4,"Incorrect playback sample count");
    check(decoded[0].real()==-1.0f && decoded[1]==qw::IqSample(0.5f,-0.25f),"Incorrect normalized IQ playback");
    if(format==qw::IqRecordingFormat::Cf32)check(decoded[2]==qw::IqSample(2.0f,-2.0f),"CF32 must preserve samples outside unit range");
    else {const float max=format==qw::IqRecordingFormat::Ci16?32767.0f/32768.0f:127.0f/128.0f;check(decoded[0].imag()==max && decoded[2]==qw::IqSample(max,-1.0f),"Integer IQ clipping is incorrect");}
    check(decoded[3]==qw::IqSample(0.0f,1.0f/128.0f),"Incorrect small integer IQ sample");
    check(backend->readStream(decoded).kind==qw::ReadKind::EndOfStream,"Recorded IQ end not reported");backend->stopStream();backend->close();
}
void nonFiniteInteger(const QString& directory) {
    qw::SigmfRecorder recorder(directory.toStdString(),"test",48000,7100000,qw::IqRecordingFormat::Ci8);
    qw::IqBlock block{};block.count=1;block.samples[0]={std::numeric_limits<float>::quiet_NaN(),0};recorder.enqueue(block);recorder.finish();recorder.join();
    check(recorder.status().phase==qw::RecordingPhase::Failed,"Non-finite integer IQ must fail");
}
void shortBlockBurst(const QString& directory) {
    qw::SigmfRecorder recorder(directory.toStdString(),"test",2048000,6100000,qw::IqRecordingFormat::Ci8);
    qw::IqBlock block{};block.count=17;
    constexpr int blocks=1000;
    for(int n=0;n<blocks;++n) {
        for(std::size_t i=0;i<block.count;++i) {
            const bool alternate=(static_cast<std::size_t>(n)*block.count+i)%2!=0;
            block.samples[i]=alternate?qw::IqSample(-0.5f,0.25f):qw::IqSample(0.5f,-0.25f);
        }
        recorder.enqueue(block);
    }
    recorder.finish();recorder.join();
    const auto status=recorder.status();
    check(status.phase==qw::RecordingPhase::Completed && status.samples==blocks*block.count,"Short IQ burst was not recorded completely");
    QFile data(QString::fromStdString(status.basePath)+".sigmf-data");
    check(data.open(QIODevice::ReadOnly),"Missing short-block recording");
    const auto bytes=data.readAll();
    check(bytes.size()==static_cast<qsizetype>(blocks*block.count*2),"Short-block recording size is incorrect");
    for(qsizetype i=0;i<bytes.size();i+=4)
        check(bytes.mid(i,4)==QByteArray::fromHex("40e0c020"),"Short-block recording order is incorrect");
}
void discontinuityFlushesPending(const QString& directory) {
    qw::SigmfRecorder recorder(directory.toStdString(),"test",48000,6100000,qw::IqRecordingFormat::Ci8);
    qw::IqBlock block{};block.count=3;block.hardwareTimeNs=0;
    block.samples[0]={0.5f,-0.25f};block.samples[1]=block.samples[0];block.samples[2]=block.samples[0];
    recorder.enqueue(block);
    block.hardwareTimeNs=1000000000;
    recorder.enqueue(block);
    recorder.join();
    const auto status=recorder.status();
    check(status.phase==qw::RecordingPhase::Failed && status.error=="Hardware timestamp discontinuity","Discontinuity was not reported");
    check(status.samples==3,"Samples preceding a discontinuity were lost");
    QFile data(QString::fromStdString(status.basePath)+".sigmf-data");
    check(data.open(QIODevice::ReadOnly) && data.readAll()==QByteArray::fromHex("40e040e040e0"),"Pending IQ was not flushed on discontinuity");
}
void recordsTimestampWarning(const QString& directory) {
    qw::SigmfRecorder recorder(directory.toStdString(),"test",48000,6100000,qw::IqRecordingFormat::Ci8);
    qw::IqBlock block{};block.count=2;block.rtlTimestampWorkaround=true;
    recorder.enqueue(block);
    check(recorder.status().rtlTimestampWorkaround,"Timestamp warning must be visible during recording");
    recorder.finish();recorder.join();
    const auto status=recorder.status();
    check(status.phase==qw::RecordingPhase::Completed && status.rtlTimestampWorkaround,"Timestamp warning must survive finalization");
    QFile meta(QString::fromStdString(status.basePath)+".sigmf-meta");
    check(meta.open(QIODevice::ReadOnly) && meta.readAll().contains("Possible SoapyRTLSDR timestamp bug"),"Metadata must preserve the warning");
}
void recordsLegacyTimestampStream(const QString& directory) {
    constexpr double rate=1536000;
    qw::RtlTimestampCompat compat;compat.reset(rate,true);
    qw::SigmfRecorder recorder(directory.toStdString(),"test",rate,6100000,qw::IqRecordingFormat::Ci8);
    qw::IqBlock block{};block.count=8192;
    for(int i=0;i<20;++i) {
        // Each nine-fragment driver's buffer advances its clock by twice its IQ size.
        const long long ticks=static_cast<long long>(i)*8192+(i/9)*73728;
        const auto raw=std::llround(static_cast<long double>(ticks)*1e9L/rate);
        block.hardwareTimeNs=compat.process(raw,block.count,(i%9)!=8);
        block.rtlTimestampWorkaround=compat.active();
        recorder.enqueue(block);
    }
    recorder.finish();recorder.join();
    const auto status=recorder.status();
    check(status.phase==qw::RecordingPhase::Completed && status.samples==20*8192 && status.rtlTimestampWorkaround,
          "Legacy timestamp stream must record with a warning");
}
void recordingFailures(const QString& directory) {
    // Historical tests covered an unavailable directory and stopping before
    // the first sample; neither should leave completed SigMF files.
    qw::SigmfRecorder missing((directory+"/missing").toStdString(),"test",48000,7100000);
    missing.finish();missing.join();
    check(missing.status().phase==qw::RecordingPhase::Failed,"Missing recording directory must fail");
    qw::SigmfRecorder empty(directory.toStdString(),"test",48000,7100000);
    empty.finish();empty.join();
    check(empty.status().phase==qw::RecordingPhase::Failed,"Recording without samples must fail");
    const auto base=QString::fromStdString(empty.status().basePath);
    check(!QFile::exists(base+".sigmf-data") && !QFile::exists(base+".sigmf-meta") && !QFile::exists(base+".sigmf-data.part"),"Empty recording left files behind");
}
void rejectsInvalidLength(const QString& base,const char* datatype,int length) {
    QFile meta(base+".sigmf-meta");check(meta.open(QIODevice::WriteOnly),"Cannot write invalid fixture metadata");
    meta.write(QByteArray("{\"global\":{\"core:datatype\":\"")+datatype+"\",\"core:sample_rate\":48000},\"captures\":[{\"core:sample_start\":0,\"core:frequency\":7100000}]}");meta.close();
    QFile data(base+".sigmf-data");check(data.open(QIODevice::WriteOnly),"Cannot write invalid fixture data");data.write(QByteArray(length,'\0'));data.close();
    auto backend=qw::makeSigmfBackend((base+".sigmf-meta").toStdString());
    rejects([&]{backend->open(0);},"Incomplete IQ pairs must be rejected");
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);QTemporaryDir dir;check(dir.isValid(),"Cannot create temp directory");
    playbackCf32Fixture(dir.filePath("fixture"));
    recordAndReplay(dir.path(),qw::IqRecordingFormat::Cf32,"cf32_le",8,{});
    recordAndReplay(dir.path(),qw::IqRecordingFormat::Ci16,"ci16_le",4,QByteArray::fromHex("0080ff7f004000e0ff7f008000000001"));
    recordAndReplay(dir.path(),qw::IqRecordingFormat::Ci8,"ci8",2,QByteArray::fromHex("807f40e07f800001"));
    nonFiniteInteger(dir.path());
    shortBlockBurst(dir.path());
    discontinuityFlushesPending(dir.path());
    recordsTimestampWarning(dir.path());
    recordsLegacyTimestampStream(dir.path());
    recordingFailures(dir.path());
    rejectsInvalidLength(dir.filePath("invalid_ci8"),"ci8",1);
    rejectsInvalidLength(dir.filePath("invalid_ci16"),"ci16_le",2);
}
