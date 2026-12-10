#pragma once

#include "../../params/Params.h"

#ifndef TIMELOOPER_TUNING
    #define TIMELOOPER_TUNING 0
#endif

// The time-looper capsule's parameter table.
// PROTOTYPE IDs and ranges (playable prototype PR), not final.
namespace timelooper::param
{
using params::BoolParameter;
using params::FloatParameter;
using params::SteppedParameter;

inline constexpr FloatParameter mix { "proto_mix", "Mix", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetTime { "proto_wet_time", "Time", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetModify { "proto_wet_modify", "Modify", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter loopLength { "proto_loop_length", "Length", 0.0f, 100.0f, 60.0f, 1.0f, "%", 1 };
// One loop Modify knob, like the pedal: its meaning follows Loop Mode (Tape speed,
// Stretch amount, Env sensitivity). Default 69% = Tape 1x forward.
inline constexpr FloatParameter loopModify { "proto_loop_modify", "Modify", 0.0f, 100.0f, 69.0f, 1.0f, "%", 1 };
// How much of the loop each overdubbed pass keeps (pedal hidden option Fade, MIDI CC26).
// Default 100% = no fade.
inline constexpr FloatParameter loopFade { "proto_loop_fade", "Fade", 0.0f, 100.0f, 100.0f, 1.0f, "%", 1 };

// Options (the pedal's hidden options, pp. 14-17; MIDI CC27, CC28, CC29).
// Tone: hi-cut on the wet channel. 100% = open (no filter), lower = darker.
inline constexpr FloatParameter tone { "proto_tone", "Tone", 0.0f, 100.0f, 100.0f, 1.0f, "%", 1 };
// Level Balance: loop against wet. 50% = even (both at unity), 0% = wet only, 100% = loop only.
inline constexpr FloatParameter levelBalance { "proto_level_balance", "Balance", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
// Direct micro-loop: how much clean loop is heard beside the wet when the loop is routed
// into the wet. 0% = none (the loop is 100% wet, the pedal's default), 100% = unity.
inline constexpr FloatParameter directLoop { "proto_direct_loop", "Direct", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
// Stereo Width (CC24): how far Spread pans the wet channel.
inline constexpr FloatParameter stereoWidth { "proto_stereo_width", "Width", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
// Ramping (pp. 46-47): bounce speed (CC20) and waveform (CC25, five shapes that morph).
inline constexpr FloatParameter rampSpeed { "proto_ramp_speed", "Ramp Speed", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter rampShape { "proto_ramp_shape", "Ramp Shape", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };

inline constexpr SteppedParameter clock { "proto_clock", "Clock",
    { "2 kHz", "3 kHz", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "16 kHz", "24 kHz", "32 kHz", "48 kHz", "64 kHz" }, 11, 10, 1, true };
inline constexpr SteppedParameter wetMode { "proto_wet_mode", "Wet Mode", { "Reverb", "Delay", "Slip" }, 3, 0, 1 };
inline constexpr SteppedParameter routing { "proto_routing", "Routing", { "Input", "Both", "Loop" }, 3, 0, 1 };
// Same order as the pedal's loop toggle (MIDI manual CC23: Env, Tape, Stretch). Default Tape.
inline constexpr SteppedParameter loopMode { "proto_loop_mode", "Loop Mode", { "Env", "Tape", "Stretch" }, 3, 1, 1 };
// Spread Solo (p. 17, CC32: wet only, both, loop only): which channels Spread acts on.
inline constexpr SteppedParameter spreadSolo { "proto_spread_solo", "Spread On", { "Wet", "Both", "Loop" }, 3, 1, 1 };

inline constexpr BoolParameter wetFreeze { "proto_wet_freeze", "Freeze", false, 1 };
inline constexpr BoolParameter loopOn { "proto_loop_on", "Loop", false, 1 };
// Records the clean input on top of the playing loop (pedal: hold the loop footswitch, MIDI
// CC106). Armed, doing nothing, while the loop is not playing.
inline constexpr BoolParameter loopOverdub { "proto_loop_overdub", "Overdub", false, 1 };
// Overdubbing replaces the loop instead of adding to it (pedal dip switch, MIDI CC77).
inline constexpr BoolParameter loopNoDub { "proto_loop_no_dub", "No Dub", false, 1 };
// The wet channel's on/off (pedal: left footswitch, MIDI CC102). On by default.
inline constexpr BoolParameter wetOn { "proto_wet_on", "Wet", true, 1 };
// Dip switches (pp. 44-45; MIDI CC74, CC75) and the Loop Length toggle (p. 17; CC33).
// Trails: switching the wet off lets its tail ring out instead of cutting it.
inline constexpr BoolParameter trails { "proto_trails", "Trails", false, 1 };
// Dry Kill: no clean signal at the output, even with the plugin bypassed.
inline constexpr BoolParameter dryKill { "proto_dry_kill", "Dry Kill", false, 1 };
// Half Loop: the always-listening loop holds half as much (like the first-generation pedal).
inline constexpr BoolParameter loopHalf { "proto_loop_half", "Half Loop", false, 1 };
// Ramping dip switches (CC63, CC66, CC67): bounce Clock, bounce Mix. Sweep Top on = the
// knob's setting is the top of the bounce; off (the pedal's default) = the bottom.
inline constexpr BoolParameter rampClock { "proto_ramp_clock", "Ramp Clock", false, 1 };
inline constexpr BoolParameter rampMix { "proto_ramp_mix", "Ramp Mix", false, 1 };
inline constexpr BoolParameter rampSweepTop { "proto_ramp_sweep_top", "Sweep Top", false, 1 };
// Spread (pp. 36-39, dip switch CC73): each mode makes its own stereo image.
inline constexpr BoolParameter spread { "proto_spread", "Spread", false, 1 };
// Smooth (p. 21, dip switch CC78): Clock sweeps continuously instead of in its 11 steps.
inline constexpr BoolParameter smooth { "proto_smooth", "Smooth", false, 1 };

#if TIMELOOPER_TUNING
// PROTOTYPE-ONLY tuning knob (Tuning panel): how much the loop loses per overdubbed pass at
// the bottom of Fade. Once chosen by ear, its value replaces Looper::defaultFloorDb and this
// parameter is deleted.
inline constexpr FloatParameter tuneFadeFloor { "proto_tune_fade_floor", "Fade Floor", -24.0f, -1.0f, -14.0f, 0.5f, "dB", 1 };
// PROTOTYPE-ONLY (issue #34): which reverb plays in the reverb slot, for A/B listening.
// Labels follow the slot's list (ReverbSlot.h, checked there). Release builds play the
// first one and have no such parameter.
inline constexpr SteppedParameter tuneReverb { "proto_tune_reverb", "Rev Algo", { "8-line", "4-line", "Dattorro", "Diff FDN" }, 4, 0, 1 };
// PROTOTYPE-ONLY (issue #34): reverb type and voicing knobs. A type is a starting voicing
// for whichever reverb is loaded (reverbs/ReverbTypes.h, labels checked there); each knob
// at 50% leaves the type as it is.
inline constexpr SteppedParameter tuneReverbType { "proto_tune_rv_type", "Type", { "Pedal", "Room", "Chamber", "Hall", "Plate", "Spring", "Shimmer" }, 7, 3, 1 };
inline constexpr FloatParameter tuneReverbSize { "proto_tune_rv_size", "Size", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbDecay { "proto_tune_rv_decay", "Decay", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbPreDelay { "proto_tune_rv_predelay", "Pre-delay", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
// Hi Cut (Tail): a high cut inside the reverb's loop, so highs fade faster as the tail
// goes on. Clockwise is brighter (the cut moves up). Was Damping (darker clockwise).
inline constexpr FloatParameter tuneReverbHighCut { "proto_tune_rv_high_cut", "Hi Cut (Tail)", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbDiffusion { "proto_tune_rv_diffusion", "Diffusion", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr std::array floats { &mix, &wetTime, &wetModify, &loopLength, &loopModify, &loopFade, &tone, &levelBalance, &directLoop, &stereoWidth, &rampSpeed, &rampShape, &tuneFadeFloor,
    &tuneReverbSize, &tuneReverbDecay, &tuneReverbPreDelay, &tuneReverbHighCut, &tuneReverbDiffusion };
#else
inline constexpr std::array floats { &mix, &wetTime, &wetModify, &loopLength, &loopModify, &loopFade, &tone, &levelBalance, &directLoop, &stereoWidth, &rampSpeed, &rampShape };
#endif
#if TIMELOOPER_TUNING
inline constexpr std::array stepped { &clock, &wetMode, &routing, &loopMode, &spreadSolo, &tuneReverb, &tuneReverbType };
#else
inline constexpr std::array stepped { &clock, &wetMode, &routing, &loopMode, &spreadSolo };
#endif
#if TIMELOOPER_TUNING
// PROTOTYPE-ONLY: Reset Knobs, a trigger. Turning it on (the panel button, a learned MIDI
// button, automation) puts the five reverb knobs back to the middle, and the plugin turns it
// straight off again (PluginProcessor::applyReverbReset), so it works with the window closed.
inline constexpr BoolParameter tuneReverbReset { "proto_tune_rv_reset", "Reset Knobs", false, 1 };
inline constexpr std::array bools { &wetOn, &wetFreeze, &loopOn, &loopOverdub, &loopNoDub, &trails, &dryKill, &loopHalf, &spread, &smooth, &rampClock, &rampMix, &rampSweepTop,
    &tuneReverbReset };
#else
inline constexpr std::array bools { &wetOn, &wetFreeze, &loopOn, &loopOverdub, &loopNoDub, &trails, &dryKill, &loopHalf, &spread, &smooth, &rampClock, &rampMix, &rampSweepTop };
#endif
}
