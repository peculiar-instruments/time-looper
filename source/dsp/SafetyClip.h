#pragma once

#include <cmath>

namespace dsp
{
// Last stage before the host: keeps every output sample under 0 dBFS (spec rules 8 and 12),
// whatever Mix, the loop and Output Gain add up to. Exactly transparent up to `knee`
// (about -0.9 dBFS), then bends smoothly towards full scale and never passes it (very hot
// input can land exactly on it in float). Stateless,
// so it adds no latency, and realtime safe.
inline float safetyClip (float x) noexcept
{
    constexpr float knee = 0.9f;
    const auto magnitude = std::abs (x);
    if (magnitude <= knee)
        return x;
    const auto bent = knee + (1.0f - knee) * std::tanh ((magnitude - knee) / (1.0f - knee));
    return x < 0.0f ? -bent : bent;
}

inline void safetyClip (float* left, float* right, int samples) noexcept
{
    for (int i = 0; i < samples; ++i)
    {
        left[i] = safetyClip (left[i]);
        right[i] = safetyClip (right[i]);
    }
}
}
