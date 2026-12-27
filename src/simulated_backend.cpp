// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "device_backend.hpp"
#include "device_setting_policy.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <numbers>
#include <thread>
#include <stdexcept>

namespace qw {
namespace {
class SimulatedBackend final : public Backend {
    bool opened_ = false;
    std::size_t channel_ = 0;
    double centerHz_ = 100e6;
    bool fixed_ = false;
    std::vector<Setting> settings_;
    bool streaming_ = false;
    double phase_ = 0, rate_ = 0, amplitude_ = 0.5;
    std::chrono::steady_clock::time_point next_;

public:
    std::vector<DeviceInfo> scan() override { return {{"Simulated tunable receiver (not hardware)", "sim:tunable"}, {"Simulated fixed-band receiver (not hardware)", "sim:fixed"}}; }
    void open(std::size_t index) override {
        if (index > 1) throw std::out_of_range("Invalid simulated device");
        opened_ = true; amplitude_ = 0.5; channel_ = 0; fixed_ = index == 1; centerHz_ = fixed_ ? 10e6 : 100e6;
        settings_ = {
            {"rate", "Sample rate", "Example discrete options", "S/s", "1000000", SettingType::Choice, {{"250000", "250000"}, {"1000000", "1000000"}, {"2000000", "2000000"}}, {}, "Receiver", Presentation::SampleRate},
            {"wideRate", "Variable sample rate", "Example presets and custom values", "S/s", "1250000", SettingType::Real, {{"1000000", "1000000"}, {"2000000", "2000000"}}, {{1000000, 3000000, 0}}, "Receiver", Presentation::SampleRate},
            {"agc", "Automatic gain", "Simulated switch", "", "false", SettingType::Boolean, {}, {}, "Gain", Presentation::Automatic, ChangePolicy::Live},
            {"gain", "Overall gain", "Example specified step", "dB", "5", SettingType::Real, {}, {{-2, 20, 0.5}}, "Gain", Presentation::Gain, ChangePolicy::Live},
            {"gain:tuner", "Tuner gain", "Example unreported step", "dB", "0", SettingType::Real, {}, {{0, 49.6, 0}}, "Gain", Presentation::Gain, ChangePolicy::Live},
            {"device:digital_agc", "Digital AGC", "Simulated RTL-SDR digital gain switch", "", "false", SettingType::Boolean, {}, {}, "Device-specific settings",
                Presentation::Automatic, DeviceSettingPolicy::changePolicy("RTLSDR", "digital_agc", false, SettingType::Boolean)},
            {"device:example", "Example switch", "Simulated setting only", "", "false", SettingType::Boolean, {}, {}, "Device-specific settings"},
            {"device:label", "Example text", "Simulated setting only", "", "Demo", SettingType::String, {}, {}, "Device-specific settings"}
        };
    }
    void close() override { stopStream(); opened_ = false; }
    void startStream() override {
        if (!opened_ || streaming_) throw std::logic_error("Cannot start simulated stream");
        rate_ = std::stod(settings_.front().value);
        phase_ = 0; next_ = std::chrono::steady_clock::now(); streaming_ = true;
    }
    ReadResult readStream(std::span<IqSample> samples) override {
        if (!streaming_) throw std::logic_error("Simulated stream is not active");
        const auto count = std::min<std::size_t>(samples.size(), 4096);
        const double turn = 2.0 * std::numbers::pi;
        const double step = turn * 10000.0 / rate_;
        next_ += std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(static_cast<double>(count) / rate_));
        std::this_thread::sleep_until(next_);
        for (auto& sample : samples.first(count)) {
            sample = {static_cast<float>(amplitude_ * std::cos(phase_)), static_cast<float>(amplitude_ * std::sin(phase_))};
            phase_ += step;
            if (phase_ >= turn) phase_ -= turn;
        }
        return {ReadKind::Samples, count, {}, false, false};
    }
    void stopStream() override { streaming_ = false; }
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
    void refreshLiveSettings(Snapshot& snapshot) override {
        for (auto& setting : snapshot.settings)
            {
                const auto found = std::find_if(settings_.begin(), settings_.end(), [&setting](const Setting& s) { return s.id == setting.id; });
                if (found != settings_.end()) setting.value = found->value;
            }
    }
    void write(const std::string& id, const std::string& value) override {
        const auto found = std::find_if(settings_.begin(), settings_.end(), [&id](const Setting& s) { return s.id == id; });
        if (found == settings_.end()) throw std::invalid_argument("Unknown simulated setting");
        if (found->type == SettingType::Boolean && value != "true" && value != "false") throw std::invalid_argument("Invalid boolean setting");
        if (found->type == SettingType::Choice && std::none_of(found->choices.begin(), found->choices.end(), [&value](const Choice& choice) { return choice.value == value; })) throw std::invalid_argument("Invalid option");
        if (found->type == SettingType::Real) {
            std::size_t consumed = 0;
            const double n = std::stod(value, &consumed);
            if (consumed != value.size() || !std::isfinite(n) || (!found->ranges.empty() && std::none_of(found->ranges.begin(), found->ranges.end(), [n](const Range& r) { return n >= r.minimum && n <= r.maximum; }))) throw std::invalid_argument("Invalid numeric setting");
        }
        found->value = value;
        // Model a driver setting whose value changes as a side effect of AGC.
        if (id == "agc")
            for(auto& setting:settings_) {
                if(setting.id=="device:label") setting.value=value=="true"?"Automatic":"Manual";
                if(value=="true" && setting.id=="gain") setting.value="-2";
                if(value=="true" && setting.id=="gain:tuner") setting.value="7";
            }
        if (id == "gain") amplitude_ = 0.5 * std::pow(10.0, (std::stod(value) - 5.0) / 20.0);
    }
};
}
std::unique_ptr<Backend> makeBackend() { return std::make_unique<SimulatedBackend>(); }
}
