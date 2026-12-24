# Using Quadrawave

This guide describes the English interface. The **Language** menu also offers Japanese and the system default; changing languages restarts the application.

## Connect a receiver

1. Install a compatible SoapySDR driver and connect the receiver.
2. Start Quadrawave and open **File → Device settings**, or press **Ctrl+D**.
3. Select **Scan**, choose the receiver, and select **Attach**.
4. Choose the sample rate and other device settings exposed by the driver. Changes are applied automatically and read back from the device.
5. Close the settings dock if desired. Closing the dock does not detach the receiver; use **Detach** in the dock to disconnect it.

Device settings and the receive frequency are saved for identifiable receivers. A uniquely identified receiver that was still attached when Quadrawave closed can be reattached automatically at the next start. Demodulation and recording are not started automatically. When hardware automatic gain is switched off, Quadrawave restores the saved manual gain where available.

For RTL-SDR devices, **Application options → Allow HF tuning below reported range** is an optional workaround for older SoapyRTLSDR modules that report an incorrect lower frequency limit. It is off by default. Enable it only when the receiver and its installed driver support the intended HF frequencies; for a V3, direct sampling must also be configured as required by its driver. The option does not enable an upconverter or direct sampling, and tuning success does not guarantee accurate reception. Verify reception at a known frequency.

**File → Reset all settings…** resets application and saved device settings and restarts Quadrawave. Bookmarks and band plans are kept unless their respective deletion boxes are checked. Active reception and recordings stop; recorded files, exported backups, and any manually installed device-setting policy file are not deleted. Export settings, bookmarks, or band plans first if you need a backup.

## Tune and listen

1. Enter a receive frequency in Hz and select **Tune**, or select a band from the dropdown above the spectrum. The adjacent **Edit bands…** button opens the band-plan editor.
2. Select AM, ECSS, CW, SSB, NFM, or WFM in the demodulation panel. Set any mode-specific options, including sideband, filter width, squelch, or FM audio as appropriate.
3. Select an audio output and set the AF volume. Select **Start demodulation**; use **Stop demodulation** to stop listening while leaving IQ acquisition active.

**DSP AGC** adjusts the demodulated audio independently of hardware gain and AF volume. Select Off, Fast, Middle, or Slow; Middle uses approximately 10 ms gain-reduction and 350 ms gain-recovery time constants. The AGC setting can also be saved with a bookmark.

AGC values were renumbered when Middle was added. Settings and bookmarks saved with Slow in version 0.2.1 or earlier are interpreted as Middle; review and reselect Slow where needed. Settings or bookmarks using the intermediate development build's Middle value are interpreted as Slow. The same applies when importing older exports.

The **+** and **−** buttons step within the active band. The up/down keys can also step the frequency. Scrolling over a digit in the frequency display changes that digit. Frequency limits and available settings depend on the attached receiver.

For CW, the displayed receive frequency is the signal's carrier frequency. The sidetone is adjustable from 500 to 1,000 Hz (default 800 Hz), and the receive bandwidth from 100 to 1,000 Hz (default 500 Hz). Changing the sidetone does not change the receive frequency.

**IQ frequency offset** can be set to Off, Auto, or Fixed to help keep the desired passband away from a receiver's DC artifact. The fixed value is receive frequency minus IQ center frequency. Use **Apply IQ frequency offset** to apply the selected policy to the current frequency; with offset Off, **Clear frequency offset** centers the IQ frequency on the receiver frequency. Fixed offsets are not required to keep the passband away from DC, so a small offset may leave a DC artifact inside the passband. Some combinations of sample rate, filter bandwidth, and offset cannot fit in the usable IQ band and will be rejected.

The IQ input display shows RMS over the sampled bandwidth and the peak absolute I or Q component, held for one second. Both use normalized amplitude 1 as 0 dBFS; complex RMS can exceed 0 dBFS. Device and driver scaling can vary, so these are not calibrated ADC measurements and do not prove whether the ADC has clipped.

## Spectrum and waterfall

- Set **FFT points**, **Window**, and **Zoom** above the spectrum. Select **Entire band** to view the active band when possible.
- Select **Center on receive frequency** to center the spectrum and waterfall on the receive frequency. If the current view would extend beyond the sampled IQ bandwidth, increase the zoom or change the IQ frequency offset. Select a zoom factor before centering from the entire-band view.
- Click the spectrum to tune, scroll over it to zoom around the pointer, and drag horizontally to pan. Drag a receive-passband edge to adjust the filter.
- Right-click the dB scale on the left side of the spectrum to set the minimum or maximum level, or reset the range to −120 to 0 dBFS/bin. The range is saved.
- The waterfall has its own palette, minimum and maximum dB levels, and rows-per-second controls. Use **View → Show waterfall** to hide or show it, and drag the divider between the spectrum and waterfall to resize them.
- Waterfall history uses up to 256 MiB as needed to fill the display. At very large FFT sizes and window heights, the memory limit can require stretching retained rows vertically; the time labels still show their actual ages.
- The S-meter initially displays uncalibrated dBFS, not an absolute antenna-input level. **View → Set S9 reference…** allows a relative reference from a known signal; device and tuning changes can clear it.

## Bookmarks and bands

Use **Bookmarks → Bookmark current reception…** to save the current frequency and demodulation settings. Bookmarks are grouped by category in the right-hand list. Categories are ordered by their lowest bookmark frequency, with empty categories last; entries within each category are ordered by frequency. Click an entry to recall it. Use **Edit selected bookmark…** or right-click an entry to edit or delete it; **Manage bookmarks…** provides category and entry management.

Visible bookmarked stations can also be selected from their labels on the spectrum. If several labels overlap, click the combined label to choose a station. The Bookmarks menu controls visibility of the list and spectrum labels. Bookmarks do not store hardware gain or the selected audio output.

Select a band from the band dropdown to tune to its target. **Edit bands…** manages band definitions, including their frequency limits and step settings. The dropdown is ordered by lower frequency.

## Record and play back

**Audio recording** saves demodulated audio. Select an existing directory and WAV or RF64, start demodulation, then select **Start recording** in the audio recording panel. Audio is 48 kHz, 16-bit PCM, mono or stereo according to the active mode. WAV is limited to approximately 4 GiB; RF64 supports larger files but requires a compatible player.

**SigMF recording** saves IQ independently of audio recording. Select a directory and an IQ format in the SigMF panel, then start recording while receiving IQ. CF32 is 32-bit float per component (`cf32_le`, 8 bytes per IQ pair); CI16 is signed 16-bit integer (`ci16_le`, 4 bytes per pair); CI8 is signed 8-bit integer (`ci8`, 2 bytes per pair). CF32 is the default. Integer formats scale normalized samples by 32768 or 128, round to the nearest integer, and clip out-of-range values; they lose precision compared with CF32. Non-finite samples cause integer recording to stop with an error. The selected format is saved and cannot be changed while a recording is active or finalizing. Some device changes and IQ-center retuning require recording to stop first. Recording errors and detected discontinuities are reported in the interface.

To play a recording, detach any physical receiver and select **File → Open SigMF recording…**. Choose its `.sigmf-meta` or `.sigmf-data` file; the matching pair must be in the same directory. Playback uses the recording's fixed IQ center and sample rate. The hardware IQ frequency offset policy is not applied during playback; tuning remains possible within the recorded IQ band. Use **File → Restart SigMF playback** to replay from the beginning, and **File → Detach SigMF recording** to close it. Playback supports single-channel `cf32_le`, `ci16_le`, and `ci8` recordings with one fixed-frequency capture; seeking and variable-speed playback are not supported.

## External control

Attach a receiver, then enable **Remote control → Enable Hamlib control (localhost)**. In a compatible client, select the Hamlib **NET rigctl** model (model 2), host `127.0.0.1`, and port `4532` by default. The port can be changed from the Remote control menu while the server is stopped. Quadrawave provides receive-only control and listens on localhost; it does not provide transmit control.

## Settings and troubleshooting

- **View → Font size** switches between Standard and Small UI text. The receive-frequency display and S-meter retain their sizes.
- **View → Diagnostics** shows IQ and audio status and counters. If reception is interrupted, inspect the diagnostics and try a different sample rate or audio output.
- Use **File → Export** or **File → Import** for settings, bookmarks, and band plans. Importing settings replaces the current settings and restarts Quadrawave. Bookmark and band-plan imports offer add or replace choices.
- Qt stores user preferences through QSettings. On Linux this normally places them under `~/.config`, or `$XDG_CONFIG_HOME` when set. The optional per-user device policy is `~/.config/Quadrawave/device-settings.json`, or the corresponding path under `$XDG_CONFIG_HOME`; it takes precedence over the distributed policy file.
- If audio is silent, check that demodulation is running, the desired output rather than Null is selected, AF volume is raised, and the PulseAudio-compatible service and libsamplerate are available.
- If a device is not found, verify that its SoapySDR module and driver are installed, that the driver supports the device, and that the user has permission to access it.
