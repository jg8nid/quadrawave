// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "spectrum_analyzer.hpp"
#include "test_support.hpp"
#include <algorithm>
int main() {
    rejects([]{qw::SpectrumAnalyzer invalid({1234,qw::SpectrumWindow::Hann});},"Invalid FFT size accepted");
    qw::SpectrumAnalyzer analyzer({4096,qw::SpectrumWindow::Rectangular});qw::IqBlock block;block.count=4096;block.sampleRateHz=4096000;block.centerHz=100000000;
    const auto iq=tone(block.count,100000,block.sampleRateHz,1);std::copy(iq.begin(),iq.end(),block.samples.begin());
    const auto frame=analyzer.push(block,qw::SpectrumAnalyzer::Clock::now());check(frame&&frame->dbfs.size()==4096,"FFT frame missing");
    const auto peak=std::max_element(frame->dbfs.begin(),frame->dbfs.end())-frame->dbfs.begin();check(peak==2148,"FFT peak frequency incorrect");check(frame->dbfs[static_cast<std::size_t>(peak)]>-0.1f,"FFT peak level incorrect");
    qw::IqBlock real;real.count=4096;real.sampleRateHz=409600;real.centerHz=1;
    for(std::size_t i=0;i<real.count;++i)real.samples[i]={1.f+0.5f*std::cos(static_cast<float>(2*std::numbers::pi*100*static_cast<double>(i)/4096)),0};
    qw::SpectrumAnalyzer original({4096,qw::SpectrumWindow::Rectangular,false}),removed({4096,qw::SpectrumWindow::Rectangular,true});
    const auto rawFrame=original.push(real,qw::SpectrumAnalyzer::Clock::now());const auto cleanFrame=removed.push(real,qw::SpectrumAnalyzer::Clock::now());
    check(rawFrame && cleanFrame,"Demod FFT frame missing");
    check(rawFrame->dbfs[2048]>-0.1f && cleanFrame->dbfs[2048]<-100.f,"FFT DC removal failed");
    check(std::abs(rawFrame->dbfs[2148]-cleanFrame->dbfs[2148])<0.01f,"DC removal changed tone");
    check(real.samples[0].real()==1.5f,"DC removal changed source samples");
}
