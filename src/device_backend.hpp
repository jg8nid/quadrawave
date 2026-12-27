// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "tuning_controller.hpp"
#include "iq_stream.hpp"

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
// Unknown/device-specific controls default to requiring a stopped stream.
enum class ChangePolicy { StoppedOnly, Live };
struct Choice { std::string value; std::string label; };
struct Setting {
    std::string id, label, description, units, value;
    SettingType type = SettingType::String;
    std::vector<Choice> choices;
    std::vector<Range> ranges;
    std::string group;
    Presentation presentation = Presentation::Automatic;
    ChangePolicy changePolicy = ChangePolicy::StoppedOnly;
    bool editable = true;
};
struct DeviceInfo { std::string label; std::string profileId; };
struct Snapshot {
    std::string deviceName;
    std::size_t channelCount = 0;
    std::size_t channel = 0;
    std::vector<Setting> settings;
    std::vector<std::string> warnings;
    TuningCapabilities tuning;
    bool playback=false;
    std::uint64_t playbackSamples=0;
};
struct Reply {
    std::vector<DeviceInfo> devices;
    std::optional<Snapshot> device;
    bool canResumeReceiver = false;
    std::string error;
    std::optional<TuningState> tuning;
    std::string profileId;
    bool saveProfile = false;
    std::optional<DemodMode> demodMode;
    std::optional<double> demodBandwidthHz;
    std::optional<std::string> afSink;
    std::optional<double> fmDeemphasisUs;
    std::optional<double> ssbLowCut;
    std::optional<EcssSideband> ecssSideband;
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
    // Read back cached controls after a live write without restarting the stream.
    virtual void refreshLiveSettings(Snapshot& snapshot) = 0;
    virtual void setCenterFrequency(double hz) = 0;
    // Optional per-device receive policy; the generic SDR path is unchanged.
    virtual void setReceiveFrequencyHint(double) {}
    virtual bool receiveModeNeedsRetune(double) const { return false; }
    virtual TuningCapabilities tuningCapabilitiesForReceive(const TuningCapabilities& caps, double) const { return caps; }
    virtual void setCenterForReceive(double centerHz, double) { setCenterFrequency(centerHz); }
    virtual void startStream() = 0;
    virtual ReadResult readStream(std::span<IqSample> samples) = 0;
    virtual void stopStream() = 0;
};
std::unique_ptr<Backend> makeBackend();
}
