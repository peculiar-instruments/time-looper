# v1 behaviour checklist

Reference, not review material. The short version is [DIRECTION.md](DIRECTION.md). Once merged, this is what v1 must do; agents build what it covers without asking per control (#7).

v1 matches the reference pedal's behaviour, described from its public user manual and MIDI manual (printed page numbers in brackets; "MIDI" = MIDI manual). Original DSP, name, art and layout only (spec rule 15). It follows [DIRECTION.md](DIRECTION.md).

## Scope guard

- v1 = behave like the pedal. A v1 item passes when it does what the manual describes, judged by ear against public recordings. It does not need to beat the pedal.
- **New ideas go on the post-v1 list**, unless both contributors agree in a PR that they are needed to match the pedal.
- Research (#8, #10, #13) serves v1 only as far as picking the simplest design that matches. Anything beyond that is post-v1.

## Real time and reliability

- [ ] **No added latency** (`thegdyne`): the plugin reports 0 samples to the host in every mode, with no lookahead or block buffering, and the dry signal passes with zero delay, like the pedal (rule 10). A test asserts it.
- [ ] **Every setting survives save and reload**: a test round-trips every parameter and every MIDI mapping through saved state (rule 13).
- [ ] Light enough to run at small buffers (64 samples) without dropouts; realtime rules 3 and 4 apply.

## Clock

- [ ] One central clock is the only timing source; delay, reverb, slip, looper and ramping all read it (#8).
- [ ] **v1 runs free, like a standalone pedal.** No host tempo sync and no bar-locked looping in v1 (#8, `thegdyne` 2026-12-08). The clock interface leaves room for a host tempo source later.
- [ ] Time is counted in samples. Output does not depend on block size (rules 4, 6).
- [ ] Clock has 11 steps: 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 kHz equivalent (MIDI p. 8), so steps are octaves and fifths.
- [ ] Clock moves both channels together: half Clock = half speed, lower pitch, longer time, for delay, reverb, slip and loop (pp. 18-19).
- [ ] Lower Clock adds downsampling grit and aliasing on purpose (p. 19).
- [ ] Smooth option: continuous Clock sweep instead of steps (pp. 20-21).
- [ ] Overdubbed material keeps its position when Clock moves (p. 30).
- [ ] Clock is a sample-rate clock: the capsule's DSP runs once per tick, and all buffers and times are counted in ticks ([DIRECTION.md](DIRECTION.md)).
- [ ] Sound enters and leaves the tick domain by sample-and-hold with **no** anti-alias or smoothing filter; the resulting images and aliasing at low Clock are the sound.
- [ ] Per-control A/B against private reference clips of the pedal: each row of the control table in DIRECTION.md passes when both of us hear the same character.

## Wet channel

- [ ] **Reverb** (pp. 24-25): Time sets decay and size together. Modify goes from separate taps (min) to smeared reverb (max). Tail follows Clock. Only the pedal's controls; simplest design that sounds right (#10, #13).
- [ ] **Delay** (pp. 24-25): Time sets delay time. Changing Time does **not** pitch-bend existing echoes (crossfade, rule 7). Modify = feedback; at max, repeats sustain stably without running away (rule 8). Tone = hi-cut option (p. 15).
- [ ] **Slip** (pp. 26-27): continuously samples the input and replays it. Time = sample size (short = pitch shift, long = trailing phrases). Modify = playback speed and direction in semitone steps.
- [ ] **Freeze** (pp. 22-23): holds and repeats the current wet sound (pad in reverb, looping echo in delay, repeating tone in slip). Automatable parameter.

## Loop channel

- [ ] **Always listening** (pp. 28-29): while the looper is off it keeps capturing the wet output; turning it on plays what just happened.
- [ ] States: capturing, playing, overdubbing. Overdub records the **dry** input only (pp. 29, 31). Loop on, overdub and clear are automatable parameters (rule 11).
- [ ] Loop length comes from Clock: a fixed clock-sample window (about 64,000 clock samples, so ~1 s at 64 kHz to ~32 s at 2 kHz; inferred in #8). Length option: half or full (p. 17).
- [ ] No clicks at loop boundaries or grain wraps (crossfade).
- [ ] **Env** (pp. 32-33): Length = slice size; Modify = sensitivity; repeats the current slice while sound is detected.
- [ ] **Tape** (pp. 32-33): Length shortens the loop; Modify = speed and direction, 0.5x / 1x / 2x / 4x forward or reverse (MIDI p. 8). Pitch follows speed.
- [ ] **Stretch** (pp. 34-35): Length = slice size; Modify = stretch none / 1.5x / 2x / 4x / stalled, forward or reverse, without pitch change. Granular first is fine, with no added latency (rule 10).

## Routing, mix, stereo

- [ ] Three routings when both channels are on: wet on input only; input plus loop into wet; loop only into wet (pp. 40-41).
- [ ] Mix (dry vs effect) and Level Balance (loop vs wet) (pp. 14-17).
- [ ] Spread off keeps the input's stereo image. Spread on, per mode: reverb taps scattered, delay ping-pong, slip smooth pan, Env pans above threshold, Tape forward right / reverse left, Stretch slow pan. Stereo width sets how far (pp. 36-39).
- [ ] Mono in to stereo out (spec bus layouts).
- [ ] Input trim with meter; no setting exceeds 0 dBFS (rules 8, 12).

## Pedal options

- [ ] Ramping (pp. 46-47): a slow modulator that sweeps a knob between two positions by itself. v1 targets Clock and Mix only; it runs on host samples counted by the central clock. **Sweep** switch in v1: up = the knob's setting is the top of the bounce, down = it is the bottom (needed for the common chorus/vibrato use: Clock near max, Smooth on, bounce just below the top). Polarity post-v1.
- [ ] The small switches (pp. 14-17): Fade (overdubs decay), Direct micro-loop, Trails, Dry kill, No dub. In v1; players rely on them.

## MIDI control (engine feature, every capsule)

- [ ] **MIDI learn** on every control: right-click (or learn mode), move a hardware control, mapped. One armed at a time, first CC wins, Escape or second right-click cancels, re-learn replaces, unlearn and clear all. One CC can drive several controls.
- [ ] **Default CC map** for this capsule from the pedal's published CC table (MIDI pp. 3-8): knobs, switches, freeze, overdub, loop on. Checked against the printed manual when the control table is written. Learned mappings override it.
- [ ] **Pickup**: after project or preset load, a mapped control waits until the hardware passes its current value.
- [ ] Mappings saved with the project state, schema-versioned (rule 13).
- [ ] Realtime: fixed 16 x 128 lookup on the audio thread, lock-free queue to the message thread, applied as host parameter changes with gestures, so automation and GUI agree (rules 3, 11).
- [ ] Listens on all MIDI channels by default; the host decides what MIDI reaches the plugin.
- [ ] AU type: `aufx` for now (#7). Whether to switch to `aumf` for MIDI input is decided during the MIDI learn work, after the Logic and Live checks below. Switching before release costs nothing; after release it breaks saved Logic projects.
- [ ] **Host checks before the AU identity freezes:** Logic: normal audio insert works; MIDI reaches the plugin by at least one documented route (instrument slot plus side chain, or the insert's MIDI source if offered); mappings persist after save and reopen. Live: MIDI routed to the VST3 reaches it; mapped controls automate. Working routing written up for users.
- [ ] **Tests:** a CC flood (queue full) drops or coalesces values without blocking or losing the latest one; changing a mapping while CCs arrive is safe; pickup works on stepped and switch controls, not just knobs.

## Hardware-only, replaced by host features

Footswitch hold and latch timing, 122 preset slots (host presets instead), true bypass (host bypass), MIDI channel setting (host routing instead), Program Change presets (host presets), CV and expression, tap tempo.

## Post-v1

- **Required first after v1: internal channel sync** (p. 17), where loop length follows wet Time, or wet Time steps relate to loop length. Kept out of v1 to keep the first delivery simple, but matching the pedal requires it, so it is committed, not optional. It is the first thing delivered once the key v1 items are in.
- Classic mode (bendy delay, ringing reverb, aliased slip, degrading loops) (p. 42).
- Ramping on Time, Modify and Length.
- **Host sync milestone** on the same central clock: Sync/Free switch, note-value delay times (DAW set, 1/64 to bars, straight, dotted, triplet), bar-locked looping, tempo-change behaviour, what Clock does while synced (#8).
- Reverb A/B wash studies, musical-sophistication benchmarks, extra reverb controls (damping, modulation, degradation, placement) (#10, #13).
- Surround, binaural and Ambisonics outputs (#10).
- MIDI note synth mode; would need a new AU type and plugin identity (#7).
- Higher-quality Stretch (WSOLA, phase vocoder) if granular falls short.
- Saving loop audio with the project (rule 13).
- Capsule loader build and a second capsule.
- Our own ideas.
