#include "af_output.hpp"
#include "am_demod.hpp"
#include <QProcess>
#include <QByteArray>
#include <algorithm>
#include <bit>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <QtEndian>

namespace qw {
struct AfOutput::Impl {
    mutable std::mutex mutex;
    std::condition_variable_any ready;
    std::deque<QByteArray> queue;
    qsizetype queued=0;
    AfStatus state;
    std::string sink;
    std::jthread thread;
    static constexpr qsizetype limit=afRate*4/4; // 250 ms of float mono
    explicit Impl(std::string name):sink(std::move(name)) {
        if(sink!=nullSink) thread=std::jthread([this](std::stop_token stop){ run(stop); });
    }
    ~Impl() {
        thread.request_stop(); ready.notify_all();
        if(thread.joinable()) thread.join();
    }
    void fail(std::string message) {
        std::lock_guard lock(mutex); state.error=std::move(message); queue.clear(); queued=0;
    }
    void run(std::stop_token stop) {
        QProcess process;
        QStringList args{QStringLiteral("--raw"),QStringLiteral("--format=float32le"),QStringLiteral("--rate=48000"),
            QStringLiteral("--channels=1"),QStringLiteral("--latency-msec=80"),QStringLiteral("--client-name=Quadrawave"),
            QStringLiteral("--stream-name=Quadrawave AM")};
        if(sink!=defaultSink) args.append(QStringLiteral("--device=")+QString::fromStdString(sink.starts_with("pulse:") ? sink.substr(6) : sink));
        process.start(QStringLiteral("paplay"),args,QIODevice::ReadWrite);
        if(!process.waitForStarted(1000)) { fail(process.errorString().toStdString()); return; }
        QByteArray lastError;
        while(!stop.stop_requested()) {
            QByteArray block;
            {
                std::unique_lock lock(mutex);
                ready.wait_for(lock,stop,std::chrono::milliseconds(50),[&]{return !queue.empty();});
                if(stop.stop_requested()) break;
                if(!queue.empty()) {
                    block=std::move(queue.front()); queue.pop_front(); queued-=block.size();
                }
            }
            if(process.state()!=QProcess::Running || process.waitForFinished(0)) {
                fail("Audio output exited: "+(lastError+process.readAllStandardError()).toStdString()); break;
            }
            if(!block.isEmpty()) {
                if(process.bytesToWrite()+block.size()>limit) {
                    std::lock_guard lock(mutex); state.dropped+=static_cast<std::uint64_t>(block.size()/4);
                } else if(process.write(block)!=block.size()) {
                    fail("Could not write audio output"); break;
                }
            }
            if(process.bytesToWrite()>0) process.waitForBytesWritten(10);
            lastError=(lastError+process.readAllStandardError()).right(4096); // keep stderr bounded
        }
        if(process.state()!=QProcess::NotRunning) { process.kill(); process.waitForFinished(500); }
    }
};
AfOutput::AfOutput(std::string sink):impl_(std::make_unique<Impl>(std::move(sink))) {}
AfOutput::~AfOutput()=default;
void AfOutput::enqueue(std::span<const float> samples,float volume) {
    auto& s=*impl_;
    QByteArray bytes;
    if(s.sink!=nullSink) {
        bytes.resize(static_cast<qsizetype>(samples.size()*4));
        for(std::size_t i=0;i<samples.size();++i)
            qToLittleEndian(std::bit_cast<quint32>(std::clamp(samples[i]*volume,-1.0f,1.0f)),bytes.data()+i*4);
    }
    std::lock_guard lock(s.mutex);
    if(!s.state.error.empty()) return;
    s.state.frames+=samples.size();
    if(s.sink==nullSink || bytes.isEmpty()) return;
    if(s.queued+bytes.size()>Impl::limit) { s.state.dropped+=samples.size(); return; }
    s.queued+=bytes.size(); s.queue.push_back(std::move(bytes)); s.ready.notify_one();
}
AfStatus AfOutput::status() const { std::lock_guard lock(impl_->mutex); return impl_->state; }
}
