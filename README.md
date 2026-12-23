# Quadrawave

Quadrawave is a receive-only software-defined radio application built with Qt and SoapySDR. It combines a spectrum and waterfall display with its own demodulation and audio-processing engine.

The project is approaching its first release. Linux is the current development platform; an RTL-SDR Blog V4 has been used for hardware testing. Other SoapySDR devices may work, but their features and behavior depend on the installed driver. Windows builds and system audio output have not yet been verified; the Windows audio backend is not implemented.

## Features

- AM, ECSS (synchronous AM), CW, SSB, NFM, and broadcast FM demodulation; broadcast FM supports mono and stereo.
- Interactive FFT spectrum and waterfall, adjustable receive filters, band plans, and frequency stepping.
- Bookmarks with mode-specific settings, station labels on the spectrum, and click-to-tune.
- Hardware gain controls, DSP audio AGC, an uncalibrated S-meter with an optional relative S9 reference, and configurable IQ frequency offset.
- SigMF IQ recording and playback; separate demodulated audio recording in WAV or RF64 format.
- Localhost Hamlib-compatible control for external programs. WSJT-X and Fldigi have been used to exercise the connection.
- English and Japanese user interfaces, and import/export of settings, bookmarks, and band plans.

See [HowToUse.md](HowToUse.md) for operating instructions and current limitations.

## Requirements

- A C++20 compiler and CMake 3.22 or newer.
- Qt 6.4.2 or newer: Widgets, Network, and LinguistTools; Qt Test is required when building tests.
- SoapySDR 0.8 or newer and an appropriate SoapySDR device module for hardware reception.
- The libsamplerate runtime for demodulation and audio rate conversion.
- On Linux, the PulseAudio client library and `pactl` for PulseAudio-compatible output, including PipeWire's PulseAudio compatibility service.

PocketFFT is included in `third_party/pocketfft`; a network download is not needed at build time. RTL-SDR Blog V4 requires a compatible RTL-SDR driver and SoapySDR module; check that your installed driver supports the V4.

## Build on Debian or Ubuntu

Install the development tools and runtime dependencies. The example module below is for an RTL-SDR receiver; use a module appropriate for your device.

```sh
sudo apt install build-essential cmake qt6-base-dev qt6-tools-dev qt6-l10n-tools \
  libsoapysdr-dev soapysdr-tools soapysdr-module-rtlsdr \
  libsamplerate0 libpulse0 pulseaudio-utils
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --parallel
ctest --test-dir build/native --output-on-failure
./build/native/quadrawave
```

The build does not install the application. To install it under a chosen prefix, run `cmake --install build/native --prefix <prefix>`; use appropriate permissions for a system-wide prefix.

For a hardware-free simulation build:

```sh
cmake -S . -B build/sim -DQUADRAWAVE_WITH_SOAPYSDR=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/sim --parallel
ctest --test-dir build/sim --output-on-failure
./build/sim/quadrawave
```

The simulation build cannot connect to real SDR hardware. `QUADRAWAVE_WITH_PULSE_AUDIO=OFF` disables the system audio backend and leaves the internal Null output. Translations are built by default; set `QUADRAWAVE_TRANSLATION_LANGUAGES` to an empty value to disable catalog generation.

## Status and scope

Quadrawave is a receiver: transmitting is not supported. The initial SigMF playback implementation supports a single-channel `cf32_le` recording with one fixed-frequency capture, without seeking or variable-speed playback. SDR feature availability, stream buffering, and supported rates depend on the driver. When a safe transfer-buffer size cannot be inferred from SoapySDR's reported metadata, the driver default is used.

The Windows port is experimental and unverified. In particular, a Windows system audio backend has not been implemented; a build without the Linux PulseAudio backend provides only the internal Null output.

## Icon assets

`assets/quadrawave.svg` is the icon master. The PNG used by the application and the multi-size Windows ICO are generated from it and committed so ordinary builds do not need graphics tools. After editing the SVG, regenerate them with `assets/generate-icons.sh` (requires Inkscape and ImageMagick 7). Linux installation includes both the scalable SVG and the 256-pixel PNG fallback.

## Licensing

Copyright © 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>

Quadrawave is licensed under the GNU General Public License, version 3 or (at your option) any later version: **GPL-3.0-or-later**. See [LICENSE](LICENSE) for the license text.

Third-party components retain their own licenses and notices. The bundled PocketFFT files are distributed under BSD-3-Clause; see [third_party/pocketfft/LICENSE.md](third_party/pocketfft/LICENSE.md) and [third_party/pocketfft/NOTICE.txt](third_party/pocketfft/NOTICE.txt). Other dependencies have their own licensing terms and must be reviewed when distributing binaries.
