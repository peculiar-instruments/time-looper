# Effects quality: how we build and voice effects

The method for getting every effect in this project (reverb first, then delay, slip and the looper modes) to a standard we are happy to put our name on. The reverb is the worked example. The same steps apply to each effect.

Related: [REFERENCE.md](REFERENCE.md) (what the reference pedal does), `docs/BEHAVIOUR.md` (v1 checklist, PR 16), `docs/ENGINE.md` (capsule engine, PR 18), issue #13 and PR 15 (reverb lab, parked until after v1), issue #17 (shared tooling).

## Principles

1. **No compromise on sound.** An effect ships when both contributors have signed it off by ear against a dry reference. Passing the automated tests is not enough on its own.
2. **Humans voice, code serves.** Agents write the DSP plumbing, the safety tests and the tooling. The numbers that decide the sound (delay lengths, diffusion, damping, modulation, curves) are chosen by people listening, and the reason for each choice is recorded.
3. **Dry first.** Before judging an effect, know the dry signal well. Every listening render starts with the dry signal alone, then brings the effect in gradually, so the ear always has a reference.
4. **Start from proven, documented designs.** Begin from a published topology we understand, not a black box. Change one thing at a time and compare.
5. **Same input, same settings, every time.** Renders are deterministic, so a change in sound comes from a change in the code or the voicing, never from the test.
6. **v1 scope holds.** For v1 the user-facing reverb controls are the reference pedal's: Time, Modify (smear), Tone, Spread, Mix. Everything else on this page is internal voicing or tooling, not new user controls.

## Reverb parameters in plain language

Most reverbs, ours included, are built from the same handful of ideas. Knowing them is what makes tuning possible.

| Parameter | What it does | What you hear when it's wrong |
|---|---|---|
| **Pre-delay** | Gap between the dry sound and the start of the reverb (0 to ~100 ms) | Too short: the dry sound gets muddy. Too long: an obvious slap echo |
| **Size** | Lengths of the internal delay lines, so the spacing of reflections | Too small: boxy or metallic. Too big: grainy, separate echoes |
| **Decay (RT60)** | Time for the tail to fall 60 dB | Too long: chords smear into each other. Too short: dead |
| **Diffusion** | How fast echoes multiply into a smooth wash. On our pedal this is close to what "smear" means | Too low: grainy, flutter, separate repeats. Too high: smeared transients, a "phasey" sound |
| **Density** | How many echoes per second in the tail | Too low: graininess on percussive sounds |
| **Damping (high and low)** | How much faster highs (or lows) die than mids, per pass through the loop | Too little: harsh, metallic ring. Too much: dull and woolly |
| **Tone / EQ** | Filter on the wet output only (the pedal's Tone is a high-cut) | Wet fights the dry in the same frequency band |
| **Modulation (rate, depth)** | Slow wobble of delay-line lengths, which breaks up ringing resonances | Too little: metallic ringing on sustained notes. Too much: audible chorus or pitch wobble |
| **Early / late balance** | Level of the first distinct reflections against the diffuse tail | Too much early: sounds like a small room. Too little: the reverb floats away from the source |
| **Stereo width / spread** | How different the left and right tails are | Too narrow: mono-ish. Too wide or phase-inverted: collapses badly in mono |
| **Mix (wet/dry)** | Balance with the dry signal | Judge only with a matched-loudness dry comparison (see below) |
| **Freeze** | Holds the tail indefinitely by stopping new input and setting feedback to 1 | Clicks on entry or exit, slow energy loss or build-up |

## Algorithm options

| Family | Sound | Cost | Fit for us |
|---|---|---|---|
| Schroeder / Moorer / Freeverb (parallel combs plus series allpasses) | Usable but metallic and dated; easy to hear the structure | Very low | Teaching reference only |
| Dattorro / Griesinger plate (input allpass diffusers, then a figure-eight tank with modulated delays) | Lush, smooth, classic; fairly fixed character | Low | Strong candidate; well documented; used by the Mutable Instruments modules |
| Feedback delay network (FDN, 8 or 16 lines, orthogonal mixing matrix, input diffusion) | Modern, dense and smooth; very tunable; scales to any size | Low to medium | Strong candidate; PR 15 already prototypes an 8-line version |
| Convolution | A real space, exactly | High, and adds latency | Ruled out: no freeze or smear, and we target zero latency |

The family matters less than the voicing. A well-tuned plate beats a badly tuned FDN. We prototype both the plate and the FDN through the same pipeline and choose by ear.

## Open-source references

We may read these, learn from them, and (where the licence allows) start from their code. Each one is licence-compatible with our AGPLv3 if we keep its copyright and licence notice.

| Source | What it is | Licence | Notes |
|---|---|---|---|
| Mutable Instruments Clouds, Rings, Elements (`pichenettes/eurorack`) | Dattorro/Griesinger-style reverb: 4 input allpass diffusers, two cross-coupled loops with allpasses, modulated long delays and one-pole damping. Exposes amount, input gain, time, diffusion, damping | MIT (code) | Small, clear, proven on hardware. Tuned for embedded use: 16-bit delay storage and fixed sample rates, so we would use float storage and scale lengths to the host rate. Verify the licence on the exact files we use |
| Cloud Seed (`ValdemarOrn/CloudSeed`) | Algorithmic reverb with a large set of exposed internal parameters (multitap early section, diffuser stages, delay lines, damping, modulation) | MIT | Good model for a voicing panel: shows almost every internal knob |
| Dattorro, "Effect Design Part 1" (J. Audio Eng. Soc., 1997) | The original plate topology with published delay lengths and coefficients | Paper | Primary reference for the plate |
| Freeverb (Jezar) | Schroeder/Moorer reverb | Public domain | Teaching reference |

Rules: no code from closed products, no firmware, nothing whose licence we haven't checked. Any copied code keeps its notice and is listed in a `THIRD_PARTY.md`.

## Two layers per effect

Each effect in a capsule (see `docs/ENGINE.md`) has two layers:

1. **Performance controls.** What the user sees. For v1 these match the reference pedal (Time, Modify, Tone, Spread, Mix). Each one is a **macro** that moves several internal values along hand-tuned curves. For example, Time moves size and decay together.
2. **Voicing parameters.** The internal values: delay lengths, diffuser coefficients, damping frequencies, modulation rate and depth, early/late balance, stereo projection, and the macro curves themselves. They live in a version-controlled tuning file per effect, not scattered as constants in code.

A **voicing panel** is a developer-only view (hidden in release builds) that exposes every voicing parameter live, with A/B snapshots and "save to tuning file". This is how we put our own hands on the sound. It is shared tooling (issue #17), not part of the v1 user interface.

## Listening pipeline

The same pipeline for every effect and every voicing change:

1. **Dry reference set.** A small fixed set of dry sources, the same for every comparison:
   - Clean piano: sustained chords, a sparse melody, and a single staccato note (tests transients, sustain, and the tail in silence).
   - A synth pluck and a sustained pad (the project's main use case: modular synth).
   - A drum transient (snare or click), which exposes graininess and flutter.
   - A sine burst at a few pitches, which exposes metallic ringing.

   Piano candidate: Salamander Grand Piano (48 kHz / 24-bit, CC BY 3.0, attribution required). Render the phrases once, record the settings and the attribution next to them, and keep large files out of git (link them, per CONTRIBUTING).
2. **Render** the dry source through the effect at fixed settings, wet-only, with a long enough tail (`tools/render` from SPEC, or the PR 15 lab renderer until that exists).
3. **Build the listening file** with `scripts/listen/mix_ramp.py`. It puts the dry signal on its own first, then rolls the wet in gradually up to the target mix, holds it, and then plays wet-only, so the ear always starts from the reference. It can also write a stepped version (0%, 10%, 20%, 35%, 50% wet) and a loudness-matched dry/mixed A/B, so "louder" isn't mistaken for "better".
4. **Listen and note.** Both contributors listen on the same files. Write notes as reasons ("ringing around 2 kHz on the sine burst, more damping"), not just as ratings.
5. **Change one voicing value, re-render, compare.** Keep the before and after snapshots.
6. **Sign off.** When both are happy, commit the tuning file with a short note of what was listened to and why the values were chosen.

Objective checks run alongside, but never replace, the ear: decay by band, echo density, mono fold-down, stereo correlation, peak and headroom, stability at extreme settings, CPU (the SPEC CI tests and the PR 15 measurements).

## Order of work

1. Agree this method (this PR).
2. Gather the dry reference set and its licences.
3. Build the voicing panel and tuning file support as shared tooling (#17).
4. Prototype plate and FDN through the pipeline. Pick one by ear.
5. Voice the reverb to sign-off, then map the pedal's Time/Modify/Tone/Spread onto it.
6. Repeat for Delay, Slip and the looper modes.

Steps 3 and 4 reuse the parked reverb lab (#13, PR 15) where it helps. They don't restart it from scratch.
