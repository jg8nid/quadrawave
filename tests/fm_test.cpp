#include "fm_demod.hpp"
#include "test_support.hpp"
int main() {
    for(bool stereo:{false,true}) {
        qw::FmDemod demod(stereo);check(demod.channels()==(stereo?2u:1u),"FM channel count");
        rejects([&]{demod.configure(96000,0,200000);},"Invalid FM sample rate accepted");
        demod.configure(480000,0,200000);demod.setFmDeemphasis(75);demod.setBandwidth(180000);
        rejects([&]{demod.setFmDeemphasis(42);},"Invalid de-emphasis accepted");
        const auto iq=tone(8192,10000,480000);check(checkOutput(demod,iq)>0,"No FM audio");
    }
}
