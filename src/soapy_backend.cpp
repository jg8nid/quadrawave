#include "device_backend.hpp"
#include "device_setting_policy.hpp"
#include "device_display_name.hpp"
#include "soapy_stream_setup.hpp"
#include "rtl_frequency_policy.hpp"
#include "rtl_timestamp_compat.hpp"
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Constants.h>
#include <SoapySDR/Formats.h>
#include <SoapySDR/Errors.h>
#include <exception>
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

struct Deleter {
    void operator()(SoapySDR::Device* device) const noexcept {
        try { if (device) SoapySDR::Device::unmake(device); } catch (...) {}
    }
};
class SoapyBackend final : public Backend {
    using Writer = std::function<void(const std::string&)>;
    SoapySDR::KwargsList discovered_;
    std::unique_ptr<SoapySDR::Device, Deleter> device_;
    SoapySDR::Stream* stream_ = nullptr;
    std::size_t mtu_ = 0;
    bool streamFaulted_ = false;
    bool allowHfTuning_ = false;
    bool autoDirectSampling_ = false;
    double directSamplingThresholdHz_ = 24000000;
    std::string directSamplingInput_ = "2";
    std::optional<double> receiveFrequencyHint_;
    RtlTimestampCompat rtlTimestamp_;
    std::string name_, driverKey_;
    DeviceSettingPolicy settingPolicy_;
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
        if (presentation == Presentation::Gain) s.changePolicy = ChangePolicy::Live;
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
        s.changePolicy = settingPolicy_.changePolicy(driverKey_,key,channelScoped,s.type);
        if (!channelScoped && key=="direct_samp" && autoDirectSampling_) s.editable=false;
        add(out, std::move(s), [this, ch, key, channelScoped](const std::string& v) {
            if (!channelScoped && key=="direct_samp" && autoDirectSampling_)
                throw std::logic_error("Disable automatic direct sampling before changing direct sampling manually");
            if (channelScoped) device_->writeSetting(SOAPY_SDR_RX, ch, key, v);
            else device_->writeSetting(key, v);
        });
    }
public:
    std::vector<DeviceInfo> scan() override {
        discovered_ = SoapySDR::Device::enumerate();
        std::vector<DeviceInfo> out;
        for (const auto& args : discovered_) {
            std::string id;
            const auto driver = args.find("driver");
            const auto serial = args.find("serial");
            if (driver != args.end() && serial != args.end() && !serial->second.empty())
                id = driver->second + ":" + serial->second;
            out.push_back({deviceDisplayName(args), std::move(id)});
        }
        // Some dongles ship with the same serial. Don't apply a profile to
        // indistinguishable devices discovered together.
        std::map<std::string, std::size_t> counts;
        for (const auto& info : out) ++counts[info.profileId];
        for (auto& info : out) if (counts[info.profileId] > 1) info.profileId.clear();
        return out;
    }
    void open(std::size_t index) override {
        const auto& args = discovered_.at(index);
        auto name = deviceDisplayName(args);
        std::unique_ptr<SoapySDR::Device, Deleter> next(SoapySDR::Device::make(args));
        if (!next) throw std::runtime_error("SoapySDR could not open this device");
        if (next->getNumChannels(SOAPY_SDR_RX) == 0) throw std::runtime_error("This device has no RX channels");
        // Read external policies only before streaming. Identification failure
        // must not prevent ordinary receiver use; unknown drivers stay locked.
        driverKey_.clear();
        try { driverKey_=next->getDriverKey(); } catch (...) {}
        if(driverKey_.empty()) {
            if(auto it=args.find("driver");it!=args.end()) driverKey_=it->second;
        }
        settingPolicy_=DeviceSettingPolicy::load(DeviceSettingPolicy::defaultPath());
        name_ = std::move(name); channel_ = 0; device_ = std::move(next); streamFaulted_ = false; allowHfTuning_ = false; autoDirectSampling_ = false; directSamplingThresholdHz_=24000000; directSamplingInput_="2"; receiveFrequencyHint_.reset();
    }
    ~SoapyBackend() override { try { stopStream(); } catch (...) {} }
    void close() override {
        try { stopStream(); }
        catch (...) { writers_.clear(); device_.reset(); throw; }
        writers_.clear(); device_.reset();
    }
    void startStream() override {
        if (!device_ || stream_) throw std::logic_error("Cannot start RX stream");
        if (streamFaulted_) throw std::logic_error("Previous stream cleanup failed; close and reopen the receiver");
        const double timestampRate=driverKey_=="RTLSDR" ? device_->getSampleRate(SOAPY_SDR_RX,channel_) : 0;
        auto* next = setupRxStream(*device_,channel_);
        if (!next) throw std::runtime_error("SoapySDR setupStream returned no stream");
        try {
            mtu_ = device_->getStreamMTU(next);
            if (mtu_ == 0) throw std::runtime_error("Invalid RX stream MTU");
            const int result = device_->activateStream(next);
            if (result != 0) throw std::runtime_error(std::string("activateStream: ") + SoapySDR_errToStr(result));
        } catch (...) {
            try { device_->closeStream(next); } catch (...) { streamFaulted_ = true; }
            throw;
        }
        stream_ = next;
        rtlTimestamp_.reset(timestampRate, driverKey_=="RTLSDR");
    }
    ReadResult readStream(std::span<IqSample> samples) override {
        if (!stream_) throw std::logic_error("RX stream is not active");
        void* buffers[] = {samples.data()};
        int flags = 0;
        long long timeNs = 0;
        const auto limit = std::min(samples.size(), mtu_);
        const int result = device_->readStream(stream_, buffers, limit, flags, timeNs, 100000);
        if (result == SOAPY_SDR_TIMEOUT) return {};
        if (result == 0) return {ReadKind::Empty, 0, {}, false, false};
        if (result == SOAPY_SDR_OVERFLOW) { rtlTimestamp_.discontinuity(); return {ReadKind::Overflow, 0, {}, false, false}; }
        if (result == SOAPY_SDR_CORRUPTION) { rtlTimestamp_.discontinuity(); return {ReadKind::Corruption, 0, {}, false, false}; }
        if (result < 0) throw std::runtime_error(std::string("readStream: ") + SoapySDR_errToStr(result));
        if (static_cast<std::size_t>(result) > limit) throw std::runtime_error("Driver returned an invalid IQ sample count");
        const auto time=rtlTimestamp_.process((flags & SOAPY_SDR_HAS_TIME) ? std::optional<long long>{timeNs} : std::nullopt,
            static_cast<std::size_t>(result), (flags & SOAPY_SDR_MORE_FRAGMENTS)!=0);
        return {ReadKind::Samples, static_cast<std::size_t>(result), time,
            (flags & SOAPY_SDR_END_ABRUPT) != 0, (flags & SOAPY_SDR_END_BURST) != 0,rtlTimestamp_.active()};
    }
    void stopStream() override {
        if (!stream_) return;
        auto* stream = std::exchange(stream_, nullptr);
        std::exception_ptr failure;
        try {
            const int result = device_->deactivateStream(stream);
            if (result != 0) throw std::runtime_error(std::string("deactivateStream: ") + SoapySDR_errToStr(result));
        } catch (...) { failure = std::current_exception(); }
        try { device_->closeStream(stream); }
        catch (...) { if (!failure) failure = std::current_exception(); }
        if (failure) { streamFaulted_ = true; std::rethrow_exception(failure); }
    }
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
        if (isRtlSdrDriver(driverKey_)) {
            extendRtlHfRange(driverKey_, allowHfTuning_ || autoDirectSampling_, out.tuning.centerRanges);
            Setting s; s.id = "app:allowHfTuning"; s.label = "Allow HF tuning below reported range";
            s.description = "Allow RTL-SDR tuning below the driver-reported range. The device and driver must support HF reception.";
            s.group = "Application options"; s.type = SettingType::Boolean;
            s.value = allowHfTuning_ ? "true" : "false";
            add(out, std::move(s), [this](const std::string& value) { allowHfTuning_ = value == "true"; });
            query(out, "Automatic direct sampling", [&] {
                const auto info=device_->getSettingInfo();
                const auto direct=std::find_if(info.begin(),info.end(),[](const auto& arg) {
                    return arg.key=="direct_samp" && std::find(arg.options.begin(),arg.options.end(),"0")!=arg.options.end() &&
                           (std::find(arg.options.begin(),arg.options.end(),"1")!=arg.options.end() || std::find(arg.options.begin(),arg.options.end(),"2")!=arg.options.end());
                });
                if(direct==info.end()) return;
                const bool supportsI=std::find(direct->options.begin(),direct->options.end(),"1")!=direct->options.end();
                const bool supportsQ=std::find(direct->options.begin(),direct->options.end(),"2")!=direct->options.end();
                if((directSamplingInput_=="1" && !supportsI) || (directSamplingInput_=="2" && !supportsQ)) directSamplingInput_=supportsQ?"2":"1";
                Setting a; a.id="app:autoDirectSampling"; a.label="Automatic direct sampling (SoapyRTLSDR)";
                a.description="Use the selected direct-sampling input below the switch frequency and normal sampling at or above it. Verify the receiver's HF input wiring; V4 and V4Lc do not need this setting.";
                a.group="Application options"; a.type=SettingType::Boolean; a.value=autoDirectSampling_?"true":"false";
                add(out,std::move(a),[this](const std::string& value) {
                    const bool enabled=value=="true";
                    if(!enabled) {autoDirectSampling_=false;return;}
                    const auto center=device_->getFrequency(SOAPY_SDR_RX,channel_);
                    autoDirectSampling_=true;
                    try {setCenterForReceive(center,receiveFrequencyHint_.value_or(center));} catch(...) {autoDirectSampling_=false;throw;}
                });
                Setting threshold; threshold.id="app:directSamplingThreshold"; threshold.label="Direct sampling switch frequency";
                threshold.description="Below this receive frequency, use the selected direct-sampling input when automatic switching is enabled.";
                threshold.group="Application options"; threshold.type=SettingType::Real; threshold.presentation=Presentation::Frequency;
                threshold.units="Hz"; threshold.value=number(directSamplingThresholdHz_); threshold.ranges={{1,1764000000,0}};
                add(out,std::move(threshold),[this](const std::string& value) {
                    const auto previous=directSamplingThresholdHz_; directSamplingThresholdHz_=numeric(value);
                    if(!autoDirectSampling_) return;
                    try { const auto center=device_->getFrequency(SOAPY_SDR_RX,channel_);setCenterForReceive(center,receiveFrequencyHint_.value_or(center)); }
                    catch(...) {directSamplingThresholdHz_=previous;throw;}
                });
                Setting input;input.id="app:directSamplingInput";input.label="Automatic direct sampling input";
                input.description="Choose the I or Q input connected to the receiver's HF path. RTL-SDR Blog V3 uses Q.";
                input.group="Application options";input.type=SettingType::Choice;input.value=directSamplingInput_;
                if(supportsI) input.choices.push_back({"1","I (I-ADC)"});
                if(supportsQ) input.choices.push_back({"2","Q (Q-ADC)"});
                add(out,std::move(input),[this](const std::string& value) {
                    const auto previous=directSamplingInput_;directSamplingInput_=value;
                    if(!autoDirectSampling_) return;
                    try {const auto center=device_->getFrequency(SOAPY_SDR_RX,channel_);setCenterForReceive(center,receiveFrequencyHint_.value_or(center));}
                    catch(...) {directSamplingInput_=previous;throw;}
                });
            });
        }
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
            addNumeric(out, "sampleRate", "Sample rate", "S/s", "Receiver", std::move(allowed), device_->getSampleRate(rx, ch), [this, ch](double v) { device_->setSampleRate(SOAPY_SDR_RX, ch, v); }, Presentation::SampleRate, presets);
        });
        query(out, "Bandwidth", [&] {
            addNumeric(out, "bandwidth", "Bandwidth", "Hz", "Receiver", ranges(device_->getBandwidthRange(rx, ch)), device_->getBandwidth(rx, ch), [this, ch](double v) { device_->setBandwidth(SOAPY_SDR_RX, ch, v); }, Presentation::Bandwidth);
        });
        query(out, "Antennas", [&] {
            auto options = choices(device_->listAntennas(rx, ch));
            if (options.empty()) return;
            Setting s; s.id = "antenna"; s.label = "Antenna"; s.group = "Receiver";
            s.type = SettingType::Choice; s.choices = std::move(options); s.value = device_->getAntenna(rx, ch);
            add(out, std::move(s), [this, ch](const std::string& v) { device_->setAntenna(SOAPY_SDR_RX, ch, v); });
        });
        query(out, "Gain mode", [&] {
            if (!device_->hasGainMode(rx, ch)) return;
            Setting s; s.id = "agc"; s.label = "Automatic gain"; s.group = "Gain";
            s.type = SettingType::Boolean; s.value = device_->getGainMode(rx, ch) ? "true" : "false";
            s.changePolicy = ChangePolicy::Live;
            add(out, std::move(s), [this, ch](const std::string& v) { device_->setGainMode(SOAPY_SDR_RX, ch, v == "true"); });
        });
        query(out, "Overall gain", [&] {
            const auto r = device_->getGainRange(rx, ch);
            addNumeric(out, "gain", "Overall gain", "dB", "Gain", ranges({r}), device_->getGain(rx, ch), [this, ch](double v) { device_->setGain(SOAPY_SDR_RX, ch, v); }, Presentation::Gain);
        });
        query(out, "Gain stages", [&] {
            for (const auto& name : device_->listGains(rx, ch)) query(out, name, [&] {
                const auto r = device_->getGainRange(rx, ch, name);
                addNumeric(out, "gain:" + name, name, "dB", "Gain", ranges({r}), device_->getGain(rx, ch, name), [this, ch, name](double v) { device_->setGain(SOAPY_SDR_RX, ch, name, v); }, Presentation::Gain);
            });
        });
        if(!settingPolicy_.warning().empty()) out.warnings.push_back(settingPolicy_.warning());
        query(out, "Device settings", [&] {
            for (const auto& arg : device_->getSettingInfo()) query(out, arg.key, [&] { addArg(out, arg, false); });
        });
        query(out, "Channel settings", [&] {
            for (const auto& arg : device_->getSettingInfo(rx, ch)) query(out, arg.key, [&] { addArg(out, arg, true); });
        });
        return out;
    }
    void setReceiveFrequencyHint(double hz) override { receiveFrequencyHint_=hz; }
    bool receiveModeNeedsRetune(double hz) const override {
        return autoDirectSampling_ && device_ && device_->readSetting("direct_samp") != (hz<directSamplingThresholdHz_?directSamplingInput_:"0");
    }
    TuningCapabilities tuningCapabilitiesForReceive(const TuningCapabilities& caps,double receiveHz) const override {
        if(!autoDirectSampling_ || !device_ || receiveHz<directSamplingThresholdHz_) return caps;
        auto result=caps;
        const auto hardware=device_->getFrequencyRange(SOAPY_SDR_RX,channel_,"RF");
        if(hardware.empty()) throw std::runtime_error("Cannot determine the tuner frequency range for automatic direct sampling");
        result.centerRanges.clear();
        for(const auto& available:caps.centerRanges) for(const auto& real:hardware) {
            const auto lower=std::max(available.minimum,real.minimum());
            const auto upper=std::min(available.maximum,real.maximum());
            if(lower<=upper) result.centerRanges.push_back({lower,upper,0});
        }
        return result;
    }
    void setCenterFrequency(double hz) override { setCenterForReceive(hz,hz); }
    void setCenterForReceive(double hz,double receiveHz) override {
        if (!device_) throw std::logic_error("No open device");
        if(autoDirectSampling_ && receiveHz>=directSamplingThresholdHz_) {
            const auto available=device_->getFrequencyRange(SOAPY_SDR_RX,channel_,"RF");
            if(std::none_of(available.begin(),available.end(),[hz](const auto& r){return hz>=r.minimum() && hz<=r.maximum();}))
                throw std::out_of_range("Offset IQ center is outside the receiver tuning range");
        }
        std::string previousMode;
        double previousCenter=0;
        bool switching=false;
        if(autoDirectSampling_) {
            const std::string target=receiveHz<directSamplingThresholdHz_?directSamplingInput_:"0";
            previousMode=device_->readSetting("direct_samp");
            switching=previousMode!=target;
            if(switching) previousCenter=device_->getFrequency(SOAPY_SDR_RX,channel_);
        }
        try {
          if(switching) {
            const std::string target=receiveHz<directSamplingThresholdHz_?directSamplingInput_:"0";
            device_->writeSetting("direct_samp",target);
            if(device_->readSetting("direct_samp")!=target) throw std::runtime_error("Automatic direct sampling could not be applied");
          }
          if (isRtlSdrDriver(driverKey_) && (allowHfTuning_ || autoDirectSampling_)) {
            const auto reported = device_->getFrequencyRange(SOAPY_SDR_RX, channel_, "RF");
            if (!reported.empty()) {
                const auto lowest = std::min_element(reported.begin(), reported.end(),
                    [](const auto& a, const auto& b) { return a.minimum() < b.minimum(); });
                if (hz < lowest->minimum()) {
                    // Bypass the generic Soapy tuning algorithm, which clips to its reported RF range.
                    device_->setFrequency(SOAPY_SDR_RX, channel_, "RF", hz);
                    return;
                }
            }
          }
          // Let the driver coordinate RF, LO and its internal DDC as appropriate.
          device_->setFrequency(SOAPY_SDR_RX, channel_, hz);
        } catch(...) {
            const auto failure=std::current_exception();
            if(switching) {
                try { device_->writeSetting("direct_samp",previousMode); device_->setFrequency(SOAPY_SDR_RX,channel_,"RF",previousCenter); }
                catch(...) { throw std::runtime_error("Automatic direct sampling failed and the previous receiver state could not be restored"); }
            }
            std::rethrow_exception(failure);
        }
    }
    void refreshLiveSettings(Snapshot& snapshot) override {
        if (!device_) throw std::logic_error("No open device");
        // A change of one gain stage can affect the overall gain and vice versa.
        // Re-read all previously discovered values; do not re-enumerate capabilities during streaming.
        std::string errors;
        for (auto& setting : snapshot.settings) {
            try {
                if (setting.id == "sampleRate") setting.value = number(device_->getSampleRate(SOAPY_SDR_RX, channel_));
                else if (setting.id == "bandwidth") setting.value = number(device_->getBandwidth(SOAPY_SDR_RX, channel_));
                else if (setting.id == "antenna") setting.value = device_->getAntenna(SOAPY_SDR_RX, channel_);
                else if (setting.id == "agc") setting.value = device_->getGainMode(SOAPY_SDR_RX, channel_) ? "true" : "false";
                else if (setting.id == "gain") setting.value = number(device_->getGain(SOAPY_SDR_RX, channel_));
                else if (setting.id.starts_with("gain:")) setting.value = number(device_->getGain(SOAPY_SDR_RX, channel_, setting.id.substr(5)));
                else if (setting.id.starts_with("device:")) setting.value = device_->readSetting(setting.id.substr(7));
                else if (setting.id.starts_with("channel:")) setting.value = device_->readSetting(SOAPY_SDR_RX, channel_, setting.id.substr(8));
            } catch (const std::exception& e) {
                if (!errors.empty()) errors += "; ";
                errors += setting.label + ": " + e.what();
            } catch (...) {
                if (!errors.empty()) errors += "; ";
                errors += setting.label + ": unknown error";
            }
        }
        // Verify geometry independently of the presence of writable widgets.
        auto readGeometry = [&](const char* name, auto getter, auto& destination) {
            try { destination = getter(); }
            catch (const std::exception& e) {
                if (!errors.empty()) errors += "; ";
                errors += std::string(name) + ": " + e.what();
            } catch (...) {
                if (!errors.empty()) errors += "; ";
                errors += std::string(name) + ": unknown error";
            }
        };
        readGeometry("IQ center", [&]{ return device_->getFrequency(SOAPY_SDR_RX, channel_); }, snapshot.tuning.centerHz);
        readGeometry("Sample rate", [&]{ return device_->getSampleRate(SOAPY_SDR_RX, channel_); }, snapshot.tuning.sampleRateHz);
        if(snapshot.tuning.bandwidthHz)
            readGeometry("Bandwidth", [&]{ return device_->getBandwidth(SOAPY_SDR_RX, channel_); }, snapshot.tuning.bandwidthHz);
        if (!errors.empty()) throw std::runtime_error("Live setting read-back failed (last known values shown): " + errors);
    }
    void write(const std::string& id, const std::string& value) override {
        const auto& [setting, writer] = writers_.at(id);
        validate(setting, value); writer(value);
    }
};
}
std::unique_ptr<Backend> makeBackend() { return std::make_unique<SoapyBackend>(); }
}
