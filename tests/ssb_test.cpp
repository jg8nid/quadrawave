#include "ssb_demod.hpp"
#include "test_support.hpp"
int main() {
    for(bool upper:{false,true}) {
        qw::SsbDemod demod(upper);demod.configureWithSsbLowCut(192000,0,2700,100);
        demod.setSsbPassband(2500,50);rejects([&]{demod.setSsbPassband(2500,10);},"Invalid SSB low cut accepted");
        const auto iq=tone(8192,upper?1000:-1000,192000);check(checkOutput(demod,iq)>0,"No SSB audio");
        check(demod.signalPowerDbfs().has_value(),"SSB power not reported");
    }
}
