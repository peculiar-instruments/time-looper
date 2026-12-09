# Direction for v1

2026-12-08. One short read that replaces four earlier proposals (#11, #12, #16, #18). It records what `thegdyne` and `stevebriggs-tech` have agreed, in plain words. The detail sits in [BEHAVIOUR.md](BEHAVIOUR.md) as a reference to look things up in, not something to review line by line.

## What v1 is

- **A plugin that behaves like the reference pedal.** Match it first; our own ideas come after v1. A v1 item passes when it does what the pedal's manual describes, judged by ear. It does not need to beat the pedal.
- **It runs on its own free-running clock**, like a standalone pedal. No host tempo sync in v1. This also suits drone patches where there is no clock at all.
- **Zero added latency.** The plugin reports 0 samples in every mode, the dry signal is never delayed, and it is light enough for small buffers (64 samples). A test checks the latency.
- **Playable from a hardware MIDI controller**, through built-in MIDI learn and a default CC map, so it isn't a nightmare to play with a mouse.
- **macOS VST3 and AU**, as in [SPEC.md](SPEC.md).

## How it is built

### The central clock is a sample-rate clock

The pedal's Clock knob is not a tempo. It is the sample rate that the whole effect runs at (manual pp. 18-19; MIDI manual p. 8 lists 11 steps, 2 to 64 kHz, in octaves and fifths). Halving it halves the speed of everything: loops play an octave lower and last twice as long, delay and reverb times double, and the sound gets grittier, all at once.

So our central clock is a **tick generator**. The Clock knob sets how many times per second the capsule's DSP runs (a "tick"). Every buffer, delay time, loop length and slice size is counted in ticks. Turn Clock down and everything slows, drops in pitch and gets rougher together, with no extra code per feature, and nothing can drift because nothing has its own time base.

Sound enters and leaves this tick domain through **sample-and-hold, with no anti-alias or smoothing filter**. The missing filter is deliberate: it gives the metallic, aliased crunch at low Clock that defines the pedal's sound (see "Why we are confident" below). A filtered, "clean" resampler would sound like a dull reverb, which is exactly what our early renders got wrong.

This is still the lightest design. A tick is one step of a phase counter, the DSP runs once per tick instead of once per host sample, and so the cost **falls** as Clock goes down. At the top step it costs about the same as running at the host rate. Because ticks are counted against the host sample counter with a fractional phase, it works the same at 44.1, 48 or 96 kHz host rates (spec rule 4).

**Two time bases, one clock.** The engine counts host samples; the capsule counts ticks derived from them. Ramping runs on host samples, because ramping moves Clock and can't run inside the thing it moves. Everything else in the capsule runs on ticks.

Clock don'ts, because these caused drift bugs in an earlier project:

- No part keeps its own divider, counter or free-running LFO. Ask the clock.
- No part does its own tempo or time maths. The clock does it once.
- No timers, extra threads or allocation in the audio path.

**Zero latency still holds.** The dry signal never enters the tick domain, so it is never delayed and the plugin reports 0 samples. The wet signal waits at most one tick, half a millisecond at the lowest Clock step, which is what the pedal does too.

### Engine and capsule

```
HOST audio in --+------------------ dry (never delayed) ------------------+
                |                                                         |
ENGINE          v                                                         |
  host sample counter --> CENTRAL CLOCK (tick generator; rate set by capsule)
                |              | ticks                                    |
                v              v                                          |
          [hold in] ===== TICK DOMAIN ===== [hold out]   no filters:      |
                |                               ^        aliasing and     |
CAPSULE         v                               |        images are the   |
  +------- always-recording loop buffer (fixed ticks, ~32 s at lowest Clock) sound
  |  Loop channel: Env / Tape / Stretch, overdub, fade, no dub, freeze    |
  |  Wet channel:  Reverb (multi-tap + smear) / Delay / Slip, freeze      |
  |  Routing: wet on input, on loop, or both                              |
  +-----------------------------> spread, tone, level balance, MIX <------+
ENGINE: params, state, presets, ramp generator, GUI shell, tests --> HOST out
```

**Engine** (shared, reusable by later capsules): host audio in and out and the dry path, the host sample counter, the tick generator with sample-and-hold in and out, the preallocated memory pool, parameters, state and presets, the ramp generator, the GUI shell and the tests. A later bitcrusher or sampler capsule could reuse the tick domain as it is.

**Capsule** (this pedal): the Clock step table (the 11 steps, plus Smooth), and everything inside the tick domain: the always-recording loop buffer, the three loop modes, the three wet modes, freeze, routing, overdub, fade and no dub, spread, tone, level balance, mix, plus its control table and layout.

In v1 the split is just a clean folder boundary, `source/engine/` and `source/capsules/time-looper/`, not a framework. The central clock plus capsule pattern is already proven in `thegdyne`'s earlier noise-engine project, where it made each sound module much smaller and cut mistakes.

**Main blocks**, in build order:

1. Central clock (tick generator, sample-and-hold in and out)
2. Shared audio memory: preallocated delay, reverb and loop buffers, addressed in ticks
3. Wet channel: Delay, then Reverb, then Slip, then Freeze
4. Loop channel: always-listening micro-looper with Tape, then Stretch and Env
5. Ramping (a slow modulator on Clock and Mix in v1, on host samples, with the Sweep switch: knob setting is the top or the bottom of the bounce)
6. Routing, mix and stereo
7. Parameters, state and presets
8. WebView GUI

Start with the lightest design for each block (for example granular Stretch first) and add weight only when listening shows it is needed.

### MIDI control (an engine feature)

MIDI control lives in the engine, so every capsule gets it for free. Three parts:

- **MIDI learn.** Right-click any control (or switch on learn mode), move a knob on your controller, done. One control is armed at a time; the first CC that arrives wins; Escape or a second right-click cancels; learning again replaces the old mapping; "unlearn" and "clear all" remove mappings. One CC may drive several controls. Mappings are saved with the project.
- **A default CC map per capsule.** This capsule's map follows the pedal's published CC numbers (MIDI manual pp. 3-8), so a controller set up for the pedal works straight away. Learned mappings override it.
- **Pickup (soft takeover).** After loading a project or preset, a mapped control ignores the hardware knob until the knob passes the control's current value, so nothing jumps.

How it stays realtime-safe and host-friendly: CCs arrive on the audio thread and are looked up in a fixed 16 x 128 table (no allocation, no locks). The latest value per CC goes into a lock-free queue, and the message thread applies it as a normal host parameter change (with begin and end of a gesture), so host automation, undo and the GUI all see the same values. Learn works the same way: the audio thread only reports "CC n arrived", the message thread makes the mapping.

Receiving MIDI in an AU normally means the type `aumf` (a "MIDI-controlled effect"), where today the plugin is `aufx` (#7). **The AU type stays `aufx` for now.** The switch is decided during the MIDI learn work, after testing both types in Logic and Live, because `aumf` can make Logic routing clunkier than a normal effect insert. Nothing is released yet, so switching later costs nothing; the identity must be settled before the first release. (VST3 is not affected.)

**Getting MIDI to it in Logic is not automatic with `aumf`.** Logic often expects a MIDI-controlled effect in an instrument track's instrument slot, with the audio fed in through the side chain menu ([example](https://u-he.com/support/faq/how-to/midi-effects-logic/)), rather than MIDI simply arriving at a normal audio effect insert. So before the AU identity freezes, test in Logic: the plugin as a normal insert on an audio track (audio must work, with or without MIDI), each way of getting MIDI to it, and that mappings persist. In Live, test MIDI routing to the VST3 and automation of mapped controls. Write the working routing for each host into the user notes. Host automation and the host's own controller mapping (rule 11) work in every case, so learn is an extra, not the only route to hardware.

This is the same design as `thegdyne`'s noise-engine MIDI learn (arm, first CC wins, replace, pickup), which has worked well there.

**Every setting must survive save and reload.** A test sets every parameter to a non-default value, learns a MIDI mapping, saves state, loads it into a fresh instance and checks every value and mapping came back. In the earlier project, settings that didn't save were the most common bug, so this catches them before anyone has to.

## Why we are confident we can hit the sound

The goal is that tweaking this plugin feels like tweaking the real pedal, for example with a modular synth feeding it. We measured public demo recordings of the pedal (the maker's own video manual and a long user demo; private listening copies only, nothing committed here). Three things give us confidence.

**1. The signature sound is measurable, and it matches the design above.** With Clock turned down, the spectrum fills with evenly spaced image tones separated by deep notches, reaching up to about 15 kHz. That is the textbook fingerprint of sample-and-hold output at a low rate with no smoothing filter: the notches sit at whole multiples of the internal rate. In one delay demo the notch spacing is 3.91 kHz, then exactly half, 1.95 kHz, after a Clock step down. Other demos show 2.93 kHz. Those are the manual's 4, 2 and 3 kHz steps, all scaled by the same 0.977 (which suggests a real top rate nearer 62.5 kHz than 64). As loops are overdubbed at low Clock, the image tones are recorded in and pile up, exactly as a tick-domain loop buffer would. A user demo also confirms the loop holds about 30 seconds at the lowest Clock, matching a fixed 64,000-tick buffer (32 s at 2 kHz).

**2. Every control maps to one block.** Nothing in the pedal needs machinery we haven't planned for:

| Control | Block | How it works |
|---|---|---|
| Clock (and Smooth) | Central clock | Sets tick rate from the 11-step table, or continuously with Smooth |
| Mix | Output mix | Dry vs effect, dry path untouched |
| Wet Time / Modify: Reverb | Wet channel | Multi-tap cluster in ticks; Time = size and decay; Modify = smear from separate taps (min) to a wash (max) |
| Wet Time / Modify: Delay | Wet channel | Tick-domain delay line; Time crossfades (no pitch bend); Modify = feedback, max = infinite |
| Wet Time / Modify: Slip | Wet channel | Continuous capture with a second read head; Time = sample size; Modify = speed in semitone steps, forward or reverse |
| Wet freeze | Wet channel | Holds the current buffer; knobs still act on it |
| Loop on / overdub | Loop channel | Always-recording tick buffer; engaging plays what just happened |
| Loop Length / Modify: Tape | Loop channel | Length = play window; Modify = 0.5x/1x/2x/4x, forward or reverse |
| Loop Length / Modify: Stretch | Loop channel | Grains through the buffer; Length = slice size; Modify = rate and direction, noon = frozen |
| Loop Length / Modify: Env | Loop channel | Input detector repeats the current slice while you play |
| Routing switch | Routing | Wet on input, loop, or both |
| Spread, tone, width, level balance, fade, no dub, direct micro-loop, trails, dry kill | Routing, mix and stereo | Small per-mode switches, see [BEHAVIOUR.md](BEHAVIOUR.md) |

**3. We check it against the real thing, control by control.** For each row above we keep a short private reference clip of the pedal doing that move (for example "delay, Clock stepped down", "tape at 2x with low Clock", "reverb Modify swept from wash to taps"). We render the same move through our DSP with the offline render tool and compare by ear and with the same measurements: image-tone spacing, bandwidth edge, stereo width, repeat period. A row is done when `thegdyne` and `stevebriggs-tech` both hear it as the same character. The checklist lives in [BEHAVIOUR.md](BEHAVIOUR.md).

**Honest unknowns, settled by ear:**

- The exact top internal rate (62.5 or 64 kHz) and whether the top step has any gentle filtering. Both are one constant each.
- The reverb's tap pattern. Demos show a recurring 55 to 80 ms short repeat that is probably its tap spacing; we tune the taps against the reverb clips.
- How much grain and click the loop and stretch boundaries should keep. The pedal's own demos show audible loop-boundary clicks and "zipper" noise when Time moves, so we should not over-polish.

## Deliberately later

- **Loop length follows wet Time** (the pedal's internal sync). Required, and the first thing delivered after v1.
- Host tempo sync and bar-locked looping, on the same clock (milestone 6).
- Classic mode.
- Ramping on Time, Modify and Length.
- Reverb lab, extra reverb controls, surround (#10, #13).
- The capsule loader (one plugin that loads different capsules from presets) and a second capsule.
- Bitwig on Linux / CLAP (#3), the install script (#9), the effects quality method (#19).

New ideas go on this list unless both of us agree in a PR that the pedal needs them.

## Next coding steps

1. **Knob fix on #14:** standard knob behaviour (vertical drag, up = more, keeps going outside the knob, fine drag with a modifier, double-click to reset). Then milestone 1 can land.
2. **The central clock**, as the first piece of milestone 2, with the latency and save-and-reload tests running on it.
