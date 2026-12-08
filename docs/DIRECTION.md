# Direction for v1

2026-12-08. One short read that replaces four earlier proposals (#11, #12, #16, #18). It records what `thegdyne` and `stevebriggs-tech` have agreed, in plain words. The detail sits in [BEHAVIOUR.md](BEHAVIOUR.md) as a reference to look things up in, not something to review line by line.

## What v1 is

- **A plugin that behaves like the reference pedal.** Match it first; our own ideas come after v1. A v1 item passes when it does what the pedal's manual describes, judged by ear. It does not need to beat the pedal.
- **It runs on its own free-running clock**, like a standalone pedal. No host tempo sync in v1. This also suits drone patches where there is no clock at all.
- **Zero added latency.** The plugin reports 0 samples in every mode, the dry signal is never delayed, and it is light enough for small buffers (64 samples). A test checks the latency.
- **macOS VST3 and AU**, as in [SPEC.md](SPEC.md).

## How it is built

**One central clock.** A single, lightweight clock is the only source of timing. Delay, reverb, slip, looper and ramping all read from it, so turning Clock moves everything together and nothing can drift apart. Time is counted in samples, never wall-clock time.

Clock don'ts, because these caused drift bugs in an earlier project:

- No part keeps its own divider, counter or free-running LFO. Ask the clock.
- No part does its own tempo or time maths. The clock does it once.
- No timers, extra threads or allocation in the audio path.

**Main blocks**, all reading the clock:

1. Central clock
2. Shared audio memory: preallocated delay, reverb and loop buffers, addressed in clock units
3. Wet channel: Reverb, Delay, Slip, Freeze
4. Loop channel: always-listening micro-looper with Env, Tape and Stretch
5. Ramping (a slow modulator, on Clock and Mix in v1)
6. Routing, mix and stereo
7. Parameters, state and presets
8. WebView GUI

Start with the lightest design for each block (for example shared read/write heads rather than an always-on resampler, granular Stretch first) and add weight only when listening shows it is needed.

**Engine and capsule.** Code is split into a shared engine (clock, audio in and out, parameters, state, GUI shell, tests) and the pedal's own sound (its DSP, control table and layout) as the first "capsule". In v1 that is just a clean folder boundary, `source/engine/` and `source/capsules/time-looper/`, not a framework. The central clock plus capsule pattern is already proven in `thegdyne`'s earlier noise-engine project, where it made each sound module much smaller and cut mistakes.

**Every setting must survive save and reload.** A test sets every parameter to a non-default value, saves state, loads it into a fresh instance and checks every value came back. In the earlier project, settings that didn't save were the most common bug, so this catches them before anyone has to.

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
