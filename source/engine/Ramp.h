#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace engine
{
// The ramp generator (pedal pp. 46-47, "bounce"): a slow modulator that moves knobs by
// itself. It runs on host samples, not ticks, because it moves Clock and so can't run
// inside the thing it moves. It is the engine's one other time base, and it only ever
// counts host samples handed to it: no timer, thread or allocation.
//
// value() is where the bounce is, 0..1: 0 is the knob's own setting, 1 the far end of its
// range (the capsule decides which end that is, with Sweep). advance() moves it on.
//
// Shape 0..1 morphs smoothly through five waveforms, like the pedal's hidden option:
// triangle, square, sine, random (a new level each cycle) and smooth random (gliding from
// one random level to the next). Every shape starts at 0, so engaging a bounce starts at
// the knob, with no jump.
class Ramp
{
public:
    static constexpr std::array<const char*, 5> shapeNames { "Triangle", "Square", "Sine", "Random", "Smooth Random" };
    static constexpr double slowestHz = 0.05;
    static constexpr double fastestHz = 10.0;

    // Ramp Speed 0..1 to cycles per second, evenly spread in octaves.
    static double hzFor (float speed) noexcept
    {
        return slowestHz * std::pow (fastestHz / slowestHz, static_cast<double> (std::clamp (speed, 0.0f, 1.0f)));
    }

    void prepare (double hostSampleRate) noexcept
    {
        rate = hostSampleRate > 0.0 ? hostSampleRate : 48000.0;
        restart();
    }

    // Back to the start of a cycle, at the knob. Random starts from the same seed each
    // time, so a render is repeatable.
    void restart() noexcept
    {
        phase = 0.0;
        seed = 0x9e3779b9u;
        previous = 0.0f;
        current = nextRandom();
    }

    float value (float shape) const noexcept { return valueAt (phase, std::clamp (shape, 0.0f, 1.0f)); }

    void advance (int samples, float speed) noexcept
    {
        phase += hzFor (speed) * static_cast<double> (samples) / rate;
        while (phase >= 1.0)
        {
            phase -= 1.0;
            previous = current;
            current = nextRandom();
        }
    }

private:
    float valueAt (double p, float shape) const noexcept
    {
        const auto position = shape * static_cast<float> (shapeNames.size() - 1);
        const auto below = std::min (static_cast<int> (position), static_cast<int> (shapeNames.size()) - 2);
        const auto blend = position - static_cast<float> (below);
        const auto a = single (below, p);
        const auto b = single (below + 1, p);
        return std::clamp (a + blend * (b - a), 0.0f, 1.0f);
    }

    float single (int which, double p) const noexcept
    {
        const auto pf = static_cast<float> (p);
        switch (which)
        {
            case 0: return pf < 0.5f ? 2.0f * pf : 2.0f - 2.0f * pf;                                // triangle
            case 1: return pf < 0.5f ? 0.0f : 1.0f;                                               // square
            case 2: return 0.5f - 0.5f * static_cast<float> (std::cos (6.283185307179586 * p));   // sine
            case 3: return previous;                                                              // random
            default:                                                                              // smooth random
            {
                const auto glide = 0.5f - 0.5f * static_cast<float> (std::cos (3.141592653589793 * p));
                return previous + glide * (current - previous);
            }
        }
    }

    float nextRandom() noexcept
    {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        return static_cast<float> (seed >> 8) / static_cast<float> (1u << 24);
    }

    double rate = 48000.0;
    double phase = 0.0;
    std::uint32_t seed = 0x9e3779b9u;
    float previous = 0.0f;
    float current = 0.0f;
};
}
