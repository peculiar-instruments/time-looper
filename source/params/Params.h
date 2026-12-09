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
    // Also takes values between the steps (Clock with Smooth on); the capsule decides
    // whether to round. Hosts and the UI still see the named steps.
    bool continuous = false;
};

struct BoolParameter
{
    const char* id;
    const char* name;
    bool defaultValue;
    int versionHint;
};

// Engine parameters. Each capsule declares its own table (see capsules/).
inline constexpr FloatParameter outputGain { "output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };
// Gain into the plugin, before anything else (dry included), with a meter in the UI. The
// output stays under 0 dBFS whatever it is set to (the safety clip).
inline constexpr FloatParameter inputTrim { "input_trim", "Input Trim", -24.0f, 12.0f, 0.0f, 1.0f, "dB", 1 };
}
