# Time Looper: how it works

A functional overview of the signal path, the Clock and the looper, as the code does it today. Not every detail. Each control's range and readouts: [CONTROLS.md](CONTROLS.md). Where the code differs from the spec: [SPEC-DIFFERENCES.md](SPEC-DIFFERENCES.md).

## Signal path

Two rates. The **host** side runs at the DAW's sample rate. The **tick domain** runs at the Clock rate, 1.95 to 62.5 kHz. The dry signal stays on the host side.

```mermaid
flowchart TB
    IN["Input<br/>mono is copied to both sides"] --> TRIM["Input Trim<br/>meter reads after it"]
    TRIM --> DRY["Dry"]
    TRIM --> SHIN["Into the tick domain<br/>current host sample, no filter"]

    subgraph TICK["Tick domain: once per tick"]
        direction TB
        SHIN --> LOOPER["Looper<br/>records input + last tick's wet"]
        SHIN --> SENDS["Routing sends"]
        LOOPER -- loop --> SENDS
        SENDS --> GATE["Wet on/off"]
        GATE --> WET["Wet mode<br/>Reverb, Delay or Slip"]
        WET --> TONE["Tone<br/>two one-pole lowpasses"]
        TONE --> SOFT["Soft clip"]
        SOFT -- "wet, next tick" --> LOOPER
        SOFT --> BAL["Level Balance"]
        LOOPER -- "loop, unless routed into the wet<br/>(Direct lets some through)" --> BAL
    end

    BAL --> SHOUT["Out of the tick domain<br/>last tick's output, held"]
    SHOUT --> MIX["Mix"]
    DRY --> DK["Dry Kill"] --> MIX
    MIX --> OUTG["Output Gain"] --> SAFE["Safety clip"] --> OUT["Output, stereo"]
```

| Stage | What it does |
|---|---|
| Input Trim | Gain on everything, dry included. The meter reads after it. |
| Into the tick domain | Each tick takes the current host sample. No anti-alias filter. |
| Out of the tick domain | Each host sample takes the last tick's output. No smoothing filter. |
| Mix | Dry gain = 2 x (1 - Mix), effect gain = 2 x Mix, each capped at 1, so both are 1 at noon. Moves glide over 20 ms. |
| Dry Kill | Takes the dry gain to 0 over 20 ms. Also applies while the plugin is bypassed. |
| Level Balance | Wet gain = 2 x (1 - Balance), loop gain = 2 x Balance, each capped at 1. 0% = wet only, 100% = loop only. |
| Soft clip (wet) | Near-linear at normal levels; keeps the wet under 0 dBFS. |
| Safety clip (output) | Keeps the output under 0 dBFS; nothing below its knee changes. |

## Routing

Routing (Input, Both, Loop) only applies while the loop is playing **and** the wet is on. Otherwise the wet gets the input. Changes crossfade over 256 ticks.

| Routing | Into the wet | Loop at the output |
|---|---|---|
| Input | Input | All of it |
| Both | Input + loop | Only Direct's share |
| Loop | Loop | Only Direct's share |

- **Direct**: how much of a routed loop is also heard directly, 0 to 100%.
- **Wet off**: nothing new goes into the wet. Its output fades over 256 ticks and the wet is then cleared. With **Trails** on, the output stays up and the tail rings out.
- **Wet mode switch**: fades out over 256 ticks, switches, fades in. The mode switched away from is cleared.

## Clock

```mermaid
flowchart TB
    KNOB["Clock<br/>11 steps named 2 to 64 kHz"] --> RATE
    SMOOTH["Smooth"] --> RATE
    RAMP["Ramping<br/>on host samples, steps every 32"] -. "bounces Clock and Mix" .-> RATE
    RATE["Tick rate<br/>step name x 0.977, top step 62.5 kHz<br/>Smooth on: between steps, geometric"] --> TC["TickClock<br/>fractional phase against the host sample count"]
    TC --> TICKS["0, 1 or 2 ticks per host sample"]
```

- Steps: 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64 kHz by name; each runs at x 0.977.
- Smooth off: the knob snaps to the nearest step. Smooth on: any position between steps, moving geometrically (evenly in pitch).
- Every buffer, delay, loop length, window and filter corner in the tick domain is counted in ticks, so all of them scale with the Clock.
- Not on the Clock: the dry path, Input Trim, Mix, Dry Kill, Output Gain and the Ramping speed.
- Time, Modify and Length glide per tick (1/512 of the way each tick), so their glide time scales with the Clock too.

## Looper

One buffer of 64,000 ticks: 1.02 s at the top step, 32.8 s at the bottom. Half Loop halves it.

```mermaid
stateDiagram-v2
    [*] --> Listening
    Listening --> Waiting: Loop on, not enough audio yet
    Waiting --> Playing: enough audio
    Listening --> Playing: Loop on
    Playing --> Overdubbing: Overdub on
    Overdubbing --> Playing: Overdub off
    Playing --> Listening: Loop off
    Overdubbing --> Listening: Loop off
```

| State | What happens |
|---|---|
| Listening | Records input + wet into the buffer, all the time. Overdub on does nothing here. |
| Waiting | Loop is on, but there isn't a full Length (Tape) or one slice (Stretch, Env) of audio yet. Keeps recording. |
| Playing | Plays a snapshot of the buffer. Recording stops. |
| Overdubbing | Adds the clean input (not the wet) where the loop is playing. Fade: each pass keeps less. No Dub: replaces instead of adding. |
| Loop off | Fades out, then recording resumes. |

| Loop mode | Length | Modify |
|---|---|---|
| Tape | The loop: the last Length of the buffer | Speed and direction in zones: Rev 4x, 2x, 1x, 0.5x, then 0.5x, 1x, 2x, 4x. Pitch follows speed |
| Stretch | Grain size | How fast grains move through the loop: none, 1.5x, 2x, 4x, stalled at noon, either direction. Grains play at normal speed |
| Env | Slice size | Threshold of the input detector. Above it the current slice repeats, then the loop carries on from where it stopped |

Mode changes fade out, restart at the same position and fade in. Loop boundaries and grain switches have short fades.

## Wet channel

| Mode | Time | Modify | Freeze |
|---|---|---|---|
| Reverb | Size and decay together | Smear: separate taps to a wash | Input to the reverb is cut |
| Delay | Delay length; a change crossfades between read points | Feedback 0 to 1, soft-clipped in the loop | Input cut, feedback 1 |
| Slip | Window length | Speed in semitone steps, reverse left of noon | Writing stops; the held window keeps playing |

**Spread** (on the wet, the loop or both, set by Spread On) and **Width**: Reverb scatters its taps, Delay ping-pongs, Slip pans. On the loop: Tape plays forward on the right and reversed on the left, Stretch pans slowly, Env pans while a slice repeats.

### Reverb slot (listening build)

Release builds have one reverb, the 8-line. The listening build runs four side by side.

```mermaid
flowchart TB
    IN["Wet input"] --> FZ["Freeze cuts the input"] --> PD["Pre-delay"]
    PD --> SUM(("+"))
    SH["Shimmer type: octave-up output fed back"] -.-> SUM
    SUM --> A["8-line"] & B["4-line"] & C["Dattorro"] & D["Diff FDN"]
    A & B & C & D --> XF["Selected one heard<br/>equal-power crossfade, 1024 ticks"]
    XF --> SP["Spring type: spring blended in"] --> ER["Early reflections"] --> OUT["To Tone"]
```

- All four reverbs get the same input every tick, so a switch is instant. Each is trimmed to the same level.
- **Type** sets a starting voicing. Size, Decay, Pre-delay, Hi Cut (Tail) and Diffusion move it from there; at 50% a knob leaves the Type as it is. **Reset Knobs** puts all five back to 50%.
