// SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "iq_stream.hpp"
#include <memory>
#include <span>
#include <QByteArray>
namespace qw {
enum class AudioFileFormat { Wav, Rf64 };
// PCM16 WAV/RF64 header, also usable with large synthetic lengths in tests.
QByteArray audioWaveHeader(AudioFileFormat format,unsigned channels,std::uint64_t dataBytes);
// One DSP producer and an independent bounded disk writer.
class AudioRecorder {
public:
    AudioRecorder(const std::string& directory,unsigned channels,AudioFileFormat format=AudioFileFormat::Wav);
    ~AudioRecorder();
    void enqueue(std::span<const float> samples,unsigned channels) noexcept;
    void finish(std::string reason={});
    void join();
    RecordingStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
