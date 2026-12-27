<!-- SPDX-FileCopyrightText: 2026 Mitsuyasu Ichimura (JG8NID) <mitsu@jg8nid.tech>
     SPDX-License-Identifier: GPL-3.0-or-later -->

# Using Quadrawave

This guide describes the English interface. The **Language** menu also offers Japanese, German, French, and the system default; changing languages restarts the application.

## Connect a receiver

1. Install a compatible SoapySDR driver and connect the receiver.
2. Start Quadrawave and open **File → Device settings…**, or press **Ctrl+D**. Repeating either action brings the existing settings window to the front; close it with its window close button.
3. Select **Scan**, choose the receiver, and select **Attach**.
4. Choose the sample rate and other device settings exposed by the driver. Changes are applied automatically and read back from the device.
5. Close the settings window if desired. Closing the window does not detach the receiver; use **Detach** in the window to disconnect it.

Device settings and the receive frequency are saved for identifiable receivers. A uniquely identified receiver that was still attached when Quadrawave closed can be reattached automatically at the next start. Demodulation starts manually by default. To start it automatically after a physical receiver is attached, enable **File → Automatically start demodulation when receiver is attached**. Audio may start immediately; the saved mode and settings are used. Automatic start is skipped if receiver settings could not be restored, and does not apply to SigMF playback. Recording is never started automatically. When hardware automatic gain is switched off, Quadrawave restores the saved manual gain where available.

For RTL-SDR devices, **Application options → Allow HF tuning below reported range** is an optional workaround for older SoapyRTLSDR modules that report an incorrect lower frequency limit. It is off by default. Enable it only when the receiver and its installed driver support the intended HF frequencies; for a V3, direct sampling must also be configured as required by its driver. The option does not enable an upconverter or direct sampling, and tuning success does not guarantee accurate reception. Verify reception at a known frequency.

For compatible RTL-SDR receivers using SoapyRTLSDR, **Application options → Automatic direct sampling (SoapyRTLSDR)** is an optional convenience setting, off by default. With it enabled, Quadrawave selects the configured I or Q direct-sampling input below the receive-frequency threshold and normal sampling at or above it. Select the input connected to the receiver's HF path using **Automatic direct sampling input**; the default is Q, as used by RTL-SDR Blog V3. Confirm the wiring for other receivers; V4 and V4Lc use an upconverter and do not need this setting. The threshold defaults to 24 MHz and can be changed in **Direct sampling switch frequency**. Automatic switching also permits HF tuning below the reported range. The manual direct-sampling control is disabled while automatic switching is enabled. Settings are saved per identifiable receiver. A switch restarts IQ acquisition, so stop IQ recording before changing the switch settings or tuning across the boundary. IQ offsets are planned within the applicable tuner range. Direct sampling can show aliased signals; automatic switching does not remove them.

**File → Reset all settings…** resets application and saved device settings and restarts Quadrawave. Bookmarks and band plans are kept unless their respective deletion boxes are checked. Active reception and recordings stop; recorded files, exported backups are not deleted. Export settings, bookmarks, or band plans first if you need a backup.

## Tune and listen

1. Enter a receive frequency in Hz and select **Tune**, or select a band from the dropdown above the spectrum. The adjacent **Edit bands…** button opens the band-plan editor.
2. Select AM, ECSS, CW, SSB, NFM, or WFM in the demodulation panel. Set any mode-specific options, including sideband, filter width, squelch, or FM audio as appropriate.
3. Select an audio output and set the AF volume. Select **Start demodulation**; use **Stop demodulation** to stop listening while leaving IQ acquisition active.

**DSP AGC** adjusts audio gain independently of hardware gain and AF volume. In AM and ECSS, Fast, Middle and Slow use the detected carrier level rather than the audio level, so changes in program loudness do not drive the gain. AM retains its existing envelope normalization when DSP AGC is Off; ECSS bypasses the extra carrier-controlled gain when Off. In ECSS the carrier-based gain is held during carrier loss or PLL holdover; a gain limit prevents unbounded amplification. Other modes retain audio-level AGC. Select Off, Fast, Middle, or Slow; Middle uses approximately 10 ms gain-reduction and 350 ms gain-recovery smoothing, in addition to the carrier detector's smoothing in AM and ECSS. The AGC setting can also be saved with a bookmark.

AGC values were renumbered when Middle was added. Settings and bookmarks saved with Slow in version 0.2.1 or earlier are interpreted as Middle; review and reselect Slow where needed. Settings or bookmarks using the intermediate development build's Middle value are interpreted as Slow. The same applies when importing older exports.

The **+** and **−** buttons step within the active band. The up/down keys can also step the frequency. Scrolling over a digit in the frequency display changes that digit. Frequency limits and available settings depend on the attached receiver.

For CW, the displayed receive frequency is the signal's carrier frequency. The sidetone is adjustable from 500 to 1,000 Hz (default 800 Hz), and the receive bandwidth from 100 to 1,000 Hz (default 500 Hz). Changing the sidetone does not change the receive frequency.

**IQ frequency offset** can be set to Off, Auto, or Fixed to help keep the desired passband away from a receiver's DC artifact. The fixed value is receive frequency minus IQ center frequency. Use **Apply IQ frequency offset** to apply the selected policy to the current frequency; with offset Off, **Clear frequency offset** centers the IQ frequency on the receiver frequency. Fixed offsets are not required to keep the passband away from DC, so a small offset may leave a DC artifact inside the passband. Some combinations of sample rate, filter bandwidth, and offset cannot fit in the usable IQ band and will be rejected.

The IQ input display shows RMS over the sampled bandwidth and the peak absolute I or Q component, held for one second. Both use normalized amplitude 1 as 0 dBFS; complex RMS can exceed 0 dBFS. Device and driver scaling can vary, so these are not calibrated ADC measurements and do not prove whether the ADC has clipped.

Use **File → AF filter settings…** to enable an additional two-pole high-pass and low-pass AF filter and set their cutoff frequencies with the sliders or the numeric fields. The sliders use a logarithmic frequency scale, and the numeric fields allow exact entry in hertz. Settings are saved independently for each demodulation mode. The additional filter is off by default in every mode, including NFM and WFM; existing demodulation filters still apply. The filter follows carrier-controlled gain in AM and ECSS and precedes audio-level AGC in the other modes; it affects both playback and audio recording. The demodulated-signal FFT shows the signal before this additional AF filter and before carrier-controlled gain. Filter changes are crossfaded. For digital data reception, consider leaving the additional filter off and verify the full audio path with the decoder.

## Spectrum and waterfall

- Set **FFT points**, **Window**, and **Zoom** above the spectrum. Select **Entire band** to view the active band when possible.
- Select **Center on receive frequency** to center the spectrum and waterfall on the receive frequency. If the current view would extend beyond the sampled IQ bandwidth, increase the zoom or change the IQ frequency offset. Select a zoom factor before centering from the entire-band view.
- Click the spectrum to tune, scroll over it to zoom around the pointer, and drag horizontally to pan. Drag a receive-passband edge to adjust the filter.
- Right-click the dB scale on the left side of the spectrum to set the minimum or maximum level, or reset the range to −120 to 0 dBFS/bin. The range is saved.
- The waterfall has its own palette, minimum and maximum dB levels, and rows-per-second controls. Use **View → Show waterfall** to hide or show it, and drag the divider between the spectrum and waterfall to resize them.
- Waterfall history uses up to 256 MiB as needed to fill the display. At very large FFT sizes and window heights, the memory limit can require stretching retained rows vertically; the time labels still show their actual ages.
- The S-meter initially displays uncalibrated dBFS, not an absolute antenna-input level. **View → Set S9 reference…** allows a relative reference from a known signal; device and tuning changes can clear it.

**Demodulated signal spectrum** in the right pane shows the pre-audio-processing demodulated signal. Expand or collapse it with its heading; the open state is saved, and smaller screens start collapsed by default. In AM the plot shows the envelope, in FM the discriminator output, and in ECSS, SSB and CW the corresponding detected signal. NFM is observed before squelch, so it remains visible when audio is muted. When the AF filter is enabled, its steady-state response is overlaid in non-WFM modes; the right-hand scale shows filter gain in dB, independently of the spectrum scale. The response is hidden when the filter is off or in WFM. The vertical spectrum scale defaults to −120 to 0 dB relative FFT-bin level. Right-click its dB axis to set the upper or lower limit or reset the range; values outside the range are clipped at the display edge. These are not calibrated RF or audio levels. The display uses a Hann window without temporal averaging. **Remove DC** subtracts the mean from each displayed FFT frame only; it does not alter reception or recordings. AM and ECSS use half the RF bandwidth as the upper display frequency; NFM uses 4 kHz. For WFM choose 16, 24, 60 or 100 kHz; the actual display is limited by the observation sample rate. A visible 57 kHz component does not imply that RDS decoding is implemented.

## Bookmarks and bands

Use **Bookmarks → Bookmark current reception…** to save the current frequency and demodulation settings. Open the independent list with **Bookmarks → Show bookmark list** or **Ctrl+B**. You can keep it open while operating the main window. Bookmarks are grouped by category in the list. Categories are ordered by their lowest bookmark frequency, with empty categories last; entries within each category are ordered by frequency. Click an entry to recall it. Use **Edit selected bookmark…** or right-click an entry to edit or delete it; **Manage bookmarks…** provides category and entry management. The editor offers the same mode-specific RF bandwidth presets as the receiver controls and preserves existing supported custom values. CW sidetone can be selected or entered from 500 to 1000 Hz.

Visible bookmarked stations can also be selected from their labels on the spectrum. If several labels overlap, click the combined label to choose a station. The Bookmarks menu opens the list and controls visibility of spectrum labels. Bookmarks do not store hardware gain or the selected audio output.

Select a band from the band dropdown to tune to its target. **Edit bands…** manages band definitions, including their frequency limits and step settings. The dropdown is ordered by lower frequency.

## Record and play back

**Audio recording** saves the demodulated audio after the optional AF filter, DSP AGC and Quadrawave AF volume. Muting Quadrawave also mutes the recording; operating-system and speaker volume do not affect it. Use **Recording details…** beneath the waterfall to select an existing directory and WAV or RF64, start demodulation, then select **Start recording** in the audio recording controls. Audio is 48 kHz, 16-bit PCM, mono or stereo according to the active mode. WAV is limited to approximately 4 GiB; RF64 supports larger files but requires a compatible player.

**SigMF (IQ) recording** saves IQ independently of audio recording. Select a directory and an IQ format in **Recording details…** beneath the waterfall, then start recording while receiving IQ. CF32 is 32-bit float per component (`cf32_le`, 8 bytes per IQ pair); CI16 is signed 16-bit integer (`ci16_le`, 4 bytes per pair); CI8 is signed 8-bit integer (`ci8`, 2 bytes per pair). CF32 is the default. Integer formats scale normalized samples by 32768 or 128, round to the nearest integer, and clip out-of-range values; they lose precision compared with CF32. Non-finite samples cause integer recording to stop with an error. The selected format is saved and cannot be changed while a recording is active or finalizing. Some device changes and IQ-center retuning require recording to stop first. Recording errors and detected discontinuities trigger a notification; the corresponding recording details window retains the error. Closing a details window does not stop recording. Each window shows the start time, directory, file name, size, elapsed time and format during recording; directory and format cannot be changed while recording starts, runs or finishes.

Some older SoapyRTLSDR modules report incorrect timestamps at receive-buffer boundaries. When Quadrawave detects the matching pattern, it applies a compatibility correction and shows a warning in IQ recording details. The warning is also saved in the SigMF description. Driver-reported overflows and other timestamp discontinuities still stop recording, but a real loss matching the known timestamp pattern cannot be distinguished from the driver bug using timestamps alone.

To play a recording, select **File → Open SigMF recording…**, even when a physical receiver is attached. Choose its `.sigmf-meta` or `.sigmf-data` file; the matching pair must be in the same directory. Once the file is validated, an attached physical receiver is detached and its IQ stream stops. Stop IQ and audio recordings before switching. Cancelling the file dialog or selecting an invalid file leaves the receiver running. During playback or after detaching the SigMF recording, use **File → Resume receiver** to reconnect the previously attached, uniquely identifiable receiver; it is never reattached automatically. If no receiver was attached before playback or it cannot be uniquely identified, detach the SigMF recording and select a receiver manually. The automatic-demodulation preference also applies when resuming the receiver. Playback uses the recording's fixed IQ center and sample rate. The hardware IQ frequency offset policy is not applied during playback; tuning remains possible within the recorded IQ band. Use **File → Restart SigMF playback** to replay from the beginning, and **File → Detach SigMF recording** to close it. Playback supports single-channel `cf32_le`, `ci16_le`, and `ci8` recordings with one fixed-frequency capture; seeking and variable-speed playback are not supported.

## External control

Attach a receiver, then enable **Remote control → Enable Hamlib control (localhost)**. In a compatible client, select the Hamlib **NET rigctl** model (model 2), host `127.0.0.1`, and port `4532` by default. The port can be changed from the Remote control menu while the server is stopped. Quadrawave provides receive-only control and listens on localhost; it does not provide transmit control.

## Settings and troubleshooting

- **View → Font size** switches between Standard and Small UI text. The receive-frequency display and S-meter retain their sizes.
- **View → Diagnostics…** opens a separate window with IQ and audio status and counters. It can remain open while you operate the receiver, and closing it does not stop reception. If reception is interrupted, inspect the diagnostics and try a different sample rate or audio output.
- Use **File → Export** or **File → Import** for settings, bookmarks, and band plans. Importing settings replaces the current settings and restarts Quadrawave. Bookmark and band-plan imports offer add or replace choices.
- RF gain and RTL-SDR digital AGC can be adjusted during IQ recording; changes affect the recorded signal level and are not logged in the SigMF metadata. Unverified device-specific settings and changes that require an IQ stream restart remain unavailable while recording.
- Qt stores user preferences through QSettings. On Linux this normally places them under `~/.config`, or `$XDG_CONFIG_HOME` when set.
- If audio is silent, check that demodulation is running, the desired output rather than Null is selected, AF volume is raised, and the PulseAudio-compatible service and libsamplerate are available.
- If a device is not found, verify that its SoapySDR module and driver are installed, that the driver supports the device, and that the user has permission to access it.
