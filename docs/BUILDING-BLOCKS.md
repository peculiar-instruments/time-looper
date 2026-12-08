# Building blocks (storyboard)

Status: **draft for discussion**, not an approved spec change. Updated with `thegdyne`'s answers to the first four decisions (see "Decisions this document asks for"). It maps the plugin's main building blocks so the behaviour checklist (before milestone 2) and the open research in #8 (clock) and #10 (reverb, stereo) have one shared picture to argue over. Nothing here overrides `docs/SPEC.md`. Where this document and the spec disagree, the spec wins until a spec PR changes it.

It follows the design principles proposed in #11: one central clock that every time-based part reads from, time counted in samples from the host position (never wall-clock), central not bulky, build results from a solid base, decide by ear.

## How to read the source tags

| Tag | Meaning |
|---|---|
| **[M]** | Stated in the reference pedal's published user manual or MIDI manual. Page numbers are the printed page numbers. Links are in the PR that added this file, not in the repo |
| **[W]** | From published DSP literature or well-known open-source practice (links in the PR) |
| **[I]** | Inferred by us. Plausible, not proven. Treat as a hypothesis to test by ear |
| **[D]** | Already decided or proposed by a contributor in an issue or PR (number given) |

## The short version

The plugin is nine blocks. Two are the foundation everything else hangs off:

1. **Central clock.** Turns host tempo and position plus the Clock control into sample-counted timing that every other block reads.
2. **Shared audio memory.** Preallocated buffers for the delay line, the reverb network and the loop, all addressed in the same clock-scaled units, so turning Clock moves everything together.

Then the sound blocks that read from them:

3. **Wet channel:** Reverb, Delay, Slip, plus Freeze.
4. **Loop channel:** an always-listening micro-looper with Env, Tape and Stretch modes.
5. **Modulation (ramping):** one slow modulator that can move Clock and other knobs.
6. **Routing, mix and stereo:** three routing positions, dry/wet mix, level balance, Spread, feedback safety.

And the plumbing:

7. **Parameters, state and presets.**
8. **GUI (WebView).**
9. **Host sync and MIDI.**

The biggest remaining unknown is what the Clock control does while synced to the host (#8). The looper memory model leans towards offering both behaviours with a minimal design, Stretch starts granular, and MIDI note control of the clock is out of scope for now.

## Block diagram

```mermaid
flowchart LR
    subgraph Host
        PH[Playhead: tempo, ppq, bar, playing, sample rate]
        IN[Audio in]
        AUT[Automation / MIDI]
    end

    PH --> CLK
    AUT --> PAR[Parameters + smoothing]
    PAR --> CLK
    PAR --> MOD

    CLK[Central clock<br/>sample-counted musical phase<br/>+ clock speed ratio] --> MOD[Modulation / ramping]
    MOD --> PAR

    IN --> INST[Input stage<br/>trim, meter, mono to stereo]
    INST --> ROUTE{Routing}

    subgraph Memory[Shared audio memory, preallocated]
        DL[(Delay / slip line)]
        RV[(Reverb network lines)]
        LB[(Loop buffer)]
    end

    CLK -. timing .-> WET
    CLK -. timing .-> LOOP
    CLK -. timing .-> MOD

    ROUTE --> WET[Wet channel<br/>Reverb / Delay / Slip / Freeze]
    WET <--> DL
    WET <--> RV
    WET -->|always-listening capture| LOOP[Loop channel<br/>Env / Tape / Stretch]
    INST -->|overdub: dry only| LOOP
    LOOP <--> LB
    LOOP -->|routing: loop into wet| ROUTE

    WET --> MIX[Mix, level balance, spread, safety clip]
    LOOP --> MIX
    INST -->|dry| MIX
    MIX --> OUT[Audio out]
```

Solid arrows carry audio or control values. Dotted arrows carry timing only: no block keeps its own sense of time.

---

## 1. Central clock and transport

**What it does.** The one source of timing. Every block asks the clock "where are we, and how fast is time running?" and never measures time itself. **[D]** #8, #11.

**Inputs.**
- `Transport` from the host each block (spec rule 6): BPM, ppq position, bar start, time signature, playing, sample rate.
- Clock control (speed and colour), Sync/Free switch, Smooth on/off.

**Outputs, per sample.**
- **Musical phase:** beats since a fixed anchor, counted from the host's ppq at block start plus samples elapsed. Used for synced delay times, loop start on beat/bar, ramping sync.
- **Clock ratio `r`:** current clock rate / top clock rate (1.0 at the top step). Used by every buffer read and write head.
- **Event offsets:** "the next beat or bar falls N samples into this block", so the looper can start exactly on it.
- **Discontinuity flag:** set when the host jumps (seek, loop, restart), so consumers re-anchor instead of glitching.

**What the manual says [M].**
- Clock sets one sample rate for both channels; it governs loop length and resolution and the wet channel's quality and time (pp. 8, 18).
- 11 steps: 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 kHz (MIDI manual p. 8). These are octaves and fifths apart, so stepped moves are musical intervals.
- Halving Clock half-speeds both channels together (p. 19). Lower rates add aliasing and downsampling grit (p. 19).
- A Smooth option removes the steps for a continuous sweep (pp. 20-21).
- The pedal follows external MIDI clock unless told to ignore it; synced note values and per-channel clock divisions exist (MIDI manual pp. 5-8). If a multiplier pushes time past the maximum it halves until it fits.
- Notes played while overdubbing stay where you played them when Clock moves (p. 30): positions are counted, not timed.

**What the literature says [W].** Count time cumulatively (integer sample counts or exact rational positions) rather than adding a rounded interval each time; per-event rounding drifts by tens of ms over minutes. #8 shows this numerically: rounding each 1/16 at 99 BPM drifts +22.5 ms in 10 minutes, cumulative positions stay within one sample.

**Engineering options (lightest first).**

| Option | How | For | Against |
|---|---|---|---|
| A. Phase accumulator over host-rate buffers | Clock is a ratio `r`. Each buffer head advances `r` positions per host sample with fractional (interpolated) reads, plus a cheap decimate/hold + filter stage for low-rate grit | Light. One number drives everything. No resampler in the always-on path | Writing at a fractional rate needs care (or write at host rate and only scale reads). Grit is emulated, not native. Reverb tails pitching with Clock needs every delay line scaled by `r` |
| B. True shared virtual-rate engine | Resample input into a variable-rate domain, run wet and loop there, resample out | Everything in the shared domain shifts together by construction, matching the manual's description. Low-rate aliasing is real | A pair of good streaming resamplers always running; latency from their filters must be reported (rule 10); more CPU. #8's offline tests show linear interpolation leaks badly at low rates, polyphase FIR is clean |
| C. Hybrid | Option A first, with the read/write interface designed so B can replace the heads later | Lets us start light and switch by ear | Interface needs thought up front |

**Leaning [D]:** start with A behind an interface that allows B (#8, thegdyne: "keep it light", open to B if listening tests need it).

**Open questions.**
1. While Sync is on, what does Clock do? Options: snap to musical ratios (x0.5, x2) so loops stay in time; or move freely and let material drift off the grid until retriggered (#8 proposal). **Biggest clock decision. Still open:** `thegdyne` wants whichever gives the best musical results, expects the answer to come with listening, and asks for `stevebriggs-tech`'s view.
2. Precedence: host tempo vs Free vs one channel setting the other's timing (the pedal's internal Sync option, see block 6).
3. Tempo change on a running delay: crossfade (spec rule 7) or glide? Must be written down either way (#8).
4. What happens when the host stops: free-run at last BPM (rule 6) is the current answer.

---

## 2. Shared audio memory (delay line, reverb lines, loop buffer)

**What it does.** Holds all audio history: the delay/slip line, the reverb's internal lines and the loop. All preallocated in `prepareToPlay` (rule 3), all addressed in clock-scaled positions so one Clock change moves them together.

**What the manual says [M].**
- No buffer sizes or durations are stated in either manual.
- The looper is **always listening**: while off it keeps recording; turning it on plays back what just happened (pp. 28-29). It has three states: recording, playing, overdubbing.
- Loop length comes from Clock, not a length knob (pp. 28-29). A Loop Length option picks half or full length relative to Clock (p. 17).

**Inferred [I] (#8).** Published default capture times (about 1 s at 64 kHz, 2 s at 32 kHz, 32 s at 2 kHz) fit a fixed window of about **64,000 clock samples**. That is about 0.5 MB stereo float, tiny next to spec rule 9's 60 s at 96 kHz (about 46 MB).

**Engineering options.**

| Option | For | Against |
|---|---|---|
| Fixed clock-sample window (like the pedal, inferred) | Tiny memory. Clock sets length and pitch together, exactly as the manual describes | A bar at slow host tempo may not fit at high Clock. Loop length is then set by Clock, not by bars |
| Host-synced length up to 60 s (spec rule 9 and M3 row) | Loops land on bars at any tempo | Clock no longer sets length; needs a policy when Clock and bar length disagree |
| Both: fixed window in Free, bar-quantised in Sync, capped at a memory limit | Matches the pedal in Free, DAW-friendly in Sync | Two behaviours to document and test |

One ring buffer type, written once and reused for the delay, slip and loop, keeps this block central. Fractional reads use one shared interpolator (linear to start, cubic or allpass if ears say so; see literature on fractional delay interpolation in the PR).

**Open questions.**
1. Fixed clock-sample window, host bars, or both? (Changes rule 9 and the M3 row.) **Leaning [D, thegdyne on #12]:** offer both, because a plugin always has a host clock, but keep it minimal: one buffer and one capture path, with the mode only changing how length and start are chosen. Watch for scope creep.
2. Always-listening capture in v1? The manual makes it the looper's core behaviour; the spec's record/play/overdub/clear model does not mention it.
3. Is loop audio ever saved with the project? (Rule 13 says no for v1.)

---

## 3. Wet channel: Reverb, Delay, Slip, Freeze

### 3a. Delay

**Manual [M]** (pp. 24-25): Time sets delay time and changes it **without pitch-bending** existing echoes; Modify is feedback; at maximum the repeats are stable and pile up like a looper. A hidden Tone option is a hi-cut (p. 15). Synced times on MIDI: 1/32, 1/16, 1/8 triplet, 1/8, dotted 1/8, 1/4 (MIDI manual p. 8). Classic mode restores a "bendy" delay (p. 42).

**Approach.** One read head per channel on the shared line; on a time change, crossfade from the old head to a new one over about 20-50 ms (matches spec rule 7). Feedback path: tone low-pass, soft clip (rule 8), so Modify at maximum sustains without running away. Lightest possible block, so build it first: it proves the clock.

**Open:** division list. thegdyne asked for the DAW-delay set (1/64 to bars, straight, dotted, triplet) [D #8]; the pedal offers 1/32 to 1/4. Free-mode time range in ms.

### 3b. Reverb

**Manual [M]** (pp. 24-25, 36-39, 42): Time sets decay and size together. Modify sets "smear": a **multi-tap delay at minimum, reverb at maximum**. With Spread on, taps scatter across the stereo field. Classic mode gives a "ringing", resonant reverb; the newer default is modulated. The reverb's time also follows Clock.

**Candidates [W].**

| Candidate | Shape | Fit to "taps to smear" | Cost |
|---|---|---|---|
| **Diffused multitap into an FDN with variable mixing** | A few taps, then allpass/Hadamard diffusion steps, then a 4-8 line feedback delay network. Modify fades the mixing matrix from identity (separate echoes) to fully mixed (dense) | Direct: identity mixing = taps, full mixing = reverb. stevebriggs-tech's offline 8-line test in #10 shows decay time stays constant across the mixing range | Low to moderate. 8 delay lines, a matrix per sample |
| Plate-style figure-eight (classic 1997 design) | Input diffusers into two cross-coupled allpass/delay loops with modulation | Smear via diffusion amount; taps less natural | Low. Well documented, many open implementations |
| Schroeder/Moorer comb + allpass | Parallel combs then series allpasses | Gives the "ringing" Classic character cheaply | Lowest. Metallic, so maybe only for Classic |

**Leaning [I]:** the variable-mixing FDN, since Modify maps onto one matrix parameter and the same network gives sparse taps and dense tails. Delay lengths are in clock-scaled samples so the tail follows Clock (block 2). Keep the output projection separate from the feedback state so stereo (and later wider formats) are an output concern only [D #10].

**Open:** decay and size range for Time; how much modulation by default; whether Classic ringing is v1; choose by listening against public recordings [D #10, comments by both].

### 3c. Slip

**Manual [M]** (pp. 26-27, 42): continuously samples the input and plays it back. Time sets the sample size (short = pitch-shifter, long = harmonised phrases that follow behind you). Modify sets playback speed and direction in semitone steps. With Spread, pans smoothly at a speed set by Time and Clock (pp. 36-39). Classic mode is aliased.

**Approach [W].** The classic delay-line pitch shifter: two read heads on the shared line moving at a speed ratio, each faded in and out with a window, half a cycle apart. Time = window (grain) length, Modify = speed ratio quantised to semitones (and reverse). Cheap, and reuses the delay line.

**Open:** the semitone set and range; whether reverse is a separate region of Modify.

### 3d. Freeze

**Manual [M]** (pp. 22-23): holding the wet footswitch freezes and repeats the sound: a pad in reverb, a looping echo in delay, a repeating tone in slip. Frozen patterns can be smeared further.

**Approach [I].** Per mode: reverb = feedback to 1, input muted; delay = feedback to 1, input muted; slip = stop writing, keep reading. All inside the rule 8 safety clip. Expose as a host parameter (momentary in the GUI, automatable).

---

## 4. Loop channel: always-listening looper with Env, Tape, Stretch

**Manual [M]** (pp. 28-35, 40-43).
- States: recording (always listening, while off), playing, overdubbing (hold footswitch). Turning on plays the most recent capture.
- While always listening it records the **wet** output, whatever the routing. Wet effects are heard but **not** recorded during overdub (pp. 29, 31, 41).
- Bypassing while overdubbing starts replacing the loop (p. 31). A Fade option makes overdubs decay (p. 15). Classic mode: loops degrade gradually (p. 42).
- Recording a loop through the reverb and toggling the looper resamples the trails (p. 29).

### Modes

| Mode | Length knob | Modify knob | Lightest approach |
|---|---|---|---|
| **Env** (pp. 32-33) | Slice size | Detector sensitivity; repeats the current slice while sound is detected | Envelope follower (attack/release) gates a slice-repeat read head. Cheap |
| **Tape** (pp. 32-33) | Shortens the loop (Classic: chops it) | Speed and direction: 0.5x, 1x, 2x, 4x forward or reverse (MIDI manual p. 8) | One fractional read head at speed x `r`. Cheap. Pitch changes with speed, as on tape |
| **Stretch** (pp. 34-35) | Slice size | Stretch amount and direction: none, 1.5x, 2x, 4x, stalled (frozen at noon), forward or reverse | See below. The hard one |

**Stretch options [W].**

| Option | For | Against |
|---|---|---|
| **Granular overlap-add** (spec M4 already accepts this first) | Length knob maps directly to grain size; "stalled" is just a frozen grain position. Cheap, zero or tiny latency | Smeary on transients, can flutter on tonal material |
| WSOLA (overlap-add with similarity search) | Cleaner tones and transients for modest extra CPU | Search cost; latency of one search window |
| Phase vocoder / an MIT-licensed library (Signalsmith Stretch) | Highest quality, maintained | FFT CPU and latency (rule 10); harder to make "slice size" mean anything; a dependency |
| GPL library (Rubber Band) | Very high quality | Licence check against AGPLv3 needed; heavier |

**Leaning [D, thegdyne on #12]:** granular first as the phase 1 delivery, structured so the grain engine is shared with Slip and Env. Only move up the table if listening says so.

**Open questions.**
1. Always-listening vs explicit record/clear (see block 2). Leaning: offer both, minimal (block 2).
2. Overdub: dry only, as the manual says, or follow routing?
3. Fade, replace and Classic degradation: v1 or later?
4. Clicks: crossfade at loop boundaries (spec M3) and when grains wrap.

---

## 5. Modulation (ramping)

**Manual [M]** (pp. 46-47, 17): a modulator ("ramping") can move Clock and Mix, and per the MIDI manual's dip-switch bank also Time, Modify and Length. Shapes: triangle, square, sine, random, smooth random. Bounce = continuous; Ramp = one move and hold; Sweep sets whether it runs to the top or bottom of the range from the knob's position. On the pedal, ramp speed takes over the Mix knob; MIDI has its own Ramp Speed CC.

**Approach [I].** One modulator object whose phase comes from the central clock (free in Hz, or synced to beats). It adds an offset to the target parameter's smoothed value, per sample. Targets are a table beside `Params.h` (rule 2), not branches in code. A dedicated Ramp Speed parameter replaces the "Mix becomes speed" hardware trick.

**Open:** v1 or later? Hosts already offer automation and LFOs; the pedal's own ramping on Clock is part of its sound though. Which targets in v1; synced rates list.

---

## 6. Routing, mix, stereo, feedback safety

**Manual [M]** (pp. 8-9, 14-17, 36-45).
- Routing (only matters when both channels are on): wet processes input only; input plus loop; or loop only (pp. 40-41). Loops through the wet channel become 100 % wet unless Direct Micro-loop blends the clean loop back.
- Mix: dry vs effect for both channels. Level Balance: loop vs wet loudness. Dry Kill removes the dry. Trails lets wet tails ring after bypass.
- Internal Sync option: the looper length follows wet Time, or wet Time steps relate to the loop length (p. 17).
- Spread off keeps the input's stereo image; Spread on exaggerates it per mode: reverb taps scattered, delay ping-pong, slip smooth panning, Env pans above threshold, Tape forward right / reverse left, Stretch pans slowly. Stereo Width sets how far. Spread Solo applies it to one channel only. MISO splits mono to stereo (pp. 36-39, 44-45).

**Approach.** A fixed signal graph with the three routing positions as a table (rule 2), equal-power crossfades when routing or modes change, and per-mode panners driven by the central clock. Input stage (rule 12): trim plus meter before anything else, so hot modular signals don't clip the wet or loop paths. Every feedback path has a soft clip (rule 8); the output has a final safety limiter or clip so no setting passes 0 dBFS.

**Open:** saturation character of the feedback clip (the manual says nothing; choose by ear); where Level Balance sits relative to Mix; whether internal Sync (loop follows wet or the other way) is v1 [#8].

---

## 7. Parameters, state, presets

**Manual [M].** The MIDI manual's CC map is the nearest thing to a full parameter list: Time, Mix, Length, wet Modify, Clock, loop Modify, Ramp Speed; hidden options (stereo width, ramp waveform, fade, tone, level balance, direct micro-loop, wet mode, loop mode, routing); dip switches (Classic, MISO, Spread, Dry Kill, Trails, Latch, No Dub, Smooth, ramping targets and direction); switch states (wet on, loop on, freeze, overdub, tap). Presets: 122 slots on the hardware.

**Approach.** `Params.h` holds every one of these with id, range, default, skew, unit (rule 2); mode meanings ("what Modify does in Reverb") are tables beside it. State = all parameters + schema version (rule 13). Host presets only in v1 (spec Targets).

**Sort for the behaviour checklist [I].**

| Bucket | Examples |
|---|---|
| Core v1 | Time, Mix, Length, both Modifies, Clock, wet mode, loop mode, routing, wet on, loop on, freeze, overdub, Sync/Free, tone, level balance, spread, stereo width |
| Probably v1, decide | Ramping and its targets, fade, direct micro-loop, trails, dry kill, no dub, smooth clock, loop length half/full, internal channel sync, Classic mode |
| Hardware only, replace with host features | Footswitch hold/latch timing, 122 preset slots, true bypass, MIDI channel, CV/expression, power-on ramp |
| Later extension | Synth mode (MIDI notes transpose Clock), our own ideas |

**Open:** the v1 parameter id convention, agreed once with the fixed identifiers (#7).

---

## 8. GUI (WebView)

**Spec.** HTML/CSS/JS in `source/ui/`, controls built from the runtime parameter list, assets embedded (rules 2, 14). Linux fallback editor if WebKitGTK is missing (proposed rule 16, PR #4).

**Approach.** The GUI never touches audio. It reads meters and loop position from atomics polled by a timer on the message thread. Original look and layout (rule 15). Keep it thin so a fallback editor stays possible.

**Open:** visual direction (stevebriggs-tech decides); how to show loop position and clock steps.

---

## 9. Host sync and MIDI

**Manual [M].** External MIDI clock is followed by default (can be ignored). Tap tempo exists. MIDI notes put the pedal into a synth mode that transposes Clock in semitones and ignores MIDI clock (MIDI manual pp. 9-14).

**Approach [D #8].** Host tempo and position take the place of MIDI clock (Sync on by default). Footswitch actions become automatable parameters (rule 11), reachable from Live's MIDI map and Logic controller assignments. Tap tempo has no job in Sync; maybe in Free.

**Out of scope for now [D, thegdyne on #12]:** MIDI notes playing the clock (synth mode) is not needed and is treated as scope creep for v1. That means no MIDI input, so the plain effect AU type (`aufx`) proposed in #7 fits. Note for later: adding MIDI input after release would likely mean a different AU type, so it would be a new plugin identity in Logic.

---

## Suggested build order

Each step builds on the one before and is testable on its own with the offline render tool.

| Step | Block | Milestone | Why here |
|---|---|---|---|
| 1 | Params table, state, Transport struct, GUI shell | M1 (#7) | Already planned |
| 2 | Central clock + one ring buffer + fractional read head, with the drift and block-size tests from #8 | Start of M2 | Everything else depends on it. Small, testable without listening |
| 3 | Delay (synced, crossfade on time change, feedback with tone and soft clip) | M2 | Simplest consumer; proves the clock and buffer |
| 4 | Clock speed and grit on the delay (option A); A/B against option B prototype if needed | M2 | Settles #8 by ear on the simplest block |
| 5 | Reverb (variable-mixing FDN), then Slip (two-head pitch shifter), then Freeze | M2 | Reuses the buffer and clock |
| 6 | Looper core (capture model decided first: always listening or record/clear), overdub, boundary crossfades | M3 | Needs the block 2 decision |
| 7 | Tape, Env, then Stretch (granular) | M4 | Shares the grain engine with Slip |
| 8 | Routing, mix, level balance, spread/width, modulation, presets, final GUI | M5 | Glue; depends on all sound blocks existing |

## Decisions this document asks for

In rough order of how much they change the design:

1. **Looper memory model:** always-listening with a fixed clock-scaled window (like the pedal), or bar-quantised up to 60 s (current spec), or both. (Blocks 2, 4; spec rule 9, M3.) **`thegdyne`: offer both, kept minimal; wary of complexity and scope creep.** Needs `stevebriggs-tech`'s agreement in the behaviour checklist.
2. **Clock while synced:** musical-ratio snaps or free drift. (Block 1; #8.) **Open.** `thegdyne` wants the most musical result, expects it to come from listening, and asks for `stevebriggs-tech`'s view.
3. **Clock engine:** light shared-ratio heads first, true variable-rate only if ears demand it. (Block 1; #8. Leaning decided.)
4. **MIDI input / AU type** before fixed identifiers are locked. (Block 9; #7.) **`thegdyne`: MIDI notes playing the clock is out of scope for now**, so no MIDI input in v1.
5. **Reverb topology** to prototype first. (Block 3b; #10, prototype in #13 / PR #15.)
6. **Stretch approach:** **`thegdyne`: granular is fine as the phase 1 delivery.** (Block 4.)
7. **Which "probably v1" controls make v1.** (Block 7; behaviour checklist.)
