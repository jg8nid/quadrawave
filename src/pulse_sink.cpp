// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "af_sink.hpp"
#include "demodulator.hpp"
#include <QLibrary>
#include <QProcess>
#include <chrono>
#include <stdexcept>
#include <thread>
#include <limits>
// Use installed headers when available. Otherwise the following subset of
// the public, stable libpulse.so.0 C ABI permits building without libpulse-dev.
#if __has_include(<pulse/pulseaudio.h>)
#include <pulse/pulseaudio.h>
#else
extern "C" {
struct pa_mainloop; struct pa_mainloop_api; struct pa_context; struct pa_stream;
struct pa_spawn_api; struct pa_channel_map; struct pa_cvolume;
enum pa_context_state_t { PA_CONTEXT_UNCONNECTED, PA_CONTEXT_CONNECTING, PA_CONTEXT_AUTHORIZING,
    PA_CONTEXT_SETTING_NAME, PA_CONTEXT_READY, PA_CONTEXT_FAILED, PA_CONTEXT_TERMINATED };
enum pa_stream_state_t { PA_STREAM_UNCONNECTED, PA_STREAM_CREATING, PA_STREAM_READY, PA_STREAM_FAILED, PA_STREAM_TERMINATED };
enum pa_context_flags_t { PA_CONTEXT_NOFLAGS=0 };
enum pa_stream_flags_t { PA_STREAM_NOFLAGS=0 };
enum pa_seek_mode_t { PA_SEEK_RELATIVE=0 };
enum pa_sample_format_t { PA_SAMPLE_INVALID=-1, PA_SAMPLE_FLOAT32LE=5 };
struct pa_sample_spec { pa_sample_format_t format; std::uint32_t rate; std::uint8_t channels; };
struct pa_buffer_attr { std::uint32_t maxlength,tlength,prebuf,minreq,fragsize; };
pa_mainloop* pa_mainloop_new();
void pa_mainloop_free(pa_mainloop*);
pa_mainloop_api* pa_mainloop_get_api(pa_mainloop*);
int pa_mainloop_iterate(pa_mainloop*,int,int*);
pa_context* pa_context_new(pa_mainloop_api*,const char*);
int pa_context_connect(pa_context*,const char*,pa_context_flags_t,const pa_spawn_api*);
pa_context_state_t pa_context_get_state(const pa_context*);
int pa_context_errno(const pa_context*);
void pa_context_disconnect(pa_context*);
void pa_context_unref(pa_context*);
const char* pa_strerror(int);
pa_sample_format_t pa_parse_sample_format(const char*);
pa_stream* pa_stream_new(pa_context*,const char*,const pa_sample_spec*,const pa_channel_map*);
int pa_stream_connect_playback(pa_stream*,const char*,const pa_buffer_attr*,pa_stream_flags_t,const pa_cvolume*,pa_stream*);
pa_stream_state_t pa_stream_get_state(const pa_stream*);
std::size_t pa_stream_writable_size(const pa_stream*);
int pa_stream_write(pa_stream*,const void*,std::size_t,void(*)(void*),std::int64_t,pa_seek_mode_t);
void pa_stream_set_underflow_callback(pa_stream*,void(*)(pa_stream*,void*),void*);
int pa_stream_disconnect(pa_stream*);
void pa_stream_unref(pa_stream*);
}
#endif

namespace qw {
namespace {
class PulseSink final:public AfSink {
    QLibrary lib_{QStringLiteral("pulse"),0};
#define API(name) decltype(&pa_##name) name##_{};
    API(mainloop_new) API(mainloop_free) API(mainloop_get_api) API(mainloop_iterate)
    API(context_new) API(context_connect) API(context_get_state) API(context_errno)
    API(context_disconnect) API(context_unref) API(strerror) API(parse_sample_format)
    API(stream_new) API(stream_connect_playback) API(stream_get_state) API(stream_writable_size)
    API(stream_write) API(stream_set_underflow_callback) API(stream_disconnect) API(stream_unref)
#undef API
    pa_mainloop* loop_{};
    pa_context* context_{};
    pa_stream* stream_{};
    std::uint64_t underruns_=0;
    [[noreturn]] void fail(const char* operation) const {
        throw std::runtime_error(std::string(operation)+(context_?": "+std::string(strerror_(context_errno_(context_))):""));
    }
    void iterate() {
        if(mainloop_iterate_(loop_,0,nullptr)<0) fail("PulseAudio mainloop failed");
    }
    template<typename Predicate> void waitReady(Predicate predicate,const std::function<bool()>& canceled) {
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        while(!predicate()) {
            if(canceled()) throw std::runtime_error("Audio connection canceled");
            if(std::chrono::steady_clock::now()>=deadline) throw std::runtime_error("Audio connection timed out");
            iterate(); std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
public:
    ~PulseSink() override {
        if(stream_) { stream_disconnect_(stream_); stream_unref_(stream_); }
        if(context_) { context_disconnect_(context_); context_unref_(context_); }
        if(loop_) mainloop_free_(loop_);
    }
    void open(const std::string& sink,unsigned channels,const std::function<bool()>& canceled) override {
        if(!lib_.load()) throw std::runtime_error("libpulse.so.0 is unavailable");
#define LOAD(name) name##_=reinterpret_cast<decltype(name##_)>(lib_.resolve("pa_" #name)); if(!name##_) throw std::runtime_error("libpulse symbol unavailable: pa_" #name);
        LOAD(mainloop_new) LOAD(mainloop_free) LOAD(mainloop_get_api) LOAD(mainloop_iterate)
        LOAD(context_new) LOAD(context_connect) LOAD(context_get_state) LOAD(context_errno)
        LOAD(context_disconnect) LOAD(context_unref) LOAD(strerror) LOAD(parse_sample_format)
        LOAD(stream_new) LOAD(stream_connect_playback) LOAD(stream_get_state) LOAD(stream_writable_size)
        LOAD(stream_write) LOAD(stream_set_underflow_callback) LOAD(stream_disconnect) LOAD(stream_unref)
#undef LOAD
        loop_=mainloop_new_(); if(!loop_) fail("Cannot allocate PulseAudio mainloop");
        context_=context_new_(mainloop_get_api_(loop_),"Quadrawave");
        if(!context_) fail("Cannot allocate PulseAudio context");
        if(context_connect_(context_,nullptr,PA_CONTEXT_NOFLAGS,nullptr)<0) fail("Cannot connect to audio server");
        waitReady([&] {
            const auto state=context_get_state_(context_);
            if(state==PA_CONTEXT_FAILED||state==PA_CONTEXT_TERMINATED) fail("Audio server connection failed");
            return state==PA_CONTEXT_READY;
        },canceled);
        const pa_sample_spec spec{parse_sample_format_("float32le"),afRate,static_cast<std::uint8_t>(channels)};
        if(spec.format==PA_SAMPLE_INVALID) fail("Float32 audio unavailable");
        stream_=stream_new_(context_,"Quadrawave RX",&spec,nullptr);
        if(!stream_) fail("Cannot create audio stream");
        stream_set_underflow_callback_(stream_,[](pa_stream*,void* ptr) {
            ++static_cast<PulseSink*>(ptr)->underruns_;
        },this);
        const auto bytesPerSecond=static_cast<std::uint32_t>(afRate*channels*4);
        constexpr auto automatic=std::numeric_limits<std::uint32_t>::max();
        const pa_buffer_attr attr{automatic,bytesPerSecond*80/1000,automatic,bytesPerSecond*10/1000,automatic};
        const auto name=sink.starts_with("pulse:")?sink.substr(6):sink;
        if(stream_connect_playback_(stream_,sink=="default"?nullptr:name.c_str(),&attr,PA_STREAM_NOFLAGS,nullptr,nullptr)<0)
            fail("Cannot connect audio output");
        waitReady([&] {
            const auto state=stream_get_state_(stream_);
            if(state==PA_STREAM_FAILED||state==PA_STREAM_TERMINATED||
                context_get_state_(context_)!=PA_CONTEXT_READY) fail("Audio stream connection failed");
            return state==PA_STREAM_READY;
        },canceled);
    }
    void poll() override {
        iterate();
        if(context_get_state_(context_)!=PA_CONTEXT_READY || stream_get_state_(stream_)!=PA_STREAM_READY)
            fail("Audio stream disconnected");
    }
    std::size_t writableBytes() override {
        const auto bytes=stream_writable_size_(stream_);
        if(bytes==std::numeric_limits<std::size_t>::max()) fail("Cannot query audio writable size");
        return bytes;
    }
    void write(std::span<const char> bytes) override {
        if(stream_write_(stream_,bytes.data(),bytes.size(),nullptr,0,PA_SEEK_RELATIVE)<0) fail("Cannot write audio stream");
    }
    std::uint64_t underruns() const noexcept override {return underruns_;}
};
}
bool platformAfAvailable() noexcept { return true; }
std::vector<AfDevice> enumerateAfDevices() {
    std::vector<AfDevice> devices;
    QProcess pactl;
    pactl.start(QStringLiteral("pactl"),{QStringLiteral("list"),QStringLiteral("short"),QStringLiteral("sinks")});
    if(pactl.waitForStarted(500) && pactl.waitForFinished(1000) && pactl.exitCode()==0) {
        for(const auto& line:QString::fromUtf8(pactl.readAllStandardOutput()).split('\n')) {
            const auto fields=line.split('\t');
            if(fields.size()>1 && !fields[1].isEmpty()) {
                const auto name=fields[1].toStdString();
                devices.push_back({"pulse:"+name,name});
            }
        }
    } else if(pactl.state()!=QProcess::NotRunning) { pactl.kill(); pactl.waitForFinished(500); }
    return devices;
}
std::unique_ptr<AfSink> makePlatformAfSink() { return std::make_unique<PulseSink>(); }
}
