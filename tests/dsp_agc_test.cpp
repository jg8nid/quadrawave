#include "dsp_agc.hpp"
#include "test_support.hpp"
#include <vector>
int main() {
    qw::DspAgc agc;std::vector<float> in(96000,0.05f);
    auto off=agc.process(in,1,qw::DspAgcMode::Off);check(off.size()==in.size()&&off[0]==in[0],"AGC off is not transparent");
    auto out=agc.process(in,1,qw::DspAgcMode::Fast);check(out.size()==in.size()&&std::abs(out.back())>0.05f,"AGC did not raise a weak signal");
    rejects([&]{(void)agc.process(in,3,qw::DspAgcMode::Fast);},"Invalid channel count accepted");
    agc.reset();check(std::abs(agc.gainDb())<1e-6,"AGC reset failed");
}
