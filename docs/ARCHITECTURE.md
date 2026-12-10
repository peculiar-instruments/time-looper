# Time Looper architecture

How the plugin is built: where the sound goes, what each control does to it, how the Clock works, and how the looper behaves. It's here so that when testing, you can tell whether what you hear is what the code is meant to do, and whether that is what the spec asks for.

Read with:

- [SPEC.md](SPEC.md), [BEHAVIOUR.md](BEHAVIOUR.md) and [DIRECTION.md](DIRECTION.md): what it must do. Where they differ, BEHAVIOUR.md wins.
- [CONTROLS.md](CONTROLS.md): every parameter's range, default and readouts in real units. **Generated from the plugin itself**, so it can't be out of date (see [Keeping this in step with the code](#keeping-this-in-step-with-the-code)).

The diagrams are [Mermaid](https://mermaid.js.org): plain text that GitHub draws as pictures. Edit the text, and the picture follows.

Parameter ids are in `code` font. "Listening build" means the `TIMELOOPER_TUNING` build used for testing; release builds don't have those controls.

## 1. The whole signal path

Two worlds: the **host** world runs at the DAW's sample rate (44.1, 48, 96 kHz), and the **tick domain** runs at the Clock rate (2 to 64 kHz). The dry signal never enters the tick domain, which is why the plugin has no latency.

```mermaid
flowchart TB
    IN["Input<br/>mono is copied to both sides"] --> TRIM["Input Trim<br/>input_trim<br/>+ meter"]

    TRIM --> DRY["Dry<br/>host rate, never delayed"]
    TRIM --> SHIN["Sample-and-hold in<br/>no filter"]

    subgraph TICK["Tick domain: runs once per Clock tick"]
        direction TB
        SHIN --> LOOPER["Micro looper<br/>section 4"]
        SHIN --> SENDS["Routing sends<br/>proto_routing<br/>section 3"]
        LOOPER -- loop --> SENDS
        SENDS --> WET["Wet channel<br/>Reverb / Delay / Slip<br/>section 5"]
        WET --> TONE["Tone<br/>proto_tone<br/>hi-cut, follows Clock"]
        TONE --> SOFT["Soft clip<br/>wet stays under 0 dBFS"]
        SOFT -- "wet, one tick later" --> LOOPER
        SOFT --> BAL["Level Balance<br/>proto_level_balance"]
        LOOPER -- "loop heard directly<br/>proto_direct_loop" --> BAL
    end

    BAL --> SHOUT["Sample-and-hold out<br/>last tick held"]
    SHOUT --> MIX["Mix<br/>proto_mix"]
    DRY --> DK["Dry Kill<br/>proto_dry_kill"] --> MIX
    MIX --> OUTG["Output Gain<br/>output_gain"] --> SAFE["Safety clip<br/>output under 0 dBFS"] --> OUT["Output, stereo"]

    CLOCK(["Clock<br/>section 2"]) -. sets the tick rate .-> TICK
```

What to listen for along the path:

| Stage | Code | Listen for |
|---|---|---|
| Input Trim | `PluginProcessor::processBlock` | Turns everything up or down, dry included. The meter shows the level after trim. |
| Sample-and-hold in and out | `engine/TickDomain.h` | At low Clock the wet gets metallic and aliased. That is on purpose: there is no anti-alias filter. The dry stays clean whatever Clock does. |
| Wet soft clip | `Capsule::tick` | Loud wet (Delay feedback at max) saturates gently instead of clipping hard. |
| Mix | `TickDomain::mixGains` | Noon: dry and effect both at full. Left of noon the effect fades out; right of noon the dry fades out. Moves glide over 20 ms. |
| Dry Kill | `Capsule::dryLevel` | No clean signal at all, at any Mix, and also while the plugin is bypassed. |
| Output Gain, safety clip | `dsp/OutputGain.h`, `dsp/SafetyClip.h` | Nothing goes over 0 dBFS, whatever the settings. Below the knee nothing changes. |

## 2. The Clock

The Clock isn't a tempo. It is the sample rate the whole effect runs at, so turning it down slows everything at once: longer delays and loops, lower pitch, rougher sound.

```mermaid
flowchart TB
    KNOB["Clock knob<br/>proto_clock<br/>11 steps: 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 kHz"]
    SMOOTH["Smooth<br/>proto_smooth"]
    RAMP["Ramping<br/>proto_ramp_clock, proto_ramp_mix<br/>runs on host samples"]
    KNOB --> RATE["Tick rate<br/>step x 0.977, so the top step is 62.5 kHz<br/>Smooth on: anywhere between steps, gliding evenly in pitch"]
    SMOOTH --> RATE
    RAMP -. "bounces the Clock<br/>(and Mix) every 32 host samples" .-> RATE
    RATE --> TC["TickClock<br/>a fractional phase counted against host samples:<br/>0, 1 or 2 ticks per host sample"]
    TC --> TICKS["Ticks: the capsule's DSP runs once per tick"]
    TICKS --> SCALE["Everything counted in ticks moves together:<br/>delay time, reverb size and decay, Slip window,<br/>loop length and speed, Tone and Hi Cut corners"]
```

| Fact | Where | Listen or check for |
|---|---|---|
| 11 steps, octaves and fifths | `clockStepsKHz` in `TimeLooperCapsule.h` | One octave down every second step (64 to 32, 32 to 16 and so on). |
| Real rates are the step names x 0.977 | `clockScale` | The readout with Smooth on shows the real rate (62.5 kHz at the top). |
| Smooth | `clockNominalKHz` | With Smooth on, the knob sweeps without steps, and a sweep is an even glide in pitch. With Smooth off, the knob snaps to the steps. |
| What doesn't follow Clock | the dry path, Mix, Input Trim, Output Gain, Ramping speed | Ramping speed stays the same at any Clock, because ramping moves the Clock and can't run inside it. |
| A loop keeps its position when Clock moves | `Looper` | Turn Clock while a loop plays: it slows and drops in pitch, but doesn't jump. |
| Cost falls with Clock | `TickDomain::process` | CPU is lowest at the bottom step. |

## 3. Routing: what the wet channel hears

Routing only applies while **both** channels are on: the loop playing and the wet on. Otherwise the wet hears the input. Every change crossfades, so switching never clicks.

```mermaid
flowchart LR
    subgraph INPUT["Routing: Input (default)"]
        direction LR
        i1["Input"] --> w1["Wet"]
        l1["Loop"] --> o1["Heard directly"]
    end
    subgraph BOTH["Routing: Both"]
        direction LR
        i2["Input"] --> w2["Wet"]
        l2["Loop"] --> w2
        l2 -. "only through Direct" .-> o2["Heard directly"]
    end
    subgraph LOOP["Routing: Loop"]
        direction LR
        i3["Input"] -. "not into the wet" .-> x3["(dry only)"]
        l3["Loop"] --> w3["Wet"]
        l3 -. "only through Direct" .-> o3["Heard directly"]
    end
```

- A loop routed into the wet is heard **only through the wet** ("100% wet"), unless **Direct** (`proto_direct_loop`) blends some clean loop back in.
- **Level Balance** (`proto_level_balance`): noon = wet and loop both at full; left fades the loop out, right fades the wet out.
- **Wet on/off** (`proto_wet_on`): off, nothing new goes into the wet. Without **Trails** (`proto_trails`) the wet fades out in a few ms and its tail is cleared, so turning it back on never brings back an old tail. With Trails, the tail rings out.

## 4. The micro looper

The looper is **always listening**: while it isn't playing, it records everything into a buffer of 64,000 ticks. That's about 1 s at the top Clock step and 33 s at the bottom; half that with **Half Loop** (`proto_loop_half`). It records the input plus the wet (one tick old), so turning the loop on plays what you just heard, ambience included.

```mermaid
stateDiagram-v2
    [*] --> Listening
    Listening --> Waiting: Loop on, not enough audio yet
    Waiting --> Playing: enough audio caught
    Listening --> Playing: Loop on<br/>catches what just happened
    Playing --> Overdubbing: Overdub on
    Overdubbing --> Playing: Overdub off
    Playing --> Listening: Loop off<br/>fades out, recording resumes
    Overdubbing --> Listening: Loop off

    note right of Listening
        Records input + wet, always.
        Overdub on here is armed and does nothing.
    end note
    note right of Overdubbing
        Records the clean input only, never the wet.
        Fade (proto_loop_fade): each pass keeps less.
        No Dub (proto_loop_no_dub): replaces instead of adding.
    end note
```

The loop mode (`proto_loop_mode`) decides what Length and Modify mean:

| Mode | Length (`proto_loop_length`) | Modify (`proto_loop_modify`) | Spread on |
|---|---|---|---|
| **Tape** (default) | The loop: the last Length of the buffer | Speed and direction: Rev 4x, 2x, 1x, 0.5x, then 0.5x, 1x, 2x, 4x forward. Pitch follows speed. Default 69% = 1x forward | Right plays forward, left a reversed copy |
| **Stretch** | Slice (grain) size, up to the whole loop | Stretch amount: none, 1.5x, 2x, 4x, stalled at noon, either direction. No pitch change | A slow pan, faster the faster the loop moves |
| **Env** | Slice size | Sensitivity of the input detector | Pans side to side while a slice repeats |

- **Env**: plays the loop; while the input is above the threshold it repeats the current slice, and the loop resumes from where it was interrupted.
- Changing mode fades out, restarts the new mode from the same spot, and fades back in.
- Short fades at the loop boundary and on grain switches: no clicks.

## 5. The wet channel

One mode at a time (`proto_wet_mode`). Time (`proto_wet_time`) and Modify (`proto_wet_modify`) mean something different in each. Switching mode fades the old one out, then fades the new one in, and clears the old one's tail so it never comes back later. **Freeze** (`proto_wet_freeze`) holds the current wet sound in every mode.

```mermaid
flowchart TB
    IN["From the routing sends"] --> MODE{"Wet Mode<br/>proto_wet_mode"}
    MODE -->|Reverb, default| REV["Reverb slot<br/>Time = size and decay together<br/>Modify = separate taps (min) to smeared wash (max)<br/>Freeze = sustained pad"]
    MODE -->|Delay| DEL["Delay line<br/>Time = delay time, changes crossfade (no pitch bend)<br/>Modify = feedback, max = hold<br/>Freeze = looping echo"]
    MODE -->|Slip| SLIP["Slip<br/>Time = window: short = pitch shift, long = trailing phrase<br/>Modify = -12 to +12 semitones, reverse left of noon<br/>Freeze = repeating tone"]
    REV --> OUT["To Tone"]
    DEL --> OUT
    SLIP --> OUT
```

Spread (`proto_spread`) and Stereo Width (`proto_stereo_width`): Spread Solo (`proto_spread_solo`) picks which channels Spread acts on (Wet, Both, Loop). On the wet: Reverb scatters its taps, Delay ping-pongs, and Slip pans smoothly. Width sets how far. Spread off keeps the input's stereo image.

### The reverb slot (listening build)

The listening build holds four reverbs. Release builds have only the first one, the 8-line.

```mermaid
flowchart LR
    IN["Wet input"] --> PD["Pre-delay<br/>proto_tune_rv_predelay"]
    PD --> A["8-line"]
    PD --> B["4-line"]
    PD --> C["Dattorro plate"]
    PD --> D["Diff FDN"]
    A --> XF{"Rev Algo<br/>proto_tune_reverb<br/>1024-tick crossfade"}
    B --> XF
    C --> XF
    D --> XF
    XF --> OUT["To Tone"]
    TYPE["Type<br/>proto_tune_rv_type<br/>Pedal, Room, Chamber, Hall, Plate, Spring, Shimmer"] -.-> VOICE["Voicing"]
    KNOBS["Size, Decay, Pre-delay, Hi Cut (Tail), Diffusion<br/>noon = the Type's own setting<br/>Reset Knobs: proto_tune_rv_reset"] -.-> VOICE
    VOICE -.-> A & B & C & D
```

- **All four run all the time** on the same input, so switching is instant and the new one already has its tail. Each is trimmed to the same loudness.
- **Type** is a starting voicing for whichever reverb is loaded. The five knobs move it from there; at noon (50%) a knob leaves the Type as it is.
- Hi Cut (Tail) is a cut inside the reverb's loop, so the tail gets darker as it decays. Clockwise is brighter.

## 6. Every control: where it acts and what to listen for

Ranges, defaults and readouts in real units are in the generated [CONTROLS.md](CONTROLS.md). This table says where each control sits in the diagrams above and what the spec asks for. A test checks every parameter is listed here.

| Control | Id | Section | Spec | Listen for |
|---|---|---|---|---|
| Input Trim | `input_trim` | 1 | Rule 12 | Level in, dry included, with a meter |
| Output Gain | `output_gain` | 1 | Milestone 1 | Level out; never over 0 dBFS |
| Mix | `proto_mix` | 1 | BEHAVIOUR: Routing, mix | Dry and effect both full at noon |
| Dry Kill | `proto_dry_kill` | 1 | BEHAVIOUR: Pedal options | No clean signal, even bypassed |
| Clock | `proto_clock` | 2 | BEHAVIOUR: Clock | Everything slower, lower and grittier together |
| Smooth | `proto_smooth` | 2 | BEHAVIOUR: Clock | Clock sweeps without steps |
| Ramp Clock | `proto_ramp_clock` | 2 | BEHAVIOUR: Pedal options | Clock bounces by itself |
| Ramp Mix | `proto_ramp_mix` | 2 | BEHAVIOUR: Pedal options | Mix bounces by itself |
| Sweep Top | `proto_ramp_sweep_top` | 2 | BEHAVIOUR: Pedal options | Off: the knob is the bottom of the bounce. On: the top |
| Ramp Speed | `proto_ramp_speed` | 2 | BEHAVIOUR: Pedal options | Bounce rate, same at any Clock |
| Ramp Shape | `proto_ramp_shape` | 2 | BEHAVIOUR: Pedal options | Triangle, Square, Sine, Random, Smooth Random, morphing between |
| Routing | `proto_routing` | 3 | BEHAVIOUR: Routing, mix | Only matters with the loop playing and the wet on |
| Level Balance | `proto_level_balance` | 3 | BEHAVIOUR: Routing, mix | Noon even; ends are wet only or loop only |
| Direct | `proto_direct_loop` | 3 | BEHAVIOUR: Pedal options | Clean loop beside the wet when the loop is routed in |
| Wet | `proto_wet_on` | 3 | BEHAVIOUR: Wet channel | Off: the wet stops; no old tail when back on |
| Trails | `proto_trails` | 3 | BEHAVIOUR: Pedal options | Wet off lets the tail ring out |
| Loop | `proto_loop_on` | 4 | BEHAVIOUR: Loop channel | Plays what just happened, at once |
| Overdub | `proto_loop_overdub` | 4 | BEHAVIOUR: Loop channel | Adds the clean input on top, never the wet |
| No Dub | `proto_loop_no_dub` | 4 | BEHAVIOUR: Pedal options | Overdub replaces the loop |
| Fade | `proto_loop_fade` | 4 | BEHAVIOUR: Pedal options | Each overdubbed pass keeps less |
| Half Loop | `proto_loop_half` | 4 | BEHAVIOUR: Loop channel | The loop holds half as much |
| Loop Mode | `proto_loop_mode` | 4 | BEHAVIOUR: Loop channel | Env, Tape, Stretch |
| Length | `proto_loop_length` | 4 | BEHAVIOUR: Loop channel | Loop length (Tape), slice size (Stretch, Env) |
| Loop Modify | `proto_loop_modify` | 4 | BEHAVIOUR: Loop channel | Speed (Tape), stretch (Stretch), sensitivity (Env) |
| Wet Mode | `proto_wet_mode` | 5 | BEHAVIOUR: Wet channel | Reverb, Delay, Slip; switching never clicks |
| Time | `proto_wet_time` | 5 | BEHAVIOUR: Wet channel | Size and decay, delay time, or Slip window |
| Wet Modify | `proto_wet_modify` | 5 | BEHAVIOUR: Wet channel | Smear, feedback, or Slip speed |
| Freeze | `proto_wet_freeze` | 5 | BEHAVIOUR: Wet channel | Holds the wet sound |
| Tone | `proto_tone` | 1, 5 | BEHAVIOUR: Wet channel (Delay) | Darker wet; the corner follows Clock |
| Spread | `proto_spread` | 4, 5 | BEHAVIOUR: Routing, mix, stereo | Per-mode stereo image |
| Spread On | `proto_spread_solo` | 4, 5 | BEHAVIOUR: Routing, mix, stereo | Spread on the wet, both, or the loop |
| Width | `proto_stereo_width` | 5 | BEHAVIOUR: Routing, mix, stereo | How far the wet's Spread pans |
| Rev Algo | `proto_tune_reverb` | 5 (listening build) | Issue 34 | Four reverbs to compare |
| Type | `proto_tune_rv_type` | 5 (listening build) | Issue 34 | Seven starting voicings |
| Size | `proto_tune_rv_size` | 5 (listening build) | Issue 34 | Room size in metres |
| Decay | `proto_tune_rv_decay` | 5 (listening build) | Issue 34 | Reverb time in seconds |
| Pre-delay | `proto_tune_rv_predelay` | 5 (listening build) | Issue 34 | Gap before the reverb starts |
| Hi Cut (Tail) | `proto_tune_rv_high_cut` | 5 (listening build) | Issue 34 | Tail darkens as it decays; clockwise brighter |
| Diffusion | `proto_tune_rv_diffusion` | 5 (listening build) | Issue 34 | Separate echoes to a smooth wash |
| Reset Knobs | `proto_tune_rv_reset` | 5 (listening build) | Issue 34 | The five reverb knobs back to noon |
| Fade Floor | `proto_tune_fade_floor` | 4 (listening build) | BEHAVIOUR: Pedal options | How much the bottom of Fade loses per pass |

## 7. Where the code and the spec differ

Found while writing this. Each one needs a decision: change the code, or change the spec.

1. **Loop length.** SPEC rule 9 says a maximum loop of 60 s. The code holds 64,000 ticks: about 33 s at the bottom Clock step, as BEHAVIOUR.md describes. BEHAVIOUR wins, so the code is right, but SPEC rule 9 should be updated to match.
2. **Parameter smoothing.** SPEC rule 5 says to smooth every continuous parameter over about 20 ms. Time, Modify and Length glide per **tick**, so their smoothing follows Clock: about 8 ms at the top step and about 260 ms at the bottom. Mix and Dry Kill glide over 20 ms in host time. Either the spec should say "follows Clock", or the glides should move to host time.
3. **Routing names.** SPEC's plugin table says "wet into loop, loop into wet, parallel". The code follows BEHAVIOUR.md (Input, Both, Loop). BEHAVIOUR wins; the SPEC table is out of date.
4. **What the looper captures.** BEHAVIOUR.md says it "keeps capturing the wet output". The code captures the input plus the wet. That matches the pedal manual (p. 41) as the code reads it, but the two documents should say the same thing.
5. **Per-channel level.** SPEC's plugin table lists a Level per channel. The code has Level Balance instead, as BEHAVIOUR.md describes. The SPEC table is out of date.
6. **Reverb tails at low Clock.** At the bottom Clock step the reverb's Time readout reaches about 700 s (see [CONTROLS.md](CONTROLS.md)), because the decay stretches with the Clock like everything else. Nothing in the spec limits it, and the spec's "tails end" test allows "the longest decay plus 1 s". Check by ear whether a tail that long is wanted.

## Keeping this in step with the code

- **CONTROLS.md is generated.** After changing a parameter, a range or a readout, regenerate it with the listening build:

  ```bash
  cmake --build Builds/review --target Tests && ./Builds/review/Tests "[.write-controls-doc]"
  ```

  A test fails if CONTROLS.md no longer matches the code, and says to run that command.
- **This file is hand-written.** A test fails if a parameter isn't mentioned in it, so a new control can't be added without saying here where it acts.
- When the code and the spec disagree, add it to section 7 instead of quietly changing either.
