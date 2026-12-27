// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "af_output.hpp"
#include "demodulator.hpp"
#include "sro_controller.hpp"
#include <stdexcept>
#include <QByteArray>
#include <algorithm>
#include <bit>
#include <chrono>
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
    std::uint64_t revision=1;
    const unsigned channels;
    const qsizetype frameBytes,limit,targetBytes;
    const AfSinkFactory factory;
    std::jthread thread;
    explicit Impl(std::string name,unsigned count,AfSinkFactory create):sink(std::move(name)),channels(count),
        frameBytes(static_cast<qsizetype>(count)*4),limit(static_cast<qsizetype>(afRate)*frameBytes/4),
        targetBytes(static_cast<qsizetype>(afRate*SroController::targetSeconds)*frameBytes),
        factory(create?std::move(create):AfSinkFactory{makePlatformAfSink}) {
        if(channels!=1 && channels!=2) throw std::invalid_argument("Invalid AF channel count");
        state.switching=sink!=nullSink;
        thread=std::jthread([this](std::stop_token stop){ run(stop); });
    }
    ~Impl() {
        thread.request_stop(); ready.notify_all();
        if(thread.joinable()) thread.join();
    }
    void discardQueue() {
        state.dropped+=static_cast<std::uint64_t>(queued/frameBytes);
        queue.clear(); queued=0;
    }
    void resetFeedback() { state.correctionPpm=0; state.queuedMs=0; state.sroActive=false; }
    void fail(std::uint64_t generation,std::string message) {
        std::lock_guard lock(mutex);
        if(generation!=revision) return;
        state.error=std::move(message); state.switching=false; discardQueue(); resetFeedback();
    }
    void run(std::stop_token stop) {
        using Clock=std::chrono::steady_clock;
        std::unique_ptr<AfSink> output;
        SroController controller;
        std::uint64_t applied=0,previousUnderruns=0;
        bool priming=true;
        auto lastControl=Clock::now();
        while(!stop.stop_requested()) {
            std::string nextSink;
            bool changed=false;
            {
                std::unique_lock lock(mutex);
                if(output) ready.wait_for(lock,stop,std::chrono::milliseconds(5),[&]{return revision!=applied;});
                else ready.wait(lock,stop,[&]{return revision!=applied;});
                if(stop.stop_requested()) break;
                if(revision!=applied) { applied=revision; nextSink=sink; changed=true; }
            }
            try {
                if(changed) {
                    output.reset(); controller.reset(); priming=true; previousUnderruns=0;
                    if(nextSink==nullSink) continue;
                    output=factory();
                    output->open(nextSink,channels,[&] {
                        std::lock_guard lock(mutex); return stop.stop_requested()||revision!=applied;
                    });
                    std::lock_guard lock(mutex);
                    if(revision==applied) state.switching=false;
                    lastControl=Clock::now();
                    continue;
                }
                if(!output) continue;
                output->poll();
                const auto underruns=output->underruns();
                auto writable=std::min(output->writableBytes(),static_cast<std::size_t>(limit));
                writable-=writable%static_cast<std::size_t>(frameBytes);
                QByteArray block;
                {
                    std::lock_guard lock(mutex);
                    if(applied!=revision) continue;
                    if(underruns!=previousUnderruns) {
                        state.underruns+=underruns-previousUnderruns; previousUnderruns=underruns;
                        controller.reset(); resetFeedback(); priming=true;
                    }
                    // Accumulate a reserve before filling the playback buffer.
                    // Bound startup even if the server negotiates a larger buffer.
                    if(priming && queued>=targetBytes+std::min(static_cast<qsizetype>(writable),
                        static_cast<qsizetype>(afRate)*frameBytes*80/1000)) {
                        priming=false; lastControl=Clock::now();
                    }
                    if(!priming && writable && queued) {
                        auto count=std::min(static_cast<qsizetype>(writable),queued);
                        block.reserve(count);
                        while(count>0 && !queue.empty()) {
                            auto& front=queue.front();
                            const auto n=std::min(count,front.size());
                            block.append(front.constData(),n);
                            if(n==front.size()) queue.pop_front(); else front.remove(0,n);
                            queued-=n; count-=n;
                        }
                    }
                    const auto now=Clock::now();
                    const double seconds=static_cast<double>(queued/frameBytes)/afRate;
                    state.queuedMs=1000*seconds;
                    const double dt=std::chrono::duration<double>(now-lastControl).count();
                    if(!priming && dt>=.1) {
                        state.correctionPpm=controller.update(seconds,dt);
                        state.sroActive=true;
                        lastControl=now;
                    }
                }
                if(!block.isEmpty()) {
                    {
                        std::lock_guard lock(mutex);
                        if(applied!=revision) {
                            state.dropped+=static_cast<std::uint64_t>(block.size()/frameBytes);
                            continue;
                        }
                    }
                    try { output->write({block.constData(),static_cast<std::size_t>(block.size())}); }
                    catch(...) {
                        std::lock_guard lock(mutex);
                        state.dropped+=static_cast<std::uint64_t>(block.size()/frameBytes);
                        throw;
                    }
                }
            } catch(const std::exception& e) { fail(applied,e.what()); output.reset(); }
        }
    }
};
AfOutput::AfOutput(std::string sink,unsigned channels,AfSinkFactory factory)
    :impl_(std::make_unique<Impl>(std::move(sink),channels,std::move(factory))) {}
AfOutput::~AfOutput()=default;
void AfOutput::setSink(std::string sink) {
    auto& s=*impl_;
    std::lock_guard lock(s.mutex);
    if(s.sink==sink && s.state.error.empty()) return;
    s.discardQueue(); s.sink=std::move(sink); ++s.revision;
    s.state.error.clear(); s.state.switching=s.sink!=nullSink; s.resetFeedback();
    s.ready.notify_one();
}
void AfOutput::enqueue(std::span<const float> samples,float volume) {
    auto& s=*impl_;
    std::lock_guard lock(s.mutex);
    if(samples.size()%s.channels) throw std::invalid_argument("Incomplete AF frame");
    const auto frames=samples.size()/s.channels;
    s.state.frames+=frames;
    if(s.sink==nullSink || samples.empty()) return;
    if(!s.state.error.empty()) { s.state.dropped+=frames; return; }
    const auto length=static_cast<qsizetype>(samples.size()*4);
    if(s.queued+length>s.limit) { s.state.dropped+=frames; return; }
    QByteArray bytes; bytes.resize(length);
    for(std::size_t i=0;i<samples.size();++i)
        qToLittleEndian(std::bit_cast<quint32>(std::clamp(samples[i]*volume,-1.0f,1.0f)),bytes.data()+i*4);
    s.queued+=bytes.size(); s.queue.push_back(std::move(bytes)); s.ready.notify_one();
}
AfStatus AfOutput::status() const { std::lock_guard lock(impl_->mutex); return impl_->state; }
}
