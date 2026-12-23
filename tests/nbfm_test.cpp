#include "fm_demod.hpp"
#include "test_support.hpp"
int main() {
    qw::NbfmDemod demod;demod.configure(192000,0,12500);
    rejects([&]{demod.setBandwidth(100);},"Invalid NFM bandwidth accepted");
    demod.setSquelch(0);const auto iq=tone(8192,1000,192000);check(checkOutput(demod,iq)>0,"No NFM audio");
    check(demod.signalPowerDbfs().has_value(),"NFM power not reported");
}
