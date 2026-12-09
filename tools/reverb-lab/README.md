# Reverb laboratory

Offline research for [issue #13](https://github.com/thegdyne/time-looper/issues/13). The standalone C++ target has no JUCE or plug-in dependency. It can run while the foundation PR is under review.

## Reproduce the experiment

From the repository root:

```sh
cmake -S tools/reverb-lab -B Builds/ReverbLab -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build Builds/ReverbLab
ctest --test-dir Builds/ReverbLab --output-on-failure
Builds/ReverbLab/reverb-render Builds/ReverbLab/listening
```

The renderer creates stereo 48 kHz PCM24 WAVs and CSV reports. Keep these generated files under the ignored build directory. A second render on the same build and machine should reproduce the WAV bytes. Wall-clock measurements vary between runs.

Use an original mono or stereo 48 kHz PCM16 or PCM24 studio file in place of the synthetic oscillator:

```sh
Builds/ReverbLab/reverb-render Builds/ReverbLab/studio "/path/to/dry.wav"
```

## What to listen to

- **Dry reference.** `oscillator-dry.wav` is a mono 220 Hz sine duplicated to stereo, with short end ramps. The source carries no reverb or stereo spread. `phrase-dry.wav` is an original dry pluck and percussion sequence. Both are used unchanged across their variants.
- **Compare the wet variants.** Start with the `*-matched.wav` files for sparse echoes, lush diffusion, the alternate lush projection, and a longer, brighter, more modulated experimental setting. Matching only attenuates the comparison copies to the quietest wet RMS over the entire clip, including the tail. The `*-wet.wav` and `*-mix.wav` files retain engine levels. The latter uses 35% wet. All static listening variants include 20 seconds after the dry source.
- **Listen through transitions.** `oscillator-freeze-texture.wav` takes one oscillator note through over 60 seconds of freeze, smear and tap modulation before release. `phrase-freeze-texture.wav` changes diffusion and modulation on held rhythmic material. `settings.csv` records every change with an exact sample offset.
- **Evaluate depth before picking a projection.** The two lush variants share the same feedback and input. Compare stereo placement, depth, motion, smoothness, resonance, transformation and mono playback. Record the file, output system and notes for each. Correlation and fold-down measurements help explain a difference heard during playback.

Study 02's dry 220 Hz input and positively received depth guided the lush variant. The original renderer and exact settings were unavailable in the issue material and local files checked. These files are new candidates for audition and do not reproduce Study 02 exactly. The numerical measurements cannot establish musical acceptance or hardware fidelity. [Study 02 listening feedback](https://github.com/thegdyne/time-looper/issues/10#issuecomment-7498999107)

## Engine and realtime boundary

Eight preallocated delays use the research lengths 1499, 1789, 1999, 2381, 2791, 3163, 3557 and 4001 samples at 48 kHz, scaled by host sample rate. Three layers of pairwise Givens rotations change scattering as Smear increases while keeping the feedback matrix orthogonal up to rounding. Time sets the undamped per-line RT60 gain. Damping is a blend with a one-pole low-pass. Feedback scales the decay gain. Each write applies a passive soft knee. Parameter changes move continuously toward targets without clearing the delay memory.

Freeze fades new wet injection to exactly zero, bypasses damping in the recirculating path and retains a feedback gain below unity. Smear continues to redistribute the existing energy. The loop is deliberately lossy and the output level can change with projection. A center and side projection observes the same state with two selectable side weightings. Modulation moves fractional **output** taps only, so interpolation loss and motion are kept outside feedback. This first candidate has no separate early-reflection stage.

The caller owns the clock and block scheduler. Each call consumes the supplied host samples, and a control event splits processing at its sample offset. The lab models no transport, tempo divisions, creative-rate interpolation or latency compensation. A future shared clock can drive the wet tick rate and modulation phase through this boundary, with host-rate dry retained outside any resampler. [Clock research](https://github.com/thegdyne/time-looper/issues/8) · [Reverb research](https://github.com/thegdyne/time-looper/issues/10)

Only `prepare` allocates delay memory. At 48 kHz the eight delay arrays hold 21,732 floats including modulation history, or about 85 KiB. Process uses fixed-count loops and stack storage, with no locks, allocations or file I/O. Target decay powers are computed at control events. The inner loop still uses sine and cosine for the rotation and must be profiled in the host. Call `setSettings` from the processing thread at an event boundary. A host wrapper must transfer UI control changes safely before calling it.

The isolated target disables fast-math and contraction on Clang/GCC and selects precise floating point on MSVC. Non-finite input and controls are scrubbed. The hot path explicitly flushes very small feedback and filter states. The engine rejects fast/finite-only math at compile time because those assumptions can erase finite-value guards. The main plug-in's compiler flags are unchanged. RealtimeSanitizer, host scheduling, low-power CPU load and underruns still need validation.

## Measurements

`metrics.csv` contains peak and RMS before comparison gain, uncentred stereo correlation, mono average power relative to mean stereo channel power, maximum adjacent-sample delta, onset above the threshold of 1e−6, and offline process timing. A sample delta is a diagnostic, since it can include legitimate transients. The `timing-lush-64/256/512` rows use an identical signal and settings. The worst full-block fraction compares an offline timing observation with its nominal buffer period and can include scheduler pre-emption.

`decay.csv` estimates RT60 by fitting the −5 to −35 dB portion of each integrated impulse response. The simple one-pole low, mid and high bands overlap and their energies need not sum to the broadband value. Echo occupancy is the fraction of samples above 1e−6 in either channel from 100 to 500 ms. It is useful for comparing these renders, alongside dedicated listening for perceived echo density. `freeze.csv` records one-second RMS and peak from the oscillator texture.

### Intel Mac baseline

The Release build passed both CTest tests. AddressSanitizer and UndefinedBehaviorSanitizer passed the same tests. Two complete renders reproduced all 32 WAVs byte-for-byte on this machine.

| Wet impulse | Broadband RT60 | Echo occupancy | Stereo correlation | Mono fold-down |
| --- | ---: | ---: | ---: | ---: |
| Sparse | 0.77 s | 40% | 0.53 | −1.17 dB |
| Lush, signed | 2.65 s | 96% | 0.18 | −2.31 dB |
| Lush, positive | 2.66 s | 96% | 0.55 | −1.10 dB |
| Experimental | 4.89 s | 97% | 0.00 | −3.00 dB |

Wet impulse onset was at sample 1499, about 31.2 ms. The synthetic freeze regression retained 93.5% of its first comparison window's output energy in the last window after repeated changes to Smear, with identical output whether the frozen engine received silence or full-scale input. The oscillator texture peaked at 0.131 full scale. The same eight-second lush render used about 68–69 ms of offline processing at 64, 256 and 512 samples. These timings exclude audio I/O and do not measure DAW load or underruns.

## Studio capture and listening handoff

In Ableton, use the UMC1820 at 48 kHz, record 24-bit dry audio at the established studio gain and start with a 64-sample buffer. Use the existing gain calibration and aim for peaks around −18 to −12 dBFS where practical. Disable source effects, normalization and duplicate direct monitoring. Keep hardware sends disconnected from the captured return. Record the raw A3 sine and complex oscillator, short LPG plucks and a sequence, Minilogue chords, sustained Sirin bass and dry TR-8S transients. Export each dry source at 48 kHz and rerender it locally with the command above. Retain dry files outside Git and log instrument, gain, settings, buffer size and listening notes.

Compare the matched wet files, dry references, and fixed dry/wet ratios. Replay the same input after switching host buffers to 256 and 512 when a playable harness is available, checking CPU and underruns separately from the offline report. The dedicated local VST3 harness belongs after the foundation is available on main. Give that harness a distinct test identity and keep it out of existing Live Sets. No physical pedal capture is required.
