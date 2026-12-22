#pragma once

#include "tuning_controller.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace qw {
// The GUI sees only these value types, never a SoapySDR device or pointer.
enum class SettingType { Boolean, Integer, Real, String, Choice };
// Presentation is semantic, not tied to a specific SDR model. Values stay in Hz/S/s/dB.
enum class Presentation { Automatic, Frequency, SampleRate, Gain, Bandwidth };
struct Choice { std::string value; std::string label; };
struct Setting {
    std::string id, label, description, units, value;
    SettingType type = SettingType::String;
    std::vector<Choice> choices;
    std::vector<Range> ranges;
    std::string group;
    Presentation presentation = Presentation::Automatic;
};
struct DeviceInfo { std::string label; };
struct Snapshot {
    std::string deviceName;
    std::size_t channelCount = 0;
    std::size_t channel = 0;
    std::vector<Setting> settings;
    std::vector<std::string> warnings;
    TuningCapabilities tuning;
};
struct Reply {
    std::vector<DeviceInfo> devices;
    std::optional<Snapshot> device;
    std::string error;
    std::optional<TuningState> tuning;
};
class Backend {
public:
    virtual ~Backend() = default;
    virtual std::vector<DeviceInfo> scan() = 0;
    virtual void open(std::size_t index) = 0;
    virtual void close() = 0;
    virtual void selectChannel(std::size_t channel) = 0;
    virtual Snapshot snapshot() = 0;
    virtual void write(const std::string& id, const std::string& value) = 0;
    virtual void setCenterFrequency(double hz) = 0;
};
std::unique_ptr<Backend> makeBackend();
}
