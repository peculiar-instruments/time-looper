#pragma once

#include <array>
#include <string_view>

namespace params
{
struct FloatParameter
{
    const char* id;
    const char* name;
    float minimum;
    float maximum;
    float defaultValue;
    float skew;
    const char* unit;
    int versionHint;
};

// A knob with named positions, e.g. the 11 Clock steps.
struct SteppedParameter
{
    const char* id;
    const char* name;
    std::array<const char*, 11> labels;
    int count;
    int defaultIndex;
    int versionHint;
};

struct BoolParameter
{
    const char* id;
    const char* name;
    bool defaultValue;
    int versionHint;
};

// Development ID until the contributors agree on the permanent IDs in #7.
inline constexpr FloatParameter outputGain { "draft_output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };

// PROTOTYPE parameters (playable prototype PR, not final IDs or ranges).
inline constexpr FloatParameter mix { "proto_mix", "Mix", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetTime { "proto_wet_time", "Time", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter wetModify { "proto_wet_modify", "Modify", 0.0f, 100.0f, 50.0f, 1.0f, "%", 1 };
inline constexpr FloatParameter loopLength { "proto_loop_length", "Length", 0.0f, 100.0f, 60.0f, 1.0f, "%", 1 };

inline constexpr SteppedParameter clock { "proto_clock", "Clock",
    { "2 kHz", "3 kHz", "4 kHz", "6 kHz", "8 kHz", "12 kHz", "16 kHz", "24 kHz", "32 kHz", "48 kHz", "64 kHz" }, 11, 10, 1 };
inline constexpr SteppedParameter wetMode { "proto_wet_mode", "Wet Mode", { "Reverb", "Delay" }, 2, 0, 1 };
inline constexpr SteppedParameter routing { "proto_routing", "Routing", { "Input", "Loop", "Both" }, 3, 0, 1 };
inline constexpr SteppedParameter loopSpeed { "proto_loop_speed", "Tape",
    { "Rev 4x", "Rev 2x", "Rev 1x", "Rev 0.5x", "0.5x", "1x", "2x", "4x" }, 8, 5, 1 };

inline constexpr BoolParameter wetFreeze { "proto_wet_freeze", "Freeze", false, 1 };
inline constexpr BoolParameter loopOn { "proto_loop_on", "Loop", false, 1 };

inline constexpr std::array floats { &outputGain, &mix, &wetTime, &wetModify, &loopLength };
inline constexpr std::array stepped { &clock, &wetMode, &routing, &loopSpeed };
inline constexpr std::array bools { &wetFreeze, &loopOn };
}
