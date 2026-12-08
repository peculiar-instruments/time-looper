#pragma once

#include <array>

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

// Engine parameters. Each capsule declares its own table (see capsules/).
// Development ID until the contributors agree on the permanent IDs in #7.
inline constexpr FloatParameter outputGain { "draft_output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };
}
