// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "demodulator.hpp"
#include <QLibrary>
#include <initializer_list>
#include <cmath>
#include <algorithm>
#include "sro_controller.hpp"
#include <stdexcept>
#include <vector>
// libsamplerate public C ABI, with optional development header.
#if __has_include(<samplerate.h>)
#include <samplerate.h>
#else
struct SRC_STATE_tag;
using SRC_STATE=SRC_STATE_tag;
struct SRC_DATA {
    const float* data_in;
    float* data_out;
    long input_frames, output_frames, input_frames_used, output_frames_gen;
    int end_of_input;
    double src_ratio;
};
constexpr int SRC_SINC_FASTEST=2;
#endif
namespace qw {
class AudioResampler {
    QLibrary lib_;
    void loadLibrary() {
#ifdef Q_OS_WIN
        // DLL names used by different Windows distributions of libsamplerate.
        // All candidates must provide the same C ABI as the headers below.
        for(const auto* name:{"samplerate.dll","libsamplerate-0.dll","libsamplerate.dll","samplerate-0.dll"}) {
            lib_.setFileName(QString::fromLatin1(name));
            if(lib_.load()) return;
        }
        throw std::runtime_error("libsamplerate DLL is unavailable: "+lib_.errorString().toStdString());
#else
        lib_.setFileNameAndVersion(QStringLiteral("samplerate"),0);
        if(!lib_.load()) throw std::runtime_error("libsamplerate shared library is unavailable: "+lib_.errorString().toStdString());
#endif
    }
    using New=SRC_STATE*(*)(int,int,int*);
    using Delete=SRC_STATE*(*)(SRC_STATE*);
    using Process=int(*)(SRC_STATE*,SRC_DATA*);
    using Error=const char*(*)(int);
    New create_{}; Delete destroy_{}; Process convert_{}; Error error_{};
    SRC_STATE* src_{};
    unsigned channels_=1;
    double ratio_=0, correctionPpm_=0;
    std::vector<float> output_;
    template<typename T> T resolve(const char* name) {
        const auto f=lib_.resolve(name);
        if(!f) throw std::runtime_error(std::string("libsamplerate symbol unavailable: ")+name);
        return reinterpret_cast<T>(f);
    }
public:
    AudioResampler() {
        loadLibrary();
        create_=resolve<New>("src_new"); destroy_=resolve<Delete>("src_delete");
        convert_=resolve<Process>("src_process"); error_=resolve<Error>("src_strerror");
    }
    ~AudioResampler() { if(src_) destroy_(src_); }
    AudioResampler(const AudioResampler&)=delete;
    AudioResampler& operator=(const AudioResampler&)=delete;
    bool configured() const noexcept { return src_!=nullptr; }
    void configure(double rate,unsigned channels) {
        if(src_) { destroy_(src_); src_=nullptr; }
        channels_=channels; ratio_=afRate/rate; correctionPpm_=0;
        int err=0;
        src_=create_(SRC_SINC_FASTEST,static_cast<int>(channels_),&err);
        if(!src_) throw std::runtime_error(error_(err));
    }
    void setCorrectionPpm(double ppm) noexcept {
        correctionPpm_=std::isfinite(ppm)?std::clamp(ppm,-SroController::maxPpm,SroController::maxPpm):0;
    }
    std::span<const float> process(std::span<const float> input) {
        if(!src_ || input.size()%channels_) throw std::logic_error("Invalid audio resampler input");
        const auto frames=input.size()/channels_;
        if(!frames) { output_.clear(); return output_; }
        const auto capacity=static_cast<std::size_t>(std::ceil(static_cast<double>(frames)*ratio_*(1+SroController::maxPpm*1e-6)))+256;
        output_.resize(capacity*channels_);
        SRC_DATA data{};
        data.data_in=input.data(); data.data_out=output_.data();
        data.input_frames=static_cast<long>(frames); data.output_frames=static_cast<long>(capacity);
        data.src_ratio=ratio_*(1+correctionPpm_*1e-6);
        const int err=convert_(src_,&data);
        if(err) throw std::runtime_error(error_(err));
        if(data.input_frames_used!=data.input_frames) throw std::runtime_error("Audio resampler output buffer exhausted");
        output_.resize(static_cast<std::size_t>(data.output_frames_gen)*channels_);
        return output_;
    }
};
}
