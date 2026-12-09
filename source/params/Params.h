#pragma once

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

inline constexpr FloatParameter outputGain { "output_gain", "Output Gain", -60.0f, 0.0f, 0.0f, 1.0f, "dB", 1 };
}

// code owner gate smoke test
