<!-- SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
     SPDX-License-Identifier: GPL-3.0-or-later -->

# Installing Quadrawave on Ubuntu and Debian

These instructions are for the amd64 (x86-64) packages. Quadrawave v0.3.4 has been tested on Ubuntu 24.04 (Noble), Ubuntu 26.04 (Resolute), Debian 13 (Trixie), and Debian 12 (Bookworm), using an RTL-SDR Blog V4. The RTL-SDR Blog V3 has also been tested with Quadrawave. Other receivers require a compatible SoapySDR module and driver.

## Ubuntu: PPA

For Ubuntu Noble and Resolute, add the Quadrawave PPA and install the package:

```sh
sudo add-apt-repository ppa:jg8nid/quadrawave
sudo apt update
sudo apt install quadrawave
```

If `add-apt-repository` is not available, install `software-properties-common` first.

## Debian: jg8nid APT repository

For Debian Bookworm and Trixie, install the repository configuration for the current Debian codename, then install Quadrawave:

```sh
sudo curl -fsSL \
    "https://apt.topazium.site/jg8nid-$(. /etc/os-release; echo "$VERSION_CODENAME").sources" \
    -o /etc/apt/sources.list.d/jg8nid.sources

sudo apt update
sudo apt install quadrawave
```

The command requires `curl`; install it with `sudo apt install curl` if needed. The `.sources` file configures the [jg8nid APT repository](https://apt.topazium.site) for the current codename. The command above writes to `jg8nid.sources`; check any existing file with that name before replacing it.

## SDR device support

Install the SoapySDR module and driver for your receiver. For RTL-SDR devices, the distribution's module can be installed with:

```sh
sudo apt install soapysdr-module-rtlsdr
```

**RTL-SDR Blog V3:** For HF reception, Quadrawave supports automatic switching between normal tuner operation and direct sampling when using a compatible SoapyRTLSDR driver.

To enable this feature, open **File → Device settings** and enable **Application options → Automatic direct sampling (SoapyRTLSDR)**. Select the Q (Q-ADC) input for the RTL-SDR Blog V3 using **Automatic direct sampling input**. The switching frequency defaults to 24 MHz and can be changed using **Direct sampling switch frequency**. Below the threshold, direct sampling is selected; at or above it, normal tuner operation is used. This feature is disabled by default. Switching restarts IQ acquisition, so stop IQ recording before tuning across the threshold. See [HowToUse.md](HowToUse.md) for details and limitations.

The RTL-SDR Blog V4 uses an internal upconverter and does not require this setting.

**RTL-SDR Blog V4 on Debian Bookworm:** Bookworm's standard `librtlsdr` 0.6.0 does not provide the support the V4 needs, so the device may be detected without receiving signals correctly. A V4-compatible `librtlsdr` is required; consult the [RTL-SDR Blog V4 guide](https://www.rtl-sdr.com/v4/) for driver installation. In the tested Bookworm setup, the compatible driver was installed under `/usr/local`, the distribution's SoapyRTLSDR module was reinstalled, and the module was verified to load `/usr/local/lib/librtlsdr.so.0`. Confirm the library used in your own setup, since installation methods and library search paths can differ.

Older SoapyRTLSDR versions may report an incorrect lower tuning limit. If your RTL-SDR and its driver support HF, open **File → Device settings** and enable **Application options → Allow HF tuning below reported range**. This option is off by default and does not itself add V4 driver support or enable direct sampling.

## Start receiving

Launch Quadrawave from the application menu or run `quadrawave`. Open **File → Device settings**, scan for your receiver, and attach it. See [HowToUse.md](HowToUse.md) for tuning, audio, recording, and other operating instructions.
