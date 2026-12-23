#pragma once
#include "iq_stream.hpp"
#include <span>
namespace qw {
inline constexpr unsigned afRate=48000;
class Demodulator {
public:
    virtual ~Demodulator()=default;
    virtual void configure(double sampleRate,double offset,double bandwidth)=0;
    virtual void configureWithSsbLowCut(double sampleRate,double offset,double bandwidth,double lowCut) { setSsbLowCut(lowCut);configure(sampleRate,offset,bandwidth); }
    virtual void setBandwidth(double bandwidth)=0;
    virtual void setSsbLowCut(double) {}
    virtual void setSsbPassband(double bandwidth,double lowCut) { setSsbLowCut(lowCut);setBandwidth(bandwidth); }
    virtual void setAudioCorrectionPpm(double ppm)=0;
    virtual std::span<const float> process(std::span<const IqSample> input)=0;
    virtual unsigned channels() const noexcept { return 1; }
    virtual void setSquelch(double) {}
    virtual bool squelchOpen() const noexcept { return true; }
    virtual double channelPowerDbfs() const noexcept { return -120; }
    virtual std::optional<double> signalPowerDbfs() const noexcept { return {}; }
    virtual void setEcssSideband(EcssSideband) {}
    virtual void setFmDeemphasis(double) {}
    virtual void setCwPitch(double) {}
    virtual bool carrierLocked() const noexcept { return false; }
    virtual bool carrierHoldover() const noexcept { return false; }
    virtual double carrierOffsetHz() const noexcept { return 0; }
    virtual bool pilotLocked() const noexcept { return false; }
};
}
