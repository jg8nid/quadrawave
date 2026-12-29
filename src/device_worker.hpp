// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "device_backend.hpp"
#include "spectrum_analyzer.hpp"
#include "af_sink.hpp"
#include "audio_recorder.hpp"
#include "af_filter.hpp"
#include <condition_variable>
#include <atomic>
#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>

namespace qw {
enum class Operation { Scan, Open, Close, SelectChannel, Write, Tune, CenterOnReceive, StartRecording, StopRecording, StartAudioRecording, StopAudioRecording, StartDemod, StopDemod, SetDemodBandwidth, SetAfSink, SetEcssSideband, SetFmDeemphasis, OpenSigmf, RestartPlayback, ResumeReceiver };
struct Command {
    Operation operation;
    std::size_t index = 0;
    std::string id, value;
    double receiveHz = 0.0;
    double bandwidthHz = 6000;
    float volume = 0.25f;
    DemodMode mode=DemodMode::AM;
    double deemphasisUs=50;
    EcssSideband ecssSideband=EcssSideband::Both;
    double ssbLowCut=ssbLowCutHz;
    AudioFileFormat audioFormat=AudioFileFormat::Wav;
    IqRecordingFormat iqFormat=IqRecordingFormat::Cf32;
    OffsetMode offsetMode=OffsetMode::Off;
    double fixedOffsetHz=100000;
    bool bookmarkTune=false;
};
// Single command in flight: GUI is disabled while a command is running.
class DeviceWorker {
public:
    using Callback = std::function<void(Reply)>;
    using BackendFactory = std::function<std::unique_ptr<Backend>()>;
    explicit DeviceWorker(Callback callback,AfSinkFactory audioFactory={},BackendFactory backendFactory={});
    ~DeviceWorker();
    DeviceWorker(const DeviceWorker&) = delete;
    DeviceWorker& operator=(const DeviceWorker&) = delete;
    void submit(Command command);
    [[nodiscard]] StreamStatus streamStatus() const;
    std::shared_ptr<const SpectrumFrame> spectrumFrame() const {
        auto frame=spectrum_.load();
        return frame && frame->config==*spectrumConfig_.load()?frame:nullptr;
    }
    void setSpectrumConfig(SpectrumConfig config) {
        if(validSpectrumConfig(config) && config!=*spectrumConfig_.load()) {
            spectrumConfig_.store(std::make_shared<const SpectrumConfig>(config));
            spectrum_.store({});
        }
    }
    std::shared_ptr<const SpectrumFrame> demodSpectrumFrame() const {
        auto frame=demodSpectrum_.load();
        return frame && frame->config==*demodSpectrumConfig_.load() && frame->centerHz==static_cast<double>(demodSpectrumEpoch_.load())?frame:nullptr;
    }
    void setDemodSpectrumEnabled(bool enabled) {
        if(demodSpectrumEnabled_.exchange(enabled)!=enabled) {++demodSpectrumEpoch_;demodSpectrum_.store({});}
    }
    void setDemodSpectrumDcRemoval(bool enabled) {
        demodSpectrumConfig_.store(std::make_shared<const SpectrumConfig>(SpectrumConfig{16384,SpectrumWindow::Hann,enabled,false}));
        demodSpectrum_.store({});
    }
    void setDspAgc(DemodMode mode,DspAgcMode agc) noexcept {
        const auto index=static_cast<std::size_t>(mode);
        if(index<dspAgc_.size()) dspAgc_[index].store(agc);
    }
    void setAfFilter(AfFilterConfig config) { afFilter_.store(std::make_shared<const AfFilterConfig>(config)); }
    void setSquelch(double level) noexcept { squelch_.store(std::clamp(level,0.0,1.0)); }
    void setCwPitch(double hz) noexcept { cwPitch_.store(std::clamp(hz,500.0,1000.0)); }
    void setPlaybackRepeat(bool enabled) noexcept { playbackRepeat_.store(enabled); }
    void setVolume(float value) noexcept { volume_.store(std::clamp(value,0.0f,1.0f)); }
private:
    void run(std::stop_token stop);
    Callback callback_;
    const AfSinkFactory audioFactory_;
    const BackendFactory backendFactory_;
    std::mutex mutex_;
    mutable std::mutex statusMutex_;
    StreamStatus streamStatus_;
    std::condition_variable_any ready_;
    std::optional<Command> pending_;
    DspAgcSettings dspAgc_{
        defaultDspAgc(DemodMode::AM),defaultDspAgc(DemodMode::BroadcastFmMono),
        defaultDspAgc(DemodMode::BroadcastFmStereo),defaultDspAgc(DemodMode::USB),
        defaultDspAgc(DemodMode::LSB),defaultDspAgc(DemodMode::NBFM),defaultDspAgc(DemodMode::ECSS),defaultDspAgc(DemodMode::CW)};
    std::atomic<std::shared_ptr<const AfFilterConfig>> afFilter_{std::make_shared<const AfFilterConfig>()};
    std::atomic<double> squelch_{0};
    std::atomic<double> cwPitch_{800};
    std::atomic<float> volume_{0.25f};
    std::atomic<bool> demodSpectrumEnabled_{false};
    std::atomic<bool> playbackRepeat_{false};
    std::atomic<std::shared_ptr<const SpectrumFrame>> demodSpectrum_;
    std::atomic<std::shared_ptr<const SpectrumConfig>> demodSpectrumConfig_{std::make_shared<const SpectrumConfig>(SpectrumConfig{16384,SpectrumWindow::Hann,false,false})};
    std::atomic<std::uint64_t> demodSpectrumEpoch_{0};
    std::atomic<std::shared_ptr<const SpectrumFrame>> spectrum_;
    std::atomic<std::shared_ptr<const SpectrumConfig>> spectrumConfig_{std::make_shared<const SpectrumConfig>()};
    std::jthread thread_; // Declared last: all shared state exists before it starts.
};
}
