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

inline constexpr SteppedParameter clock { "proto_clock", "Clock",
    { "2 kHz", "3 kHz", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "16 kHz", "24 kHz", "32 kHz", "48 kHz", "64 kHz" }, 11, 10, 1 };
inline constexpr SteppedParameter wetMode { "proto_wet_mode", "Wet Mode", { "Reverb", "Delay", "Slip" }, 3, 0, 1 };
inline constexpr SteppedParameter routing { "proto_routing", "Routing", { "Input", "Both", "Loop" }, 3, 0, 1 };
// Same order as the pedal's loop toggle (MIDI manual CC23: Env, Tape, Stretch). Default Tape.
inline constexpr SteppedParameter loopMode { "proto_loop_mode", "Loop Mode", { "Env", "Tape", "Stretch" }, 3, 1, 1 };

inline constexpr BoolParameter wetFreeze { "proto_wet_freeze", "Freeze", false, 1 };
inline constexpr BoolParameter loopOn { "proto_loop_on", "Loop", false, 1 };
// Records the clean input on top of the playing loop (pedal: hold the loop footswitch, MIDI
// CC106). Armed, doing nothing, while the loop is not playing.
inline constexpr BoolParameter loopOverdub { "proto_loop_overdub", "Overdub", false, 1 };
// Overdubbing replaces the loop instead of adding to it (pedal dip switch, MIDI CC77).
inline constexpr BoolParameter loopNoDub { "proto_loop_no_dub", "No Dub", false, 1 };

#if TIMELOOPER_TUNING
// PROTOTYPE-ONLY tuning knob (Tuning panel): how much the loop loses per overdubbed pass at
// the bottom of Fade. Once chosen by ear, its value replaces Looper::defaultFloorDb and this
// parameter is deleted.
inline constexpr FloatParameter tuneFadeFloor { "proto_tune_fade_floor", "Fade Floor", -24.0f, -1.0f, -14.0f, 0.5f, "dB", 1 };
inline constexpr std::array floats { &mix, &wetTime, &wetModify, &loopLength, &loopModify, &loopFade, &tuneFadeFloor };
#else
inline constexpr std::array floats { &mix, &wetTime, &wetModify, &loopLength, &loopModify, &loopFade };
#endif
inline constexpr std::array stepped { &clock, &wetMode, &routing, &loopMode };
inline constexpr std::array bools { &wetFreeze, &loopOn, &loopOverdub, &loopNoDub };
}
