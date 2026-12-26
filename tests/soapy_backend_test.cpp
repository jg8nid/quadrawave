#include "device_backend.hpp"
#include "rtl_timestamp_compat.hpp"
#include <QCoreApplication>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Version.hpp>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
class FakeRtl final : public SoapySDR::Device {
    double frequency_ = 100e6;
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
        frequency_ = hz;
    }
};
SoapySDR::KwargsList findFake(const SoapySDR::Kwargs& args) {
    const auto it = args.find("driver");
    if (it != args.end() && it->second != "quadrawave_hf_test") return {};
    return {{{"driver", "quadrawave_hf_test"}, {"serial", "test"}, {"label", "test RTL-SDR"}}};
}
SoapySDR::Device* makeFake(const SoapySDR::Kwargs&) { return new FakeRtl; }
SoapySDR::Registry registry("quadrawave_hf_test", &findFake, &makeFake, SOAPY_SDR_ABI_VERSION);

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
    try { cases(); timestampCases(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
