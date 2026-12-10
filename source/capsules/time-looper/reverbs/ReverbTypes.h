#pragma once

#include "Voicing.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// Reverb types and voicing knobs for the listening build (issue #34). A type is a starting
// voicing (SlotVoicing) for whichever reverb is loaded; the seven knobs move it from there,
// each at its middle (0.5) leaving the type as it is. Ticks are at the top Clock step
// (62.5 a millisecond), so like every time in the engine they stretch as Clock drops.
namespace timelooper::reverbtype
{
inline constexpr std::size_t count = 7;
// Pedal is the reverb exactly as release builds play it (no voicing), for reference.
inline constexpr std::array<const char*, count> names { "Pedal", "Room", "Chamber", "Hall", "Plate", "Spring", "Shimmer" };
inline constexpr std::size_t defaultType = 3;   // Hall: where reverbs differ most

// Each type's starting point. First guesses, to be tuned by ear.
inline SlotVoicing preset (std::size_t type) noexcept
{
    SlotVoicing v;
    switch (type)
    {
        case 0:   // Pedal: as release builds play it
            break;
        case 1:   // Room: small, darker, strong early reflections close together (to ~24 ms)
            v.reverb = { 0.45f, 0.55f, 0.75f, 1.0f, 0.6f, 1.0f };
            v.early = 0.9f;
            v.earlySpanTicks = 1500.0f;
            break;
        case 2:   // Chamber: medium, warm, dense quickly, a short gap
            v.reverb = { 0.75f, 0.9f, 0.85f, 1.25f, 0.8f, 1.0f };
            v.preDelayTicks = 300.0f;
            v.early = 0.55f;
            v.earlySpanTicks = 2500.0f;
            break;
        case 3:   // Hall: large, long, a clear gap (25 ms), later and softer reflections
            v.reverb = { 1.6f, 2.0f, 1.1f, 1.0f, 1.0f, 1.0f };
            v.preDelayTicks = 1600.0f;
            v.early = 0.45f;
            v.earlySpanTicks = 5000.0f;
            break;
        case 4:   // Plate: no walls (no reflections, no gap), dense at once, bright
            v.reverb = { 0.9f, 1.4f, 1.5f, 1.7f, 1.3f, 1.0f };
            break;
        case 5:   // Spring: the spring tank in place of most of the tail
            v.reverb = { 0.5f, 0.8f, 0.8f, 0.5f, 0.5f, 1.0f };
            v.spring = 0.85f;
            break;
        case 6:   // Shimmer: a hall whose tail climbs in octaves
            v.reverb = { 1.6f, 2.2f, 1.2f, 1.1f, 1.5f, 1.0f };
            v.preDelayTicks = 1000.0f;
            v.early = 0.2f;
            v.earlySpanTicks = 4000.0f;
            v.shimmer = 0.7f;
            break;
        default:
            break;
    }
    return v;
}

// The seven knobs, 0..1, 0.5 = as the type sets it.
struct Knobs
{
    float size = 0.5f, decay = 0.5f, preDelay = 0.5f, damping = 0.5f, diffusion = 0.5f, modDepth = 0.5f, modRate = 0.5f;
};

inline constexpr float maximumPreDelayTicks = 6250.0f;   // 100 ms at the top step

// Size and Decay: x0.5 to x2. Damping: brighter x2 down to darker x2. Diffusion and Mod
// Depth: x0 to x2. Mod Rate: x0.25 to x4. Pre-delay: from none, through the type's own, to
// 100 ms.
inline float sizeFactor (float k) noexcept { return std::exp2 (2.0f * k - 1.0f); }
inline float decayFactor (float k) noexcept { return std::exp2 (2.0f * k - 1.0f); }
inline float brightnessFactor (float k) noexcept { return std::exp2 (1.0f - 2.0f * k); }
inline float amountFactor (float k) noexcept { return 2.0f * k; }
inline float rateFactor (float k) noexcept { return std::exp2 (4.0f * k - 2.0f); }
inline float preDelayTicks (float typeTicks, float k) noexcept
{
    return k < 0.5f ? typeTicks * 2.0f * k : typeTicks + (2.0f * k - 1.0f) * (maximumPreDelayTicks - typeTicks);
}

inline SlotVoicing voicing (std::size_t type, const Knobs& k) noexcept
{
    auto v = preset (type);
    v.reverb.size *= sizeFactor (k.size);
    v.reverb.decay *= decayFactor (k.decay);
    v.reverb.brightness *= brightnessFactor (k.damping);
    v.reverb.diffusion *= amountFactor (k.diffusion);
    v.reverb.modDepth *= amountFactor (k.modDepth);
    v.reverb.modRate *= rateFactor (k.modRate);
    v.preDelayTicks = preDelayTicks (v.preDelayTicks, k.preDelay);
    // Reflections follow the room's size.
    v.earlySpanTicks *= sizeFactor (k.size);
    return v;
}
}
