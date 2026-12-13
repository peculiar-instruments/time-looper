# v1 behaviour checklist

Reference, not review material. The short version is [DIRECTION.md](DIRECTION.md). Once merged, this is what v1 must do; agents build what it covers without asking per control (#7).

v1 matches the reference pedal's behaviour, described from its public user manual and MIDI manual (printed page numbers in brackets; "MIDI" = MIDI manual). Original DSP, name, art and layout only (spec rule 15). It follows [DIRECTION.md](DIRECTION.md).

## Scope guard

- v1 = behave like the pedal. A v1 item passes when it does what the manual describes, judged by ear against public recordings. It does not need to beat the pedal.
- **New ideas go on the post-v1 list**, unless both contributors agree in a PR that they are needed to match the pedal.
- Research (#8, #10, #13) serves v1 only as far as picking the simplest design that matches. Anything beyond that is post-v1.

## Real time and reliability

- [x] **No added latency** (`thegdyne`): the plugin reports 0 samples to the host in every mode, with no lookahead or block buffering, and the dry signal passes with zero delay, like the pedal (rule 10). A test asserts it. Tests: "Plugin adds no latency", "Zero added latency: an impulse comes out on sample 0".
- [x] **Every setting survives save and reload**: a test round-trips every parameter and every MIDI mapping through saved state (rule 13). Tests: "Every parameter survives save and reload" ([state] and [prototype]), "A saved and reloaded plugin renders identically", "MIDI learn: mappings are saved with the project, and controls jump to the hardware after a load".
- [ ] Light enough to run at small buffers (64 samples) without dropouts; realtime rules 3 and 4 apply. Missing: no CPU or dropout measurement at 64-sample buffers; the [.stress] sweeps are hidden and check stalls only.

## Clock

- [x] One central clock is the only timing source; delay, reverb, slip, looper and ramping all read it (#8). Tests: "Delay time is counted in Clock ticks", Slip.cpp "Slip Clock: ...", "Ramp Clock moves the Clock: a delay's echoes change pitch", and ClockV1.cpp [clock][v1] for the loop and reverb.
- [x] **v1 runs free, like a standalone pedal.** No host tempo sync and no bar-locked looping in v1 (#8, `thegdyne` 2026-12-08). The clock interface leaves room for a host tempo source later. Test: "Clock: v1 runs free; host tempo and transport change nothing".
- [x] Time is counted in samples. Output does not depend on block size (rules 4, 6). Test: "Block sizes: every wet and loop mode renders the same at any host block size" (64, 512 and uneven blocks from 1 to 4096, loop playing).
- [x] Clock has 11 steps: 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 kHz equivalent (MIDI p. 8), so steps are octaves and fifths. Tests: "MIDI map: every CC18 value lands on the Clock step of the MIDI manual's range (p. 8)", "With Smooth off the host still sees whole Clock steps by name".
- [x] Clock moves both channels together: half Clock = half speed, lower pitch, longer time, for delay, reverb, slip and loop (pp. 18-19). Tests: "Clock: halving Clock drops a playing loop an octave", "Clock: the reverb tail lasts about twice as long at half Clock", "Clock: the loop holds 64,000 ticks, so it lasts twice as long at half Clock", "Delay time is counted in Clock ticks", "Slip Clock: the window doubles in length at half Clock".
- [ ] Lower Clock adds downsampling grit and aliasing on purpose (p. 19). Missing: no test; judged by ear.
- [x] Smooth option: continuous Clock sweep instead of steps (pp. 20-21). Test: "Smooth lets Clock sit between its steps, gliding evenly in pitch".
- [x] Overdubbed material keeps its position when Clock moves (p. 30). Test: "Clock: overdubbed material keeps its place in the loop when Clock moves".
- [x] Clock is a sample-rate clock: the capsule's DSP runs once per tick, and all buffers and times are counted in ticks ([DIRECTION.md](DIRECTION.md)). Tests: "Delay time is counted in Clock ticks", "Slip Clock: the window doubles in length at half Clock".
- [x] Sound enters and leaves the tick domain by sample-and-hold with **no** anti-alias or smoothing filter; the resulting images and aliasing at low Clock are the sound. Test: "Clock: at a low step, no anti-alias filter: images above and aliases below the tick rate's Nyquist".
- [ ] Per-control A/B against private reference clips of the pedal: each row of the control table in DIRECTION.md passes when both of us hear the same character. Missing: listening, not a test; no pedal clips on the workstation (2026-12-13).

## Wet channel

- [x] **Reverb** (pp. 24-25): Time sets decay and size together. Modify goes from separate taps (min) to smeared reverb (max). Tail follows Clock. Only the pedal's controls; simplest design that sounds right (#10, #13). Tests: "Clock: the reverb tail lasts about twice as long at half Clock", "Reverb Smear goes from separate echoes at min to a smooth wash at max, at every Time", "Every wet knob audibly changes the wet sound, in every mode".
- [x] **Delay** (pp. 24-25): Time sets delay time. Changing Time does **not** pitch-bend existing echoes (crossfade, rule 7). Modify = feedback; at max, repeats sustain stably without running away (rule 8). Tone = hi-cut option (p. 15). Tests: "Delay: changing Time crossfades to the new time with no pitch bend", "Delay at maximum Modify: repeats sustain without running away", "Delay time is counted in Clock ticks", "Tone darkens the wet: less treble, the same bass".
- [x] **Slip** (pp. 26-27): continuously samples the input and replays it. Time = sample size (short = pitch shift, long = trailing phrases, about one window behind). Modify = playback speed and direction in semitone steps: noon is 1x forward ("NEUTRAL" on the manual's knob diagram), right of noon +1 to +12 st (2x at full right), left of noon reverse from 1x just left of noon to 2x at full left; no pitch-down. At short Time the level swings about 5.4 dB as the two read points cross; thegdyne listened and accepted it for v1 as steady and consistent (2026-12-13), with a test bounding it at 6 dB; to compare with a pedal if one turns up. **Decided for v1 (thegdyne, 2026-12-13): noon = 1x as implemented.** The noon reading was medium confidence (2026-12-12). Evidence: the MKII manual's Slip drawing (p. 27) labels only NEUTRAL at noon and 2x at both ends, while its Tape drawing (p. 33) labels .5x beside noon, so Slip shows no half speed; a half-to-double speed range comes from the MKI manual only. The video manual's Slip clips (part 1, 8:16-9:21) do not show the knob, so they could not confirm it. Tests: Slip.cpp [slip] (pitch, direction, short and long Time, Clock, 1x, crossfade), "Frozen Slip keeps playing at its speed: 1x, 2x and Rev 1x".
- [x] **Freeze** (pp. 22-23): holds and repeats the current wet sound (pad in reverb, looping echo in delay, repeating tone in slip). Automatable parameter. Tests: "Delay: Freeze loops the echo and takes nothing new in", "Reverb: Freeze holds the tail at a steady level for a minute", "Frozen Slip keeps playing at its speed: 1x, 2x and Rev 1x".

## Loop channel

- [x] **Always listening** (pp. 28-29): while the looper is off it keeps capturing the input plus the wet output; turning it on plays what just happened. Tests: "The loop replays what just happened", "The bypassed looper captures the wet channel, so reverb is baked into the loop".
- [x] States: capturing, playing, overdubbing. Overdub records the **dry** input only (pp. 29, 31). Loop on and overdub are automatable parameters (rule 11). Tests: "Overdub records only the clean input, never the wet channel", "Overdub is armed but records nothing while the loop is not playing", "A project saved with Loop on loops again after reload".
- [x] Loop length comes from Clock: a fixed clock-sample window (about 64,000 clock samples, so ~1 s at 64 kHz to ~32 s at 2 kHz; inferred in #8). Length option: half or full (p. 17). Tests: "Clock: the loop holds 64,000 ticks, so it lasts twice as long at half Clock", "Half Loop holds half as much: the longest loop is half as long".
- [x] No clicks at loop boundaries or grain wraps (crossfade). Tests: "No click where the loop wraps: Tape forward and reverse, Env", "No click where the loop wraps: Stretch", "Loop mode switches while the loop plays give no clicks or silence". Stretch clicked once per pass at the wrap until 2026-12-13 (a grain read across the loop's ends); its grains now dip there with Tape's edge fade.
- [x] **Env** (pp. 32-33): Length = slice size; Modify = sensitivity; repeats the current slice while sound is detected. Tests: "Env: Modify is sensitivity; a quiet input holds the slice only when sensitive", "Env holds the loop back while a slice repeats, then resumes where it stopped".
- [x] **Tape** (pp. 32-33): Length shortens the loop; Modify = speed and direction, 0.5x / 1x / 2x / 4x forward or reverse (MIDI p. 8). Pitch follows speed. Tests: "Tape: each speed plays at its pitch, forward and reverse", "Tape and Stretch zones follow the pedal's published MIDI value ranges".
- [x] **Stretch** (pp. 34-35): Length = slice size; Modify = stretch none / 1.5x / 2x / 4x / stalled, forward or reverse, without pitch change. Granular first is fine, with no added latency (rule 10). Tests: "Stretch: every setting keeps the pitch", "Stretch keeps a steady level when Length moves".
- [x] **Closed 2026-12-13:** a possible click when the Looper resumes. thegdyne listened and hears none; nothing to fix.

## Routing, mix, stereo

- [x] Three routings when both channels are on: wet on input only; input plus loop into wet; loop only into wet (pp. 40-41). Tests: "A loop routed into the wet is heard only through it (100% wet)", "Routing only applies while the loop plays: with the loop off the wet hears the input", "Changing routing crossfades instead of clicking".
- [x] Mix (dry vs effect) and Level Balance (loop vs wet) (pp. 14-17). Tests: "Level Balance: wet only at 0%, loop only at 100%", "100% wet is about as loud as the dry, and never over 0 dBFS".
- [x] Spread off keeps the input's stereo image. Spread on, per mode: reverb taps scattered, delay ping-pong, slip smooth pan, Env pans above threshold, Tape forward right / reverse left, Stretch slow pan. Stereo width sets how far (pp. 36-39). Tests: Options.cpp [spread] ("Spread off keeps the input's stereo image in every wet mode", "Spread on: delay ping-pongs, each repeat on the other side", "Spread on widens a centred sound in every wet mode, more with more Width", "Spread on the loop: Tape's left side plays backwards, Stretch and Env pan").
- [x] Mono in to stereo out (spec bus layouts). Test: "The processor passes stereo through and duplicates mono".
- [x] Input trim with meter; no setting exceeds 0 dBFS (rules 8, 12). Tests: "Input Trim sets the level into everything, dry included, and the meter reads it", "Input Trim at its top never takes the output over 0 dBFS".

## Pedal options

- [x] Ramping (pp. 46-47): a slow modulator that sweeps a knob between two positions by itself. v1 targets Clock and Mix only; it runs on host samples counted by the central clock. Ramp Mix is ours, not the pedal's: the pedal's ramping cannot target Mix (the Mix knob becomes the ramp speed while ramping, p. 47), so Ramp Mix has an assigned CC (87). **Sweep** switch in v1: up = the knob's setting is the top of the bounce, down = it is the bottom (needed for the common chorus/vibrato use: Clock near max, Smooth on, bounce just below the top). Polarity post-v1. Tests: Ramping.cpp [ramp].
- [x] The small switches (pp. 14-17): Fade (overdubs decay), Direct micro-loop, Trails, Dry kill, No dub. In v1; players rely on them. Tests: "Fade makes the loop fade a little on each overdubbed pass, and only while overdubbing", "Direct adds the clean loop beside a routed loop, and nothing before the loop plays", "With Trails, switching the wet off lets the tail ring out but takes nothing new in", "Dry Kill removes the clean signal, also when bypassed", "No Dub replaces the loop with what is played while overdubbing".

## Listening controls

- [x] **v1 ships with the listening controls visible** (thegdyne, 2026-12-13): the Tuning and Reverb panels (Fade Floor, Rev Algo, Type, the five voicing knobs, Reset Knobs, reverb presets) are in every build by default (`TIMELOOPER_TUNING` on in CMakeLists.txt, CI included). No control is hidden. `-DTIMELOOPER_TUNING=OFF` still builds without them.

## MIDI control (engine feature, every capsule)

- [x] **MIDI learn** on every control: right-click (or learn mode), move a hardware control, mapped. One armed at a time, first CC wins, Escape or second right-click cancels, re-learn replaces, unlearn and clear all. One CC can drive several controls. Tests: MidiLearn.cpp [midi] ("arm a control...", "first CC wins, cancel, re-learn replaces, forget", "one CC can drive several controls").
- [x] **Default CC map** for this capsule from the pedal's published CC table (MIDI pp. 3-8): knobs, switches, freeze, overdub, loop on. One file, [`midi/midi-map.json`](../midi/midi-map.json), one entry per host parameter; the plugin builds its map from it and `uc4ctl` programs the Faderfox UC4 from it, so they cannot drift. The build fails if the map names an unknown parameter, misses one, repeats a CC or has one outside 0-127. Controls with no pedal CC (Output Gain, Input Trim, Ramp Mix, Reset All, the tuning knobs) use assigned CCs 85-90 and 112-118, clear of every pedal CC. Learned mappings override the default for that control, and a learned CC (channel and number) takes that CC over: no default reacts to it on that channel, though several learned controls may still share it. Forgetting a control, or "forget all", gives the defaults back. Checked 2026-12-12 against the MIDI manual (pp. 3-4, 7): CC102 is the Micro-Looper bypass (Loop) and CC103 the Wet Channel bypass (Wet), swapped in the map before then; Sweep Top is CC67 (CC66 is the pedal's Bounce); CC22 and CC32 match.
- [x] **How a CC moves each control** (set by the kind in the map, 2026-12-12; CC only, Note messages are not part of the map):
  - continuous: 0-127 across the full range.
  - toggle: flips on each press, a value crossing from below 64 to 64 or above; the release is ignored. Put toggles on momentary buttons (127 on press, 0 on release): a toggle-mode button sends 64 or more only every second press. Revised 2026-12-12 back to the 9 Dec behaviour: following the value drifted out of step with the controller (defaults that start on such as Wet, mouse changes, project loads, the same control pinned on several controller pages).
  - Overdub (`"reaction": "momentary"` in the map): on while held, value >= 64 on, < 64 off.
  - trigger (Reset Knobs): fires on a value >= 64; the release is ignored.
  - choice: the pedal's 3-way switches (CC21 Wet Mode, CC22 Routing, CC23 Loop Mode, CC32 Spread On, marked `"values": "pedal"`) take the pedal's values 0-1 / 2 / >2, and a button press (127 after 0) steps to the next position and wraps; put them on buttons, since an encoder sweep jumps straight to position 3. Rev Algo and Type split 0-127 evenly between their positions. Clock is a choice on the controller but reacts as continuous (`"reaction": "continuous"` in the map): each step takes the MIDI manual's CC18 range (p. 8: 2k 0-4, 3k 5-15, 4k 16-28, 6k 29-40, 8k 41-53, 12k 54-69, 16k 70-83, 24k 84-95, 32k 96-109, 48k 110-121, 64k 122-127), moving linearly between the range edges, rounded to the steps unless Smooth is on, so Ramping and hand sweeps glide with Smooth on. Ramp Shape (CC25) does the same with the manual's ranges for its five shapes (0-14, 15-54, 55-80, 81-126, 127) and morphs between them.
- [x] **No pickup** (decided 2026-12-12): a mapped control jumps to the incoming CC value, after a project or preset load too. There is no catch-up.
- [x] Mappings saved with the project state, schema-versioned (rule 13). Tests: "MIDI learn: mappings are saved with the project, and controls jump to the hardware after a load", "MIDI learn: bad mapping entries in a saved state are skipped".
- [x] Realtime: CCs are applied on the audio thread inside processBlock from lock-free tables, with no gestures, so a VST3 host hears them through that process call (the 2026-12-12 Bitwig hang, docs/MIDI.md) (rules 3, 11). Tests: MidiThreads.cpp [thread].
- [x] Listens on all 16 MIDI channels (the UC4 setup sends on channel 16); the host decides what MIDI reaches the plugin.
- [ ] Needs MIDI input: AU type `aumf` instead of `aufx` (decided 2026-12-08, replaces the #7 choice). Missing: no test; CMakeLists.txt sets `aumf` and Logic loads it (MIDI.md).
- [ ] **Host checks before the AU identity freezes:** Logic: normal audio insert works; MIDI reaches the plugin by at least one documented route (instrument slot plus side chain, or the insert's MIDI source if offered); mappings persist after save and reopen. Live: MIDI routed to the VST3 reaches it; mapped controls automate. Working routing written up for users in [MIDI.md](MIDI.md). Missing: Logic mappings after save and reopen; Live not checked.
- [x] **Tests:** a CC flood (queue full) drops or coalesces values without blocking or losing the latest one; changing a mapping while CCs arrive is safe. Tests: "MIDI learn: a CC flood keeps the latest value and never blocks", "MIDI learn: changing mappings while CCs arrive is safe".
- [x] **Reset All** (the pedal's hidden "reset all", p. 14; v1, 2026-12-13): held for about a second, from the page's Reset All button (it fills while held) or a MIDI button on assigned CC118, every parameter goes back to its default, the tuning knobs included, except Output Gain and Input Trim. MIDI-learn mappings and the loop and wet audio are kept. Done on the audio thread with no gestures, like mapped CCs. A shorter hold or a tap does nothing. Release and listening builds.
- [x] **Toggles flip on each press** (decided 2026-12-13, thegdyne): a value crossing from below 64 to 64 or above flips the control; the release is ignored. The pedal sets its on/off CCs directly (0 off, >= 1 on, for example CC33 Buffer Length and CC63 Ramp Clock), but direct values made the UC4's Toggle-mode buttons drift out of step with the plugin (after defaults, a mouse click, a project load, or the same control on two pages), so v1 keeps the flip. Direct values for Hapax automation are post-v1.

## Hardware-only, replaced by host features

Footswitch hold and latch timing, 122 preset slots (host presets instead), true bypass (host bypass), MIDI channel setting (host routing instead), Program Change presets (host presets), CV and expression, tap tempo.

## Post-v1

- **Required first after v1: internal channel sync** (p. 17, CC31), where loop length follows wet Time, or wet Time steps relate to loop length. Kept out of v1 to keep the first delivery simple, but matching the pedal requires it, so it is committed, not optional. It is the first thing delivered once the key v1 items are in.
- Classic mode (bendy delay, ringing reverb, aliased slip, degrading loops) (p. 42; CC71).
- Ramping on Time, Modify and Length (dip switches CC61 Time, CC62 wet Modify, CC64 loop Modify, CC65 Length), and Bounce (CC66: off = a one-time ramp when the pedal turns on, p. 47).
- MISO (CC72), Latch (CC76) and expression Polarity (CC68).
- Direct pedal values for on/off CCs (0 off, >= 1 on) on channels other than the controller's, for Hapax automation; the UC4's channel (16) keeps flip-on-press.
- **Host sync milestone** on the same central clock: Sync/Free switch, note-value delay times (DAW set, 1/64 to bars, straight, dotted, triplet), bar-locked looping, tempo-change behaviour, what Clock does while synced (#8).
- Reverb A/B wash studies, musical-sophistication benchmarks, extra reverb controls (damping, modulation, degradation, placement) (#10, #13).
- Surround, binaural and Ambisonics outputs (#10).
- MIDI note synth mode; would need a new AU type and plugin identity (#7).
- Higher-quality Stretch (WSOLA, phase vocoder) if granular falls short.
- Saving loop audio with the project (rule 13).
- Capsule loader build and a second capsule.
- Our own ideas.
