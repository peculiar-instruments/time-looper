# Reference pedal: how it works

What we know about the reference pedal's architecture, written from its public user manual only. No firmware, no teardown, no copied artwork or layout (see CONTRIBUTING rule 6 and SPEC rule 15). Where the manual is silent we say so. We don't fill the gap with guesses about the internals.

The v1 behaviour checklist (PR 16, `docs/BEHAVIOUR.md`) is the contract. This page explains the shape behind it.

## The big picture

The pedal is not a reverb pedal. It is two processing channels that share one clock and can feed each other:

```
            ┌──────────────── Clock (sample rate for both channels) ───────────────┐
            │                                                                      │
 input ──┬──┴─► Wet channel  (Reverb | Delay | Slip)  ──┬──► mix ──► output
         │                                              │
         └────► Micro-looper (Env | Tape | Stretch) ◄───┘  (always listening)
                       │
                       └──► (routing) ──► Wet channel, or straight to the mix
```

Reverb is one of the three Wet channel modes, so it is one component of one channel.

## Clock

- One control sets the sample rate that both channels run at.
- On the Wet channel it trades quality against time: lower settings give longer times with more aliasing and downsampling grit.
- On the looper it sets the loop length and resolution.
- Halving the clock (the manual's example is 64k to 32k) runs both channels at half speed.

Our design keeps this as the single central clock (PR 11 principles, issue #8).

## Wet channel

Each mode has two main controls, **Time** and **Modify**.

| Mode | Time | Modify | Character, per the manual |
|---|---|---|---|
| Reverb | Decay and size together | Smear | A dense cluster of echoes that can be smudged into a haze |
| Delay | Delay time (moving it does not pitch-bend existing echoes) | Feedback (at max the repeats pile up like a looper) | Clean repeats |
| Slip | Sampling size (low acts like a pitch shifter, high gives harmonised phrases) | Playback speed and direction, in semitone steps | Pitch and time smear |

Hidden options that touch the Wet channel:
- **Tone**: a high-cut filter on the Wet algorithms.
- **Spread / stereo width**: pans the Wet output; in Reverb the echoes scatter across the stereo field.
- **Spread solo**: applies spread to one channel only.
- **Sync**: when the Wet channel is synced to the looper, Time moves in rhythmic steps (post-v1 for us, per PR 16).

What the manual does **not** tell us about the reverb: the topology, the number of delay lines, the diffusion structure, the damping curve or the modulation. We design those ourselves and voice them by ear (see [EFFECTS-QUALITY.md](EFFECTS-QUALITY.md)). "Dense cluster of echoes" plus a Smear control suggests a diffusion-heavy design, and we treat that as a listening target, not as a fact about the internals.

## Micro-looper channel

| Mode | Length | Modify |
|---|---|---|
| Env | Slice size | Input detector sensitivity: when sound is detected, the current slice repeats |
| Tape | Shortens the loop | Playback speed and direction, in octave steps |
| Stretch | Slice size | Stretch amount and direction; at noon the loop freezes on the current slice |

- The looper is always listening, even when bypassed. It records, plays and overdubs, and never fully stops.
- It records whatever the Wet channel outputs.

## Routing

A three-way toggle picks what the Wet channel processes. It only matters when both channels are on:
1. Input only
2. Input plus micro-looper
3. Micro-looper only

By default, looper audio sent through the Wet channel comes out 100% wet. A hidden option ("direct micro-loop") blends some clean loop back in.

## Source

The public MkII user manual, published by the pedal's maker on their website. Paraphrased here, not copied.
