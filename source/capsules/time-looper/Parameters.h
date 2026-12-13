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

inline constexpr FloatParameter mix { "mix", "Mix", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetTime { "wet_time", "Time", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetModify { "wet_modify", "Modify", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter loopLength { "loop_length", "Length", 0.0f, 100.0f, 60.0f, 1.0f, "%", 1 };
// One loop Modify knob, like the pedal: its meaning follows Loop Mode (Tape speed,
// Stretch amount, Env sensitivity). Default 69% = Tape 1x forward.
inline constexpr FloatParameter loopModify { "loop_modify", "Modify", 0.0f, 100.0f, 69.0f, 1.0f, "%", 1 };
// How much of the loop each overdubbed pass keeps (pedal hidden option Fade, MIDI CC26).
// Default 100% = no fade.
inline constexpr FloatParameter loopFade { "loop_fade", "Fade", 0.0f, 100.0f, 100.0f, 1.0f, "%", 1 };

// Options (the pedal's hidden options, pp. 14-17; MIDI CC27, CC28, CC29).
// Tone: hi-cut on the wet channel. 100% = open (no filter), lower = darker.
inline constexpr FloatParameter tone { "tone", "Tone", 0.0f, 100.0f, 100.0f, 1.0f, "%", 1 };
// Level Balance: loop against wet. 50% = even (both at unity), 0% = wet only, 100% = loop only.
inline constexpr FloatParameter levelBalance { "level_balance", "Balance", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
// Direct micro-loop: how much clean loop is heard beside the wet when the loop is routed
// into the wet. 0% = none (the loop is 100% wet, the pedal's default), 100% = unity.
inline constexpr FloatParameter directLoop { "direct_loop", "Direct", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };
// Stereo Width (CC24): how far Spread pans the wet channel. Default max, as the pedal (p. 14).
inline constexpr FloatParameter stereoWidth { "stereo_width", "Width", 0.0f, 100.0f, 100.0f, 1.0f, "%", 1 };
// Ramping (pp. 46-47): bounce speed (CC20) and waveform (CC25, five shapes that morph).
inline constexpr FloatParameter rampSpeed { "ramp_speed", "Ramp Speed", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter rampShape { "ramp_shape", "Ramp Shape", 0.0f, 100.0f, 0.0f, 1.0f, "%", 1 };

inline constexpr SteppedParameter clock { "clock", "Clock",
    { "2 kHz", "3 kHz", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "16 kHz", "24 kHz", "32 kHz", "48 kHz", "64 kHz" }, 11, 10, 1, true };
inline constexpr SteppedParameter wetMode { "wet_mode", "Wet Mode", { "Reverb", "Delay", "Slip" }, 3, 0, 1 };
inline constexpr SteppedParameter routing { "routing", "Routing", { "Input", "Both", "Loop" }, 3, 0, 1 };
// Same order as the pedal's loop toggle (MIDI manual CC23: Env, Tape, Stretch). Default Tape.
inline constexpr SteppedParameter loopMode { "loop_mode", "Loop Mode", { "Env", "Tape", "Stretch" }, 3, 1, 1 };
// Spread Solo (p. 17, CC32: wet only, both, loop only): which channels Spread acts on.
inline constexpr SteppedParameter spreadSolo { "spread_solo", "Spread On", { "Wet", "Both", "Loop" }, 3, 1, 1 };

inline constexpr BoolParameter wetFreeze { "wet_freeze", "Freeze", false, 1 };
inline constexpr BoolParameter loopOn { "loop_on", "Loop", false, 1 };
// Records the clean input on top of the playing loop (pedal: hold the loop footswitch, MIDI
// CC106). Armed, doing nothing, while the loop is not playing.
inline constexpr BoolParameter loopOverdub { "loop_overdub", "Overdub", false, 1 };
// Overdubbing replaces the loop instead of adding to it (pedal dip switch, MIDI CC77).
inline constexpr BoolParameter loopNoDub { "loop_no_dub", "No Dub", false, 1 };
// The wet channel's on/off (pedal: left footswitch, MIDI CC103). On by default.
inline constexpr BoolParameter wetOn { "wet_on", "Wet", true, 1 };
// Dip switches (pp. 44-45; MIDI CC75 Trails, CC74 Dry Kill) and the Loop Length toggle (p. 17; CC33).
// Trails: switching the wet off lets its tail ring out instead of cutting it.
inline constexpr BoolParameter trails { "trails", "Trails", false, 1 };
// Dry Kill: no clean signal at the output, even with the plugin bypassed.
inline constexpr BoolParameter dryKill { "dry_kill", "Dry Kill", false, 1 };
// Half Loop: the always-listening loop holds half as much (like the first-generation pedal).
inline constexpr BoolParameter loopHalf { "loop_half", "Half Loop", false, 1 };
// Ramping dip switches: bounce Clock (CC63), bounce Mix (no pedal CC; midi-map.json assigns
// one), Sweep Top (CC67, the MIDI manual's B/T). Sweep Top on = the
// knob's setting is the top of the bounce; off (the pedal's default) = the bottom.
inline constexpr BoolParameter rampClock { "ramp_clock", "Ramp Clock", false, 1 };
inline constexpr BoolParameter rampMix { "ramp_mix", "Ramp Mix", false, 1 };
inline constexpr BoolParameter rampSweepTop { "ramp_sweep_top", "Sweep Top", false, 1 };
// Spread (pp. 36-39, dip switch CC73): each mode makes its own stereo image.
inline constexpr BoolParameter spread { "spread", "Spread", false, 1 };
// Smooth (p. 21, dip switch CC78): Clock sweeps continuously instead of in its 11 steps.
inline constexpr BoolParameter smooth { "smooth", "Smooth", false, 1 };
// Reset All (the pedal's hidden "reset all", p. 14): on = held. Held for a second (the page
// button, an assigned MIDI button, automation), every parameter goes back to its default,
// except Output Gain and Input Trim; MIDI mappings and loop and wet audio are kept. The
// plugin does it on the audio thread and turns this straight off again
// (PluginProcessor::applyResetAll). A shorter hold does nothing.
inline constexpr BoolParameter resetAll { "reset_all", "Reset All", false, 1 };

#if TIMELOOPER_TUNING
// PROTOTYPE-ONLY tuning knob (Tuning panel): how much the loop loses per overdubbed pass at
// the bottom of Fade. Once chosen by ear, its value replaces Looper::defaultFloorDb and this
// parameter is deleted.
inline constexpr FloatParameter tuneFadeFloor { "fade_floor", "Fade Floor", -24.0f, -1.0f, -14.0f, 0.5f, "dB", 1 };
// PROTOTYPE-ONLY (issue #34): which reverb plays in the reverb slot, for A/B listening.
// Labels follow the slot's list (ReverbSlot.h, checked there). Release builds play the
// first one and have no such parameter.
inline constexpr SteppedParameter tuneReverb { "reverb_algo", "Rev Algo", { "8-line", "4-line", "Dattorro", "Diff FDN" }, 4, 0, 1 };
// PROTOTYPE-ONLY (issue #34): reverb type and voicing knobs. A type is a starting voicing
// for whichever reverb is loaded (reverbs/ReverbTypes.h, labels checked there); each knob
// at 50% leaves the type as it is.
inline constexpr SteppedParameter tuneReverbType { "reverb_type", "Type", { "Pedal", "Room", "Chamber", "Hall", "Plate", "Spring", "Shimmer" }, 7, 3, 1 };
inline constexpr FloatParameter tuneReverbSize { "reverb_size", "Size", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbDecay { "reverb_decay", "Decay", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbPreDelay { "reverb_predelay", "Pre-delay", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
// Hi Cut (Tail): a high cut inside the reverb's loop, so highs fade faster as the tail
// goes on. Clockwise is brighter (the cut moves up). Was Damping (darker clockwise).
inline constexpr FloatParameter tuneReverbHighCut { "reverb_high_cut", "Hi Cut (Tail)", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter tuneReverbDiffusion { "reverb_diffusion", "Diffusion", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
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
inline constexpr BoolParameter tuneReverbReset { "reverb_reset", "Reset Knobs", false, 1 };
inline constexpr std::array bools { &wetOn, &wetFreeze, &loopOn, &loopOverdub, &loopNoDub, &trails, &dryKill, &loopHalf, &spread, &smooth, &rampClock, &rampMix, &rampSweepTop,
    &resetAll, &tuneReverbReset };
#else
inline constexpr std::array bools { &wetOn, &wetFreeze, &loopOn, &loopOverdub, &loopNoDub, &trails, &dryKill, &loopHalf, &spread, &smooth, &rampClock, &rampMix, &rampSweepTop,
    &resetAll };
#endif
}
