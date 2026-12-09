#pragma once

#include "../../params/Params.h"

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
inline constexpr FloatParameter envSensitivity { "proto_env_sensitivity", "Env Sens", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };

inline constexpr SteppedParameter clock { "proto_clock", "Clock",
    { "2 kHz", "3 kHz", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "16 kHz", "24 kHz", "32 kHz", "48 kHz", "64 kHz" }, 11, 10, 1 };
inline constexpr SteppedParameter wetMode { "proto_wet_mode", "Wet Mode", { "Reverb", "Delay", "Slip" }, 3, 0, 1 };
inline constexpr SteppedParameter routing { "proto_routing", "Routing", { "Input", "Loop", "Both" }, 3, 0, 1 };
inline constexpr SteppedParameter loopMode { "proto_loop_mode", "Loop Mode", { "Tape", "Stretch", "Env" }, 3, 0, 1 };
inline constexpr SteppedParameter stretch { "proto_loop_stretch", "Stretch",
    { "Rev none", "Rev 1.5x", "Rev 2x", "Rev 4x", "Stalled", "4x", "2x", "1.5x", "None" }, 9, 8, 1 };
inline constexpr SteppedParameter loopSpeed { "proto_loop_speed", "Tape",
    { "Rev 4x", "Rev 2x", "Rev 1x", "Rev 0.5x", "0.5x", "1x", "2x", "4x" }, 8, 5, 1 };

inline constexpr BoolParameter wetFreeze { "proto_wet_freeze", "Freeze", false, 1 };
inline constexpr BoolParameter loopOn { "proto_loop_on", "Loop", false, 1 };

inline constexpr std::array floats { &mix, &wetTime, &wetModify, &loopLength, &envSensitivity };
inline constexpr std::array stepped { &clock, &wetMode, &routing, &loopMode, &stretch, &loopSpeed };
inline constexpr std::array bools { &wetFreeze, &loopOn };
}
