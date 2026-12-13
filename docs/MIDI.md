# MIDI: user notes

How to play Time Looper from a MIDI controller, and the routing that has been checked to work in each host. Behaviour is specified in [BEHAVIOUR.md](BEHAVIOUR.md) "MIDI control".

## The default CC map

Time Looper listens to MIDI CC on all 16 channels. Every control has a default CC, listed in [`midi/midi-map.json`](../midi/midi-map.json). Where the reference pedal publishes a CC, the map uses it, so a controller set up for the pedal works straight away. A Faderfox UC4 can be programmed from the same file with `uc4ctl` (thegdyne/uc4-sysex-editor).

How a CC moves each kind of control:

| Kind | Reaction |
|---|---|
| continuous (knobs) | 0-127 across the full range |
| toggle (on/off) | Flips on each press: a value crossing from below 64 to 64 or above. The release is ignored. Use momentary buttons (127 on press, 0 on release); a toggle-mode button flips it only every second press |
| Overdub (CC106) | On while held: 64 or more is on, below 64 is off. Use a momentary button: hold to overdub |
| trigger (Reset Knobs) | Fires on 64 or more; the release is ignored |
| Reset All (CC118, assigned) | Hold for about a second (64 or more, held): every control goes back to its default, except Output Gain and Input Trim; MIDI mappings and the loop and wet audio stay. Let go sooner and nothing happens, so a tap never resets. Use a momentary button |
| choice, pedal 3-way switches (Wet Mode CC21, Routing CC22, Loop Mode CC23, Spread On CC32) | The pedal's values: 0-1 first position, 2 middle, 3 and up last. A button press (127 after 0) steps to the next position and wraps. Put these on buttons, not encoders |
| Clock (CC18) | The MIDI manual's ranges (p. 8): 2k 0-4, 3k 5-15, 4k 16-28, 6k 29-40, 8k 41-53, 12k 54-69, 16k 70-83, 24k 84-95, 32k 96-109, 48k 110-121, 64k 122-127; the 11 steps with Smooth off, a continuous sweep with Smooth on |
| Ramp Shape (CC25) | The MIDI manual's ranges: Triangle 0-14, Square 15-54, Sine 55-80, Random 81-126, Smooth Random 127, morphing between them |
| choice, others (the tuning build's Rev Algo and Type) | 0-127 split evenly between the positions |

Only CC messages are used; notes do nothing.

**MIDI learn** overrides the default for one control: right-click it, choose MIDI Learn, move a control on your hardware. The learned CC is then taken over on its channel: it no longer moves the control it was the default for on that channel (on other channels it still does). Learned mappings are saved with the project. The right-click menu shows a control's default CC. Forgetting a control's mapping, or "Forget all learned mappings", gives the defaults back.

Your host's own controller mapping and automation always work too, since every control is a host parameter.

## Bitwig (Linux, Fedora, tested 2026-12-12)

The tested chain was a Faderfox UC4 through a Hapax and a MOTU M6.

1. Plug the UC4 into the Hapax USB host port.
2. On the Hapax: Settings > MIDI THRU > HOST > MIDI A = ON.
3. Connect Hapax MIDI A to the MOTU M6 MIDI IN.
4. Set every Hapax track's INPUT PORT to `--`, then save the settings.
5. In Bitwig Settings > Controllers, add a Generic controller on `M6 MIDI 1`. Set Remote Controls CC 1-8 all to -1, otherwise Bitwig takes those CCs.

**Host mapping works and is the reliable path today:** on the device, right-click a parameter > Map to Controller or Key, then move the hardware control.

**Test MIDI on instrument tracks only.** Use an instrument track with input `M6 MIDI 1` (or All ins) and monitor On; in the track's input, channel 16, then Same. Audio tracks in Bitwig get no MIDI, so a test there shows nothing.

**To loop another track and also give Time Looper MIDI:** on that instrument track, put an Audio Receiver first in the chain (source: the audio track you want, Pre), then Time Looper.

**"Hung while processing audio"** means the plug-in's audio thread stalled and Bitwig killed the plug-in host. Check Bitwig's `engine.log` for what it reported.

**Hang, fixed 2026-12-12:** the minimal repro was Time Looper alone on an instrument track straight after Polymer, with no Audio Receiver, no learned mappings and no modulators. UC4 encoder 1 (CC 14) moved Time, then Bitwig reported the plug-in "hung while processing audio" and killed it. The plugin applied CCs on the message thread, and JUCE's VST3 wrapper called Bitwig's edit methods while holding the parameter's listener lock; the audio thread then waited for that lock while Bitwig waited for the audio thread. The fix applies CCs on the audio thread inside the process call, with no gestures, so they reach Bitwig through that call's output parameter changes. Moving Time with the mouse in Bitwig never hung. Tested on hardware at 20:08: on an instrument track, window open and closed, every encoder, fader and green button followed the UC4 with no hang and knobs moved smoothly.

**Not retested:** on 2026-12-12 MIDI learn received no CCs in Bitwig, in VST3 or CLAP. The default map does receive CCs (CC 14 moved Time), so retest learn on an instrument track as above.

## Logic (macOS)

Time Looper's AU is a MIDI-controlled effect (`aumf`). Logic works with v1-prototype built by `scripts/build-local.sh`:

1. Make a Software Instrument track.
2. In its instrument slot, choose AU MIDI-controlled Effects, then Time Looper.
3. Feed it audio through the Side Chain menu.

MIDI learn worked in Logic.

**Still to check:** whether mappings persist after saving and reopening the project.
