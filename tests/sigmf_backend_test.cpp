#include "sigmf_backend.hpp"
#include "test_support.hpp"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QtEndian>
#include <bit>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);QTemporaryDir dir;check(dir.isValid(),"Cannot create temp directory");const auto base=dir.filePath("capture");
    QFile meta(base+".sigmf-meta");check(meta.open(QIODevice::WriteOnly),"Cannot write metadata");meta.write(R"({"global":{"core:datatype":"cf32_le","core:sample_rate":48000},"captures":[{"core:sample_start":0,"core:frequency":7100000}]})");meta.close();
    QFile data(base+".sigmf-data");check(data.open(QIODevice::WriteOnly),"Cannot write IQ data");char bytes[8];qToLittleEndian(std::bit_cast<quint32>(0.5f),bytes);qToLittleEndian(std::bit_cast<quint32>(-0.25f),bytes+4);data.write(bytes,8);data.close();
    auto backend=qw::makeSigmfBackend((base+".sigmf-meta").toStdString());backend->open(0);const auto snapshot=backend->snapshot();check(snapshot.playback&&snapshot.playbackSamples==1,"Incorrect SigMF snapshot");
    backend->startStream();std::array<qw::IqSample,8> samples{};const auto result=backend->readStream(samples);check(result.kind==qw::ReadKind::Samples&&result.count==1&&samples[0]==qw::IqSample(0.5f,-0.25f),"Incorrect SigMF IQ data");
    check(backend->readStream(samples).kind==qw::ReadKind::EndOfStream,"SigMF end not reported");backend->stopStream();backend->close();
}
