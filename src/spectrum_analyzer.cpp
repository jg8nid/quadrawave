// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "spectrum_analyzer.hpp"
#include <pocketfft_hdronly.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace qw {
SpectrumAnalyzer::SpectrumAnalyzer(SpectrumConfig config) { configure(config); }
void SpectrumAnalyzer::configure(SpectrumConfig config) {
    if(!validSpectrumConfig(config)) throw std::invalid_argument("Invalid FFT configuration");
    if(config==config_ && !bins_.empty()) return;
    // Allocate before replacing the previous working configuration.
    std::vector<IqSample> ring(config.size),bins(config.size);
    std::vector<float> window(config.size),average(config.size);
    double windowSum=0;
    constexpr double turn=2*std::numbers::pi;
    for(std::size_t i=0;i<config.size;++i) {
        const double x=turn*static_cast<double>(i)/static_cast<double>(config.size);
        double w=1;
        switch(config.window) {
        case SpectrumWindow::Rectangular: break;
        case SpectrumWindow::Hann: w=0.5-0.5*std::cos(x); break;
        case SpectrumWindow::Hamming: w=0.54-0.46*std::cos(x); break;
        case SpectrumWindow::Blackman: w=0.42-0.5*std::cos(x)+0.08*std::cos(2*x); break;
        case SpectrumWindow::BlackmanHarris:
            w=0.35875-0.48829*std::cos(x)+0.14128*std::cos(2*x)-0.01168*std::cos(3*x); break;
        case SpectrumWindow::FlatTop:
            w=0.21557895-0.41663158*std::cos(x)+0.277263158*std::cos(2*x)
                -0.083578947*std::cos(3*x)+0.006947368*std::cos(4*x); break;
        }
        window[i]=static_cast<float>(w);
        windowSum+=static_cast<double>(window[i]);
    }
    ring_=std::move(ring); bins_=std::move(bins); window_=std::move(window); average_=std::move(average);
    config_=config; windowSum_=windowSum;
    filled_=0; write_=0; averaged_=false; next_={}; previousFrame_={};
}
std::shared_ptr<const SpectrumFrame> SpectrumAnalyzer::push(const IqBlock& block,Clock::time_point now) {
    if(!std::isfinite(block.centerHz)||!std::isfinite(block.sampleRateHz)||block.sampleRateHz<=0) return {};
    if(block.discontinuity||block.firstSample!=expected_||center_!=block.centerHz||rate_!=block.sampleRateHz) {
        center_=block.centerHz; rate_=block.sampleRateHz; filled_=0; write_=0; averaged_=false;
    }
    expected_=block.firstSample+block.count;
    const auto size=config_.size;
    const auto available=std::min(block.count,block.samples.size());
    if(!available) return {};
    const auto count=std::min(available,size);
    const auto* samples=block.samples.data()+available-count;
    const auto first=std::min(count,size-write_);
    // Always retain the newest contiguous IQ samples, even between FFTs.
    std::copy_n(samples,first,ring_.data()+write_);
    std::copy_n(samples+first,count-first,ring_.data());
    write_=(write_+count)%size;
    filled_=std::min(size,filled_+count);
    if(filled_!=size || now<next_) return {};
    const auto started=Clock::now();
    // DC removal affects only this FFT snapshot, never the source stream.
    IqSample mean{};
    if(config_.removeDc) {
        for(const auto sample:ring_) mean+=sample;
        mean/=static_cast<float>(size);
    }
    const auto tail=size-write_;
    for(std::size_t i=0;i<tail;++i) bins_[i]=(ring_[write_+i]-mean)*window_[i];
    for(std::size_t i=tail;i<size;++i) bins_[i]=(ring_[i-tail]-mean)*window_[i];
    // Unnormalised, in-place complex forward FFT (one FFT thread).
    const pocketfft::shape_t shape{size},axes{0};
    static const pocketfft::stride_t stride{sizeof(IqSample)};
    pocketfft::c2c(shape,stride,stride,axes,pocketfft::FORWARD,bins_.data(),bins_.data(),1.f,1);
    auto frame=std::make_shared<SpectrumFrame>();
    frame->centerHz=center_; frame->sampleRateHz=rate_; frame->config=config_;
    frame->dbfs.resize(size);
    const auto scale=static_cast<float>(1/(windowSum_*windowSum_));
    // Preserve the old 0.65 retention at 67 ms, independent of frame cadence.
    const auto dt=std::chrono::duration<double>(now-previousFrame_).count();
    const auto alpha=averaged_?static_cast<float>(-std::expm1(std::log(0.65)*std::max(0.,dt)/0.067)):1.f;
    for(std::size_t i=0;i<size;++i) {
        const auto p=std::norm(bins_[(i+size/2)%size])*scale;
        const auto power=std::isfinite(p)?p:0.f;
        average_[i]=config_.average && averaged_?(1.f-alpha)*average_[i]+alpha*power:power;
        frame->dbfs[i]=10.f*std::log10(std::max(1e-15f,average_[i]));
    }
    averaged_=true; previousFrame_=now;
    // Cap publication at 30 FPS and allow costly FFTs additional recovery time.
    const auto elapsed=Clock::now()-started;
    const auto interval=std::chrono::ceil<Clock::duration>(std::chrono::duration<double>(1./30.));
    next_=now+std::max(interval,elapsed*3);
    return frame;
}

SpectrumWorker::SpectrumWorker(std::atomic<std::shared_ptr<const SpectrumConfig>>& config,
                               std::atomic<std::shared_ptr<const SpectrumFrame>>& latest)
    : thread_([this,&config,&latest] {
        std::unique_ptr<SpectrumAnalyzer> analyzer;
        std::shared_ptr<const SpectrumConfig> current;
        while(const auto* block=queue_.waitRead()) {
            if(stopping_.load(std::memory_order_relaxed)) { queue_.releaseRead(); break; }
            try {
                const auto requested=config.load();
                if(!analyzer || current!=requested) {
                    latest.store({});
                    if(!analyzer) analyzer=std::make_unique<SpectrumAnalyzer>(*requested);
                    else analyzer->configure(*requested);
                    current=requested;
                }
                if(auto frame=analyzer->push(*block,SpectrumAnalyzer::Clock::now()); frame && current==config.load())
                    latest.store(std::move(frame));
            } catch(const std::exception&) {
                // A display allocation/FFT failure must not stop reception.
                analyzer.reset(); current.reset(); latest.store({});
            }
            queue_.releaseRead();
        }
    }) {}
SpectrumWorker::~SpectrumWorker() { finish(); }
void SpectrumWorker::submit(const IqBlock& block) noexcept {
    if(auto* slot=queue_.tryWrite()) {
        *slot=block;
        queue_.publish();
    }
}
void SpectrumWorker::finish() {
    if(thread_.joinable()) {
        stopping_.store(true,std::memory_order_relaxed);
        queue_.finish();
        thread_.join();
    }
}
}
