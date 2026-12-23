#include "spectrum_analyzer.hpp"
#include "test_support.hpp"
#include <algorithm>
int main() {
    rejects([]{qw::SpectrumAnalyzer invalid({1234,qw::SpectrumWindow::Hann});},"Invalid FFT size accepted");
    qw::SpectrumAnalyzer analyzer({4096,qw::SpectrumWindow::Rectangular});qw::IqBlock block;block.count=4096;block.sampleRateHz=4096000;block.centerHz=100000000;
    const auto iq=tone(block.count,100000,block.sampleRateHz,1);std::copy(iq.begin(),iq.end(),block.samples.begin());
    const auto frame=analyzer.push(block,qw::SpectrumAnalyzer::Clock::now());check(frame&&frame->dbfs.size()==4096,"FFT frame missing");
    const auto peak=std::max_element(frame->dbfs.begin(),frame->dbfs.end())-frame->dbfs.begin();check(peak==2148,"FFT peak frequency incorrect");check(frame->dbfs[static_cast<std::size_t>(peak)]>-0.1f,"FFT peak level incorrect");
}
