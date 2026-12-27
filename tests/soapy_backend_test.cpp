// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_backend.hpp"
#include "device_profile.hpp"
#include "rtl_timestamp_compat.hpp"
#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Version.hpp>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
bool failNextTune=false;
class FakeRtl : public SoapySDR::Device {
    double frequency_ = 100e6;
    std::string direct_="0";
public:
    std::string getDriverKey() const override { return "RTLSDR"; }
    size_t getNumChannels(int direction) const override { return direction == 1 ? 1 : 0; }
    double getFrequency(int, size_t) const override { return frequency_; }
    SoapySDR::RangeList getFrequencyRange(int, size_t) const override { return {{24e6, 1764e6}}; }
    SoapySDR::RangeList getFrequencyRange(int, size_t, const std::string& name) const override {
        return name == "RF" ? SoapySDR::RangeList{{24e6, 1764e6}} : SoapySDR::RangeList{};
    }
    void setFrequency(int, size_t, const std::string& name, double hz, const SoapySDR::Kwargs&) override {
        check(name == "RF", "out-of-range tuning must address RF directly");
        if(failNextTune) {failNextTune=false;throw std::runtime_error("simulated tuner failure");}
        frequency_ = hz;
    }
    void setFrequency(int, size_t, double hz, const SoapySDR::Kwargs&) override {
        if(failNextTune) {failNextTune=false;throw std::runtime_error("simulated tuner failure");}frequency_=hz;
    }
    SoapySDR::ArgInfoList getSettingInfo() const override {
        SoapySDR::ArgInfo arg;arg.key="direct_samp";arg.name="Direct Sampling";
        arg.type=SoapySDR::ArgInfo::STRING;arg.options={"0","1","2"};return {arg};
    }
    std::string readSetting(const std::string& key) const override { return key=="direct_samp"?direct_:std::string{}; }
    void writeSetting(const std::string& key,const std::string& value) override { if(key=="direct_samp")direct_=value; }
};
class FakeOther final : public FakeRtl {
public: std::string getDriverKey() const override { return "OtherSDR"; }
};
class FakeIOnly final : public FakeRtl {
public:
    SoapySDR::ArgInfoList getSettingInfo() const override {
        SoapySDR::ArgInfo arg;arg.key="direct_samp";arg.name="Direct Sampling";
        arg.type=SoapySDR::ArgInfo::STRING;arg.options={"0","1"};return {arg};
    }
};
SoapySDR::KwargsList findFake(const SoapySDR::Kwargs& args) {
    const auto it = args.find("driver");
    if (it != args.end() && it->second != "quadrawave_hf_test") return {};
    return {{{"driver", "quadrawave_hf_test"}, {"serial", "test"}, {"label", "test RTL-SDR"}}};
}
SoapySDR::Device* makeFake(const SoapySDR::Kwargs&) { return new FakeRtl; }
SoapySDR::Registry registry("quadrawave_hf_test", &findFake, &makeFake, SOAPY_SDR_ABI_VERSION);
SoapySDR::KwargsList findOther(const SoapySDR::Kwargs& args) {
    const auto it=args.find("driver");if(it!=args.end() && it->second!="quadrawave_other_test")return {};
    return {{{"driver","quadrawave_other_test"},{"serial","other"},{"label","other device"}}};
}
SoapySDR::Device* makeOther(const SoapySDR::Kwargs&) {return new FakeOther;}
SoapySDR::Registry otherRegistry("quadrawave_other_test",&findOther,&makeOther,SOAPY_SDR_ABI_VERSION);
SoapySDR::KwargsList findIOnly(const SoapySDR::Kwargs& args) {
    const auto it=args.find("driver");if(it!=args.end() && it->second!="quadrawave_i_test")return {};
    return {{{"driver","quadrawave_i_test"},{"serial","ionly"},{"label","I-only RTL-SDR"}}};
}
SoapySDR::Device* makeIOnly(const SoapySDR::Kwargs&) {return new FakeIOnly;}
SoapySDR::Registry iRegistry("quadrawave_i_test",&findIOnly,&makeIOnly,SOAPY_SDR_ABI_VERSION);

void cases() {
    auto backend = qw::makeBackend();
    const auto devices = backend->scan();
    const auto it = std::find_if(devices.begin(), devices.end(), [](const qw::DeviceInfo& d) {
        return d.profileId == "quadrawave_hf_test:test";
    });
    check(it != devices.end(), "fake receiver was not discovered");
    backend->open(static_cast<size_t>(std::distance(devices.begin(), it)));
    auto snapshot = backend->snapshot();
    const auto setting = std::find_if(snapshot.settings.begin(), snapshot.settings.end(), [](const qw::Setting& s) {
        return s.id == "app:allowHfTuning";
    });
    check(setting != snapshot.settings.end(), "RTLSDR driver must expose HF option");
    check(setting->value == "false", "HF option must default to off");
    check(snapshot.tuning.centerRanges.at(0).minimum == 24e6, "default range must remain unchanged");
    backend->write("app:allowHfTuning", "true");
    snapshot = backend->snapshot();
    check(snapshot.tuning.centerRanges.at(0).minimum == 0, "enabled option must extend HF range");
    backend->setCenterFrequency(6.055e6);
    check(backend->snapshot().tuning.centerHz == 6.055e6, "RF request must reach the driver");
    snapshot=backend->snapshot();
    auto find=[&](const char* id)->const qw::Setting& {
        const auto pos=std::find_if(snapshot.settings.begin(),snapshot.settings.end(),[&](const auto& s){return s.id==id;});
        check(pos!=snapshot.settings.end(),"Expected setting is missing");return *pos;
    };
    check(find("app:autoDirectSampling").value=="false","Automatic direct sampling must default off");
    check(std::stod(find("app:directSamplingThreshold").value)==24000000,"Default threshold must be 24 MHz");
    check(find("app:directSamplingInput").value=="2","Default automatic direct sampling input must be Q");
    backend->setReceiveFrequencyHint(6.055e6);
    backend->write("app:autoDirectSampling","true");snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="2" && !find("device:direct_samp").editable,"Auto mode must select Q and disable manual control");
    bool manualRejected=false;
    try {backend->write("device:direct_samp","1");} catch(const std::exception&) {manualRejected=true;}
    check(manualRejected,"Automatic mode must reject conflicting manual writes");
    backend->write("app:directSamplingInput","1");snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="1","Changing automatic input must select I below the threshold");
    backend->write("app:directSamplingInput","2");snapshot=backend->snapshot();
    failNextTune=true;bool tuneRejected=false;
    try {backend->setCenterForReceive(100e6,100e6);} catch(const std::exception&) {tuneRejected=true;}
    snapshot=backend->snapshot();
    check(tuneRejected && find("device:direct_samp").value=="2" && snapshot.tuning.centerHz==6.055e6,
          "Failed mode change must restore the previous direct sampling mode and IQ center");
    check(backend->receiveModeNeedsRetune(24e6),"Boundary crossing must require retuning even within the IQ band");
    backend->setCenterForReceive(24.05e6,24e6);snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="0","Threshold uses receive frequency, not IQ center");
    backend->setCenterForReceive(24.05e6,23.99e6);snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="2","IQ offset must not determine direct sampling mode");
    const auto constrained=backend->tuningCapabilitiesForReceive(snapshot.tuning,24e6);
    check(!constrained.centerRanges.empty() && constrained.centerRanges.front().minimum==24e6,"Normal sampling must respect the hardware tuner range");
    auto caps=constrained;caps.centerHz=23.95e6;caps.sampleRateHz=250000;caps.bandwidthHz=250000;
    qw::TuningController planner;planner.synchronize(caps,true);
    qw::OffsetPolicy offset;offset.mode=qw::OffsetMode::Auto;
    const auto boundaryPlan=planner.plan(24.01e6,true,offset);
    check(boundaryPlan.newCenterHz && *boundaryPlan.newCenterHz>=24e6,"Auto IQ offset must stay in the normal tuner range");
    backend->setReceiveFrequencyHint(23.99e6);
    backend->write("app:directSamplingThreshold","20000000");snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="0","Changing threshold must re-evaluate the receive frequency");
    backend->write("app:directSamplingInput","1");snapshot=backend->snapshot();
    check(qw::saveDeviceProfile(snapshot,"test:auto-direct",23.99e6),"Saving auto sampling profile failed");
    backend->close();backend->open(static_cast<size_t>(std::distance(devices.begin(),it)));
    snapshot=backend->snapshot();qw::restoreDeviceProfile(*backend,snapshot,"test:auto-direct");snapshot=backend->snapshot();
    check(find("app:autoDirectSampling").value=="true" && std::stod(find("app:directSamplingThreshold").value)==20000000 &&
          find("app:directSamplingInput").value=="1","Auto sampling, input and threshold must survive reopening");
    check(find("device:direct_samp").value=="0" && !find("device:direct_samp").editable,"Profile restore must not override automatic mode");
    backend->setCenterForReceive(6.055e6,6.055e6);snapshot=backend->snapshot();
    check(find("device:direct_samp").value=="1","Restored I input must be selected below the threshold");
    backend->write("app:autoDirectSampling","false");snapshot=backend->snapshot();
    check(find("device:direct_samp").editable && !backend->receiveModeNeedsRetune(1e6),"Manual mode must restore manual control");
    backend->close();
    const auto other=std::find_if(devices.begin(),devices.end(),[](const auto& d){return d.profileId=="quadrawave_other_test:other";});
    check(other!=devices.end(),"Other fake receiver was not discovered");
    backend->open(static_cast<size_t>(std::distance(devices.begin(),other)));snapshot=backend->snapshot();
    check(std::none_of(snapshot.settings.begin(),snapshot.settings.end(),[](const auto& s){return s.id=="app:autoDirectSampling" || s.id=="app:directSamplingThreshold" || s.id=="app:directSamplingInput";}),
          "Automatic direct sampling must not be exposed for unrelated drivers");
    backend->close();
    const auto onlyI=std::find_if(devices.begin(),devices.end(),[](const auto& d){return d.profileId=="quadrawave_i_test:ionly";});
    check(onlyI!=devices.end(),"I-only fake receiver was not discovered");
    backend->open(static_cast<size_t>(std::distance(devices.begin(),onlyI)));snapshot=backend->snapshot();
    check(find("app:directSamplingInput").value=="1" && find("app:directSamplingInput").choices.size()==1,
          "A driver offering only I must expose and select only I");
    backend->close();
}
void timestampCases() {
    constexpr double rate=1000000;
    qw::RtlTimestampCompat legacy; legacy.reset(rate,true);
    check(legacy.process(100000,2,true)==100000,"First fragment must be unchanged");
    check(legacy.process(102000,2,true)==102000,"Second fragment must be unchanged");
    check(legacy.process(104000,2,false)==104000,"Last fragment must be unchanged");
    check(legacy.process(112000,2,true)==106000 && legacy.active(),"Legacy boundary must be corrected");
    check(legacy.process(114000,2,true)==108000,"Legacy fragment must remain continuous");
    check(legacy.process(116000,2,false)==110000,"Legacy buffer end must remain continuous");
    check(legacy.process(124000,2,true)==112000,"Next legacy boundary must be corrected");
    check(legacy.process(130000,2,true)==118000,"Unexpected timestamp gaps must remain visible");
    qw::RtlTimestampCompat normal; normal.reset(rate,true);
    normal.process(100000,2,true);normal.process(102000,2,true);normal.process(104000,2,false);
    check(normal.process(106000,2,true)==106000 && !normal.active(),"Correct timestamps must not trigger workaround");
    qw::RtlTimestampCompat unrelated; unrelated.reset(rate,false);
    unrelated.process(100000,6,false);
    check(unrelated.process(112000,2,true)==112000 && !unrelated.active(),"Non-RTL devices must not be changed");
    qw::RtlTimestampCompat unexpected;unexpected.reset(rate,true);
    unexpected.process(100000,6,false);
    check(unexpected.process(109000,2,true)==109000 && !unexpected.active(),"Unmatched gaps must not be corrected");
    qw::RtlTimestampCompat reset;reset.reset(rate,true);
    reset.process(100000,6,false);reset.discontinuity();
    check(reset.process(112000,2,true)==112000 && !reset.active(),"Overflow must invalidate the comparison");
    qw::RtlTimestampCompat observed;observed.reset(1536000,true);
    long long corrected=0;
    for(int i=0;i<9;++i) {
        const long long timestamp=std::llround(static_cast<long double>(i)*8192*1e9L/1536000);
        corrected=*observed.process(timestamp,8192,i!=8);
    }
    const auto boundary=*observed.process(96000000,8192,true);
    check(observed.active() && std::llabs(boundary-corrected-5333333)<=2,"Observed 73728-sample buffer must be corrected");
    observed.discontinuity();
    check(observed.active(),"A reported overflow must not clear the identified driver bug");
}
}
int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QTemporaryDir settingsDir;check(settingsDir.isValid(),"Cannot create temporary settings directory");
    QCoreApplication::setOrganizationName("QuadrawaveAutoSamplingTest");QCoreApplication::setApplicationName("test");
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settingsDir.path());
    try { cases(); timestampCases(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
