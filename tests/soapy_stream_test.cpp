// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "soapy_stream_setup.hpp"
#include <SoapySDR/Constants.h>
#include <SoapySDR/Formats.h>
#include <stdexcept>
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
class FakeDevice : public SoapySDR::Device {
public:
    bool supports=true,reject=false,metadataError=false;double rate=250000;int calls=0;std::vector<SoapySDR::Kwargs> attempts;
    SoapySDR::ArgInfoList getStreamArgsInfo(int,std::size_t) const override {
        if(metadataError)throw std::runtime_error("unavailable");if(!supports)return {};
        SoapySDR::ArgInfo info;info.key="vendor_buffer";info.units="bytes";info.description="Number of bytes per buffer, multiples of 512 only.";info.value="262144";info.type=SoapySDR::ArgInfo::INT;return {info};
    }
    std::string getNativeStreamFormat(int,std::size_t,double& scale) const override {scale=128;return SOAPY_SDR_CS8;}
    double getSampleRate(int,std::size_t) const override {return rate;}
    SoapySDR::Stream* setupStream(int direction,const std::string& format,const std::vector<std::size_t>& channels,const SoapySDR::Kwargs& args) override {
        check(direction==SOAPY_SDR_RX&&format==SOAPY_SDR_CF32&&channels==std::vector<std::size_t>{0},"wrong stream request");
        ++calls;attempts.push_back(args);if(reject&&!args.empty())throw std::runtime_error("buffer rejected");return reinterpret_cast<SoapySDR::Stream*>(this);
    }
};
int main() {
    FakeDevice device;check(qw::setupRxStream(device,0)!=nullptr,"adaptive setup failed");
    check(device.calls==1&&device.attempts[0].at("vendor_buffer")=="32768","driver metadata not used");
    FakeDevice unsupported;unsupported.supports=false;check(qw::setupRxStream(unsupported,0)!=nullptr&&unsupported.attempts[0].empty(),"unsupported metadata should preserve defaults");
    FakeDevice invalid;invalid.rate=0;check(qw::setupRxStream(invalid,0)!=nullptr&&invalid.attempts[0].empty(),"invalid sample rate should preserve defaults");
    FakeDevice failing;failing.metadataError=true;check(qw::setupRxStream(failing,0)!=nullptr&&failing.attempts[0].empty(),"metadata failure should preserve defaults");
    FakeDevice rejected;rejected.reject=true;check(qw::setupRxStream(rejected,0)!=nullptr,"recovery after rejected argument failed");
    check(rejected.calls==2&&!rejected.attempts[0].empty()&&rejected.attempts[1].empty(),"retry did not use driver defaults");
}
