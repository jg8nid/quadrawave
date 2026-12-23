#include "dsp_agc.hpp"
#include "test_support.hpp"
#include <vector>
int main() {
    static_assert(static_cast<int>(qw::DspAgcMode::Off)==0 && static_cast<int>(qw::DspAgcMode::Fast)==1 &&
                  static_cast<int>(qw::DspAgcMode::Middle)==2 && static_cast<int>(qw::DspAgcMode::Slow)==3);
    qw::DspAgc agc;std::vector<float> in(96000,0.05f);
    auto off=agc.process(in,1,qw::DspAgcMode::Off);check(off.size()==in.size()&&off[0]==in[0],"AGC off is not transparent");
    auto out=agc.process(in,1,qw::DspAgcMode::Fast);check(out.size()==in.size()&&std::abs(out.back())>0.05f,"AGC did not raise a weak signal");
    rejects([&]{(void)agc.process(in,3,qw::DspAgcMode::Fast);},"Invalid channel count accepted");
    agc.reset();check(std::abs(agc.gainDb())<1e-6,"AGC reset failed");
    qw::DspAgc fast,middle,slow;
    std::vector<float> weak(9600,0.05f);
    fast.process(weak,1,qw::DspAgcMode::Fast);middle.process(weak,1,qw::DspAgcMode::Middle);slow.process(weak,1,qw::DspAgcMode::Slow);
    check(fast.gainDb()>middle.gainDb() && middle.gainDb()>slow.gainDb(),"Middle gain recovery must be between Fast and Slow");
    fast.reset();middle.reset();slow.reset();
    std::vector<float> settle(480000,0.05f);
    fast.process(settle,1,qw::DspAgcMode::Fast);middle.process(settle,1,qw::DspAgcMode::Middle);slow.process(settle,1,qw::DspAgcMode::Slow);
    std::vector<float> strong(1200,0.8f);
    fast.process(strong,1,qw::DspAgcMode::Fast);middle.process(strong,1,qw::DspAgcMode::Middle);slow.process(strong,1,qw::DspAgcMode::Slow);
    check(fast.gainDb()<middle.gainDb() && middle.gainDb()<slow.gainDb(),"Middle gain reduction must be between Fast and Slow");
}
