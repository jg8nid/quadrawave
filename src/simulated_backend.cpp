#include "device_backend.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace qw {
namespace {
class SimulatedBackend final : public Backend {
    bool opened_ = false;
    std::size_t channel_ = 0;
    double centerHz_ = 100e6;
    bool fixed_ = false;
    std::vector<Setting> settings_;
public:
    std::vector<DeviceInfo> scan() override { return {{"Simulated tunable receiver (not hardware)"}, {"Simulated fixed-band receiver (not hardware)"}}; }
    void open(std::size_t index) override {
        if (index > 1) throw std::out_of_range("Invalid simulated device");
        opened_ = true; channel_ = 0; fixed_ = index == 1; centerHz_ = fixed_ ? 10e6 : 100e6;
        settings_ = {
            {"rate", "Sample rate", "Example discrete options", "S/s", "1000000", SettingType::Choice, {{"1000000", "1000000"}, {"2000000", "2000000"}}, {}, "Receiver", Presentation::SampleRate},
            {"wideRate", "Variable sample rate", "Example presets and custom values", "S/s", "1250000", SettingType::Real, {{"1000000", "1000000"}, {"2000000", "2000000"}}, {{1000000, 3000000, 0}}, "Receiver", Presentation::SampleRate},
            {"gain", "Overall gain", "Example specified step", "dB", "5", SettingType::Real, {}, {{-2, 20, 0.5}}, "Gain", Presentation::Gain},
            {"gain:tuner", "Tuner gain", "Example unreported step", "dB", "0", SettingType::Real, {}, {{0, 49.6, 0}}, "Gain", Presentation::Gain},
            {"device:example", "Example switch", "Simulated setting only", "", "false", SettingType::Boolean, {}, {}, "Device-specific settings"},
            {"device:label", "Example text", "Simulated setting only", "", "Demo", SettingType::String, {}, {}, "Device-specific settings"}
        };
    }
    void close() override { opened_ = false; }
    void selectChannel(std::size_t channel) override { if (channel >= 2) throw std::out_of_range("Invalid channel"); channel_ = channel; }
    Snapshot snapshot() override {
        if (!opened_) throw std::logic_error("No open simulated device");
        Snapshot out{fixed_ ? "Simulated fixed-band receiver (not hardware)" : "Simulated tunable receiver (not hardware)", 2, channel_, settings_, {}, {}};
        out.tuning.centerHz = centerHz_;
        out.tuning.sampleRateHz = std::stod(settings_.front().value);
        out.tuning.centerRanges = fixed_ ? std::vector<Range>{{10e6, 10e6, 0}} : std::vector<Range>{{100000, 200000000, 1}};
        return out;
    }
    void setCenterFrequency(double hz) override {
        if (fixed_) throw std::logic_error("Fixed-band device cannot be retuned");
        if (hz < 100000 || hz > 200000000) throw std::out_of_range("Outside simulated tuning range");
        centerHz_ = hz;
    }
    void write(const std::string& id, const std::string& value) override {
        const auto found = std::find_if(settings_.begin(), settings_.end(), [&id](const Setting& s) { return s.id == id; });
        if (found == settings_.end()) throw std::invalid_argument("Unknown simulated setting");
        if (found->type == SettingType::Choice && std::none_of(found->choices.begin(), found->choices.end(), [&value](const Choice& choice) { return choice.value == value; })) throw std::invalid_argument("Invalid option");
        if (found->type == SettingType::Real) {
            std::size_t consumed = 0;
            const double n = std::stod(value, &consumed);
            if (consumed != value.size() || !std::isfinite(n) || (!found->ranges.empty() && std::none_of(found->ranges.begin(), found->ranges.end(), [n](const Range& r) { return n >= r.minimum && n <= r.maximum; }))) throw std::invalid_argument("Invalid numeric setting");
        }
        found->value = value;
    }
};
}
std::unique_ptr<Backend> makeBackend() { return std::make_unique<SimulatedBackend>(); }
}
