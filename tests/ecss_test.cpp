#include "ecss_demod.hpp"
#include "test_support.hpp"
int main() {
    for(auto side:{qw::EcssSideband::Both,qw::EcssSideband::Upper,qw::EcssSideband::Lower}) {
        qw::EcssDemod demod(side);demod.configure(192000,0,6000);demod.setEcssSideband(side);
        rejects([&]{demod.setBandwidth(100);},"Invalid ECSS bandwidth accepted");
        std::vector<qw::IqSample> silence(8192);check(checkOutput(demod,silence)>0,"No ECSS output");
        check(!demod.carrierLocked(),"ECSS locked without a carrier");
    }
}
