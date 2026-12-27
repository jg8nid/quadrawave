// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "soapy_stream_setup.hpp"
#include "stream_buffer_policy.hpp"
#include <SoapySDR/Constants.h>
#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Logger.hpp>
#include <exception>
#include <vector>

namespace qw {
SoapySDR::Stream* setupRxStream(SoapySDR::Device& device,std::size_t channel) {
    SoapySDR::Kwargs args;
    try {
        std::vector<StreamBufferArgument> metadata;
        for(const auto& info:device.getStreamArgsInfo(SOAPY_SDR_RX,channel))
            metadata.push_back({info.key,info.units,info.description,info.value,info.type==SoapySDR::ArgInfo::INT,info.range.minimum(),info.range.maximum(),info.range.step(),info.options});
        if(!metadata.empty()) {
            double scale=0;const auto native=device.getNativeStreamFormat(SOAPY_SDR_RX,channel,scale);
            const auto bytes=SoapySDR::formatToSize(native);
            if(const auto selected=chooseStreamBuffer(metadata,device.getSampleRate(SOAPY_SDR_RX,channel),bytes)) {
                args[selected->key]=std::to_string(selected->value);
                SoapySDR::logf(SOAPY_SDR_INFO,"RX stream buffer: %s=%lld %s (native %s)",selected->key.c_str(),selected->value,selected->units.c_str(),native.c_str());
            }
        }
    } catch(const std::exception& e) {SoapySDR::logf(SOAPY_SDR_WARNING,"RX stream metadata unavailable; using driver defaults: %s",e.what());}
    catch(...) {SoapySDR::log(SOAPY_SDR_WARNING,"RX stream metadata unavailable; using driver defaults");}
    if(args.empty())return device.setupStream(SOAPY_SDR_RX,SOAPY_SDR_CF32,{channel});
    try {
        if(auto* stream=device.setupStream(SOAPY_SDR_RX,SOAPY_SDR_CF32,{channel},args))return stream;
        SoapySDR::log(SOAPY_SDR_WARNING,"Adaptive RX buffer returned no stream; retrying with driver defaults");
    }
    catch(const std::exception& e) {
        SoapySDR::logf(SOAPY_SDR_WARNING,"Adaptive RX buffer rejected; retrying with driver defaults: %s",e.what());
    }
    return device.setupStream(SOAPY_SDR_RX,SOAPY_SDR_CF32,{channel});
}
}
