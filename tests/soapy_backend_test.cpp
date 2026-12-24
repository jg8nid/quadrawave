#include "device_backend.hpp"
#include <QCoreApplication>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Version.hpp>
#include <algorithm>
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
}
int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    try { cases(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
    return 0;
}
