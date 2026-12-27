// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stream_buffer_policy.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <limits>
#include <numeric>
#include <regex>
#include <string_view>

namespace qw {
namespace {
constexpr long long maxBufferBytes=16LL*1024*1024;
std::optional<long long> integer(std::string_view text) {
    long long n=0;const auto r=std::from_chars(text.data(),text.data()+text.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=text.data()+text.size()||n<=0)return {};
    return n;
}
std::string lower(std::string value) {
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});return value;
}
}
std::optional<StreamBufferChoice> chooseStreamBuffer(const std::vector<StreamBufferArgument>& arguments,double sampleRate,std::size_t nativeBytesPerSample) {
    if(!std::isfinite(sampleRate)||sampleRate<=0||sampleRate>1e9||nativeBytesPerSample==0||nativeBytesPerSample>64)return {};
    const StreamBufferArgument* selected=nullptr;
    for(const auto& arg:arguments) {
        // The API does not standardize buffer argument keys or semantics.
        // Accept only a driver explicitly advertising the units per buffer and a
        // numeric alignment; never guess from a key such as "buffers" alone.
        const auto units=lower(arg.units),description=lower(arg.description);
        const bool byteCount=units=="bytes"&&description.find("bytes per buffer")!=std::string::npos;
        const bool sampleCount=units=="samples"&&description.find("samples per buffer")!=std::string::npos;
        const bool elementCount=units=="elements"&&description.find("elements per buffer")!=std::string::npos;
        if(!arg.integer||arg.key.empty()||(!byteCount&&!sampleCount&&!elementCount))continue;
        if(selected)return {}; // Multiple plausible arguments are ambiguous.
        selected=&arg;
    }
    if(!selected)return {};
    const auto& arg=*selected;const auto desc=lower(arg.description),units=lower(arg.units);
    const bool byteCount=units=="bytes";
    const auto maxUnits=byteCount?maxBufferBytes:maxBufferBytes/static_cast<long long>(nativeBytesPerSample);
    std::smatch match;static const std::regex multiples(R"(multiples?\s+of\s+([0-9]+))");
    if(!std::regex_search(desc,match,multiples))return {};
    const auto alignmentValue=integer(match[1].str());if(!alignmentValue || *alignmentValue>maxUnits)return {};
    const auto defaultValue=integer(arg.defaultValue);
    const bool bounded=std::isfinite(arg.minimum)&&std::isfinite(arg.maximum)&&arg.maximum>0&&arg.minimum>=0&&arg.minimum<=arg.maximum;
    if((arg.minimum!=0||arg.maximum!=0)&&!bounded)return {};
    if(bounded && arg.minimum>static_cast<double>(maxUnits))return {};
    // An unknown maximum is bounded by the driver's advertised default: never
    // silently increase buffers beyond what that driver already requested.
    if(!bounded&&!defaultValue)return {};
    const long long maxValue=std::min<long long>(maxUnits,bounded?static_cast<long long>(std::min(arg.maximum,static_cast<double>(maxUnits))):*defaultValue);
    const long long minValue=bounded?static_cast<long long>(std::ceil(arg.minimum)):1;
    long long step=0;if(arg.step!=0) {
        if(!std::isfinite(arg.step)||arg.step<1||std::floor(arg.step)!=arg.step||arg.step>static_cast<double>(maxUnits)||!bounded||std::floor(arg.minimum)!=arg.minimum)return {};
        step=static_cast<long long>(arg.step);
    }
    const auto valid=[&](long long n){return n>=minValue && n<=maxValue && n%*alignmentValue==0 && (!step || (n-static_cast<long long>(arg.minimum))%step==0);};
    const double target=sampleRate*(byteCount?static_cast<double>(nativeBytesPerSample):1.0)*.050;
    long long best=0;double distance=std::numeric_limits<double>::infinity();
    const auto consider=[&](long long value){if(!valid(value))return;const double d=std::abs(static_cast<double>(value)-target);if(d<distance){distance=d;best=value;}};
    if(!arg.options.empty()) {for(const auto& option:arg.options)if(const auto n=integer(option))consider(*n);}
    else {
        // Prefer 16 KiB transport chunks while honoring a driver's constraints.
        const auto preferred=byteCount?16384LL:16384LL/std::gcd(16384LL,static_cast<long long>(nativeBytesPerSample));
        const auto aligned=std::lcm(*alignmentValue,preferred);
        if(aligned<=maxValue)for(long long value=aligned;value<=maxValue;value+=aligned)consider(value);
        if(!best)for(long long value=*alignmentValue;value<=maxValue;value+=*alignmentValue)consider(value);
    }
    if(!best)return {};
    return StreamBufferChoice{arg.key,best,units};
}
}
