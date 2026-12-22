#include "device_backend.hpp"
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Constants.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace qw {
namespace {
std::string number(double value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{}) throw std::runtime_error("Cannot format setting value");
    return {buffer, result.ptr};
}
double numeric(const std::string& value) {
    double result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || !std::isfinite(result))
        throw std::invalid_argument("Invalid numeric setting");
    return result;
}
std::vector<Range> ranges(const SoapySDR::RangeList& source) {
    std::vector<Range> out;
    for (const auto& r : source) out.push_back({r.minimum(), r.maximum(), r.step()});
    return out;
}
std::vector<Choice> choices(const std::vector<std::string>& source) {
    std::vector<Choice> out;
    for (const auto& s : source) out.push_back({s, s});
    return out;
}
std::string label(const SoapySDR::Kwargs& args) {
    if (const auto it = args.find("label"); it != args.end() && !it->second.empty()) return it->second;
    std::string result;
    for (const auto& [key, value] : args) { if (!result.empty()) result += ", "; result += key + "=" + value; }
    return result.empty() ? "Unnamed device" : result;
}
struct Deleter {
    void operator()(SoapySDR::Device* device) const noexcept {
        try { if (device) SoapySDR::Device::unmake(device); } catch (...) {}
    }
};
class SoapyBackend final : public Backend {
    using Writer = std::function<void(const std::string&)>;
    SoapySDR::KwargsList discovered_;
    std::unique_ptr<SoapySDR::Device, Deleter> device_;
    std::string name_;
    std::size_t channel_ = 0;
    std::map<std::string, std::pair<Setting, Writer>> writers_;

    static void validate(const Setting& s, const std::string& value) {
        if (s.type == SettingType::Boolean && value != "true" && value != "false")
            throw std::invalid_argument("Invalid boolean setting");
        if (s.type == SettingType::Choice && std::none_of(s.choices.begin(), s.choices.end(), [&](const Choice& c) { return c.value == value; }))
            throw std::invalid_argument("Value is not an available option");
        if (s.type == SettingType::Real || s.type == SettingType::Integer) {
            const double n = numeric(value);
            if (s.type == SettingType::Integer && std::trunc(n) != n) throw std::invalid_argument("Expected an integer");
            if (!s.ranges.empty() && std::none_of(s.ranges.begin(), s.ranges.end(), [&](const Range& r) { return n >= r.minimum && n <= r.maximum; }))
                throw std::invalid_argument("Value outside supported ranges");
        }
    }
    void add(Snapshot& out, Setting setting, Writer writer) {
        const auto id = setting.id;
        writers_.insert_or_assign(id, std::make_pair(setting, std::move(writer)));
        out.settings.push_back(std::move(setting));
    }
    template<class F> static void query(Snapshot& out, const std::string& name, F&& f) {
        try { f(); } catch (const std::exception& e) { out.warnings.push_back(name + ": " + e.what()); }
        catch (...) { out.warnings.push_back(name + ": unsupported or unavailable"); }
    }
    void addNumeric(Snapshot& out, std::string id, std::string title, std::string units,
                    std::string group, std::vector<Range> allowed, double value, std::function<void(double)> setter,
                    Presentation presentation = Presentation::Automatic, const std::vector<double>& presets = {}) {
        if (allowed.empty()) return;
        Setting s;
        s.id = std::move(id); s.label = std::move(title); s.units = std::move(units);
        s.group = std::move(group); s.value = number(value); s.ranges = std::move(allowed);
        s.type = SettingType::Real;
        s.presentation = presentation;
        if (std::all_of(s.ranges.begin(), s.ranges.end(), [](const Range& r) { return r.minimum == r.maximum; })) {
            s.type = SettingType::Choice;
            for (const auto& r : s.ranges) s.choices.push_back({number(r.minimum), number(r.minimum)});
        }
        // A continuous range and an advertised list of convenient values can coexist.
        // In that case the GUI offers presets and still accepts custom rates.
        if (s.type == SettingType::Real) {
            for (const auto preset : presets) {
                if (!std::isfinite(preset) || preset <= 0) continue;
                if (std::none_of(s.ranges.begin(), s.ranges.end(), [preset](const Range& r) { return preset >= r.minimum && preset <= r.maximum; })) continue;
                const auto text = number(preset);
                if (std::none_of(s.choices.begin(), s.choices.end(), [&text](const Choice& c) { return c.value == text; })) s.choices.push_back({text, text});
            }
        }
        add(out, std::move(s), [setter = std::move(setter)](const std::string& v) { setter(numeric(v)); });
    }
    void addArg(Snapshot& out, const SoapySDR::ArgInfo& arg, bool channelScoped) {
        const auto key = arg.key;
        const auto ch = channel_;
        Setting s;
        s.id = (channelScoped ? "channel:" : "device:") + key;
        s.group = channelScoped ? "Channel-specific settings" : "Device-specific settings";
        s.label = arg.name.empty() ? key : arg.name;
        s.description = arg.description; s.units = arg.units;
        s.value = channelScoped ? device_->readSetting(SOAPY_SDR_RX, ch, key) : device_->readSetting(key);
        if (!arg.options.empty()) {
            s.type = SettingType::Choice;
            for (std::size_t i = 0; i < arg.options.size(); ++i)
                s.choices.push_back({arg.options[i], i < arg.optionNames.size() ? arg.optionNames[i] : arg.options[i]});
        } else {
            switch (arg.type) {
            case SoapySDR::ArgInfo::BOOL: s.type = SettingType::Boolean; break;
            case SoapySDR::ArgInfo::INT: s.type = SettingType::Integer; break;
            case SoapySDR::ArgInfo::FLOAT: s.type = SettingType::Real; break;
            default: s.type = SettingType::String; break;
            }
            // A default-constructed range (0,0) does not describe a useful bound.
            if (arg.range.minimum() != 0 || arg.range.maximum() != 0)
                s.ranges = {{arg.range.minimum(), arg.range.maximum(), arg.range.step()}};
        }
        add(out, std::move(s), [this, ch, key, channelScoped](const std::string& v) {
            if (channelScoped) device_->writeSetting(SOAPY_SDR_RX, ch, key, v);
            else device_->writeSetting(key, v);
        });
    }
public:
    std::vector<DeviceInfo> scan() override {
        discovered_ = SoapySDR::Device::enumerate();
        std::vector<DeviceInfo> out;
        for (const auto& args : discovered_) out.push_back({label(args)});
        return out;
    }
    void open(std::size_t index) override {
        const auto& args = discovered_.at(index);
        auto name = label(args);
        std::unique_ptr<SoapySDR::Device, Deleter> next(SoapySDR::Device::make(args));
        if (!next) throw std::runtime_error("SoapySDR could not open this device");
        if (next->getNumChannels(SOAPY_SDR_RX) == 0) throw std::runtime_error("This device has no RX channels");
        name_ = std::move(name); channel_ = 0; device_ = std::move(next);
    }
    void close() override { writers_.clear(); device_.reset(); }
    void selectChannel(std::size_t ch) override {
        if (!device_ || ch >= device_->getNumChannels(SOAPY_SDR_RX)) throw std::out_of_range("Invalid RX channel");
        channel_ = ch;
    }
    Snapshot snapshot() override {
        if (!device_) throw std::logic_error("No open device");
        writers_.clear();
        Snapshot out;
        out.deviceName = name_; out.channelCount = device_->getNumChannels(SOAPY_SDR_RX); out.channel = channel_;
        const auto ch = channel_;
        constexpr auto rx = SOAPY_SDR_RX;
        query(out, "Center frequency", [&] { out.tuning.centerHz = device_->getFrequency(rx, ch); });
        query(out, "Tuning ranges", [&] { out.tuning.centerRanges = ranges(device_->getFrequencyRange(rx, ch)); });
        query(out, "IQ sample rate", [&] { out.tuning.sampleRateHz = device_->getSampleRate(rx, ch); });
        query(out, "IQ bandwidth", [&] { out.tuning.bandwidthHz = device_->getBandwidth(rx, ch); });
        query(out, "Sample rate", [&] {
            std::vector<Range> allowed;
            try { allowed = ranges(device_->getSampleRateRange(rx, ch)); }
            catch (...) { /* A legacy plugin may implement only the list API. */ }
            std::vector<double> presets;
            // SoapySDR 0.8 exposes the legacy list in addition to ranges. Some
            // plugins publish useful discrete choices only through this API.
            try { presets = device_->listSampleRates(rx, ch); }
            catch (...) { /* A plugin may implement only the range API. */ }
            std::erase_if(presets, [](double v) { return !std::isfinite(v) || v <= 0; });
            if (allowed.empty()) for (const auto rate : presets) allowed.push_back({rate, rate, 0});
            if (presets.empty()) {
                // Some plugins describe only ranges. Offer a finite stepped
                // range as a list, or its advertised endpoints as shortcuts.
                for (const auto& r : allowed) {
                    if (!std::isfinite(r.minimum) || !std::isfinite(r.maximum) || r.maximum < r.minimum || r.minimum <= 0) continue;
                    const auto steps = r.step > 0 ? std::floor((r.maximum - r.minimum) / r.step + 1e-8) : -1.0;
                    if (steps >= 0 && steps <= 128) {
                        for (int i = 0; i <= static_cast<int>(steps); ++i) presets.push_back(std::min(r.maximum, r.minimum + static_cast<double>(i) * r.step));
                    } else { presets.push_back(r.minimum); presets.push_back(r.maximum); }
                }
            }
            std::sort(presets.begin(), presets.end());
            presets.erase(std::unique(presets.begin(), presets.end()), presets.end());
            addNumeric(out, "sampleRate", "Sample rate", "S/s", "Receiver", std::move(allowed), device_->getSampleRate(rx, ch), [this, ch](double v) { device_->setSampleRate(rx, ch, v); }, Presentation::SampleRate, presets);
        });
        query(out, "Bandwidth", [&] {
            addNumeric(out, "bandwidth", "Bandwidth", "Hz", "Receiver", ranges(device_->getBandwidthRange(rx, ch)), device_->getBandwidth(rx, ch), [this, ch](double v) { device_->setBandwidth(rx, ch, v); }, Presentation::Bandwidth);
        });
        query(out, "Antennas", [&] {
            auto options = choices(device_->listAntennas(rx, ch));
            if (options.empty()) return;
            Setting s; s.id = "antenna"; s.label = "Antenna"; s.group = "Receiver";
            s.type = SettingType::Choice; s.choices = std::move(options); s.value = device_->getAntenna(rx, ch);
            add(out, std::move(s), [this, ch](const std::string& v) { device_->setAntenna(rx, ch, v); });
        });
        query(out, "Gain mode", [&] {
            if (!device_->hasGainMode(rx, ch)) return;
            Setting s; s.id = "agc"; s.label = "Automatic gain"; s.group = "Gain";
            s.type = SettingType::Boolean; s.value = device_->getGainMode(rx, ch) ? "true" : "false";
            add(out, std::move(s), [this, ch](const std::string& v) { device_->setGainMode(rx, ch, v == "true"); });
        });
        query(out, "Overall gain", [&] {
            const auto r = device_->getGainRange(rx, ch);
            addNumeric(out, "gain", "Overall gain", "dB", "Gain", ranges({r}), device_->getGain(rx, ch), [this, ch](double v) { device_->setGain(rx, ch, v); }, Presentation::Gain);
        });
        query(out, "Gain stages", [&] {
            for (const auto& name : device_->listGains(rx, ch)) query(out, name, [&] {
                const auto r = device_->getGainRange(rx, ch, name);
                addNumeric(out, "gain:" + name, name, "dB", "Gain", ranges({r}), device_->getGain(rx, ch, name), [this, ch, name](double v) { device_->setGain(rx, ch, name, v); }, Presentation::Gain);
            });
        });
        query(out, "Device settings", [&] {
            for (const auto& arg : device_->getSettingInfo()) query(out, arg.key, [&] { addArg(out, arg, false); });
        });
        query(out, "Channel settings", [&] {
            for (const auto& arg : device_->getSettingInfo(rx, ch)) query(out, arg.key, [&] { addArg(out, arg, true); });
        });
        return out;
    }
    void setCenterFrequency(double hz) override {
        if (!device_) throw std::logic_error("No open device");
        // Let the driver coordinate RF, LO and its internal DDC as appropriate.
        device_->setFrequency(SOAPY_SDR_RX, channel_, hz);
    }
    void write(const std::string& id, const std::string& value) override {
        const auto& [setting, writer] = writers_.at(id);
        validate(setting, value); writer(value);
    }
};
}
std::unique_ptr<Backend> makeBackend() { return std::make_unique<SoapyBackend>(); }
}
