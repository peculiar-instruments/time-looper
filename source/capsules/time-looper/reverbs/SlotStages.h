#pragma once

#include "../TickMath.h"
#include <array>
#include <cmath>

// Stages the reverb slot puts around whichever reverb is loaded (listening build, issue
// #34), so every reverb gets them: pre-delay, early reflections, a spring tank and an
// octave-up shimmer loop. All run per tick, so Clock changes them like everything else.
// Tick counts below are given with their time at the top Clock step (62.5k ticks a second).
namespace timelooper::slot
{
// A gap before the reverb starts: up to about 100 ms. Glides, so turning it is a slur, not
// a click. At zero it passes the input through untouched.
class PreDelay
{
public:
    static constexpr int maximum = 6400;

    void setTicks (float ticks) noexcept { target = std::clamp (ticks, 0.0f, static_cast<float> (maximum)); }

    void tick (float& left, float& right) noexcept
    {
        leftLine.write (left);
        rightLine.write (right);
        current += 0.001f * (target - current);
        if (current < 0.5f && target < 0.5f)
        {
            current = 0.0f;
            return;
        }
        const auto whole = static_cast<int> (current);
        const auto fraction = current - static_cast<float> (whole);
        left = read (leftLine, whole, fraction);
        right = read (rightLine, whole, fraction);
    }

    void clear() noexcept
    {
        leftLine.clear();
        rightLine.clear();
    }

private:
    static float read (const TickLine& line, int whole, float fraction) noexcept
    {
        const auto newer = line.read (whole);
        return newer + fraction * (line.read (whole + 1) - newer);
    }

    TickLine leftLine { maximum + 2 }, rightLine { maximum + 2 };
    float current = 0.0f, target = 0.0f;
};

// The first few distinct echoes off the walls, before the tail: what the ear mostly uses
// to tell a room from a hall. Eight per side spread over `span` ticks, quieter the later
// they come. With Spread on, half come off the far wall (from the other side); with it off
// each side keeps its own, so the input's stereo image is kept. A room has them close and strong, a hall later
// and softer, a plate none.
class EarlyReflections
{
public:
    static constexpr int maximum = 12000;
    static constexpr int tapCount = 8;
    static constexpr std::array<float, tapCount> leftAt { 0.11f, 0.19f, 0.29f, 0.37f, 0.52f, 0.63f, 0.79f, 0.97f };
    static constexpr std::array<float, tapCount> rightAt { 0.14f, 0.23f, 0.31f, 0.44f, 0.56f, 0.71f, 0.83f, 1.0f };

    void setSpread (bool on) noexcept { crossSides = on; }

    void set (float spanTicks, float amount) noexcept
    {
        targetSpan = std::clamp (spanTicks, 64.0f, static_cast<float> (maximum));
        level = std::clamp (amount, 0.0f, 1.0f);
    }

    // Adds nothing (and leaves outL / outR alone) while the level is zero.
    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        leftLine.write (inL);
        rightLine.write (inR);
        span += 0.001f * (targetSpan - span);
        if (level <= 0.0f)
            return;
        auto l = 0.0f, r = 0.0f;
        for (std::size_t i = 0; i < tapCount; ++i)
        {
            // Spread off: both sides alike, so a centred sound stays centred.
            const auto atR = crossSides ? rightAt[i] : leftAt[i];
            const auto gainL = (1.0f - 0.75f * leftAt[i]) * (i % 2 == 0 ? 1.0f : -1.0f);
            const auto gainR = (1.0f - 0.75f * atR) * ((i % 2 == 0) == crossSides ? -1.0f : 1.0f);
            // Even taps off this side's wall, odd ones off the far side's.
            const auto across = crossSides && i % 2 == 1;
            const auto& fromL = across ? rightLine : leftLine;
            const auto& fromR = across ? leftLine : rightLine;
            l += gainL * fromL.read (static_cast<int> (leftAt[i] * span));
            r += gainR * fromR.read (static_cast<int> (atR * span));
        }
        outL += level * outputLevel * l;
        outR += level * outputLevel * r;
    }

    void clear() noexcept
    {
        leftLine.clear();
        rightLine.clear();
    }

private:
    static constexpr float outputLevel = 0.35f;
    TickLine leftLine { maximum + 2 }, rightLine { maximum + 2 };
    float span = 2000.0f, targetSpan = 2000.0f, level = 0.0f;
    bool crossSides = false;
};

// A spring tank: each side is a spring whose sound goes round and round (about 37 and 44 ms
// a trip), losing its highs, and is smeared on every trip by a chain of allpasses that delay
// the highs more than the lows. That spreading is the spring's "drip": each repeat comes back
// as a chirp, longer every time.
class SpringTank
{
public:
    static constexpr int stages = 40;
    static constexpr float dispersion = 0.7f;          // each allpass's coefficient
    static constexpr std::array<int, 2> trip { 2300, 2770 };

    // How long the springs ring: 0 dies at once, 1 is a long splash.
    void setDecay (float amount) noexcept { feedback = 0.55f + 0.33f * std::clamp (amount, 0.0f, 1.0f); }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        outL = sides[0].tick (inL, trip[0], feedback);
        outR = sides[1].tick (inR, trip[crossSides ? 1 : 0], feedback);
    }

    // Spread on: two springs of different lengths, so the sides differ. Off: alike, so the
    // input's stereo image is kept.
    void setSpread (bool on) noexcept { crossSides = on; }

    void clear() noexcept
    {
        for (auto& side : sides)
            side.clear();
    }

private:
    struct Spring
    {
        float tick (float in, int length, float gain) noexcept
        {
            // Darker on every trip (about 4 kHz at the top Clock step), no DC build-up.
            lowPassed += 0.38f * (loop.read (length) - lowPassed);
            const auto back = lowPassed - dcBlock;
            dcBlock += 0.002f * back;
            auto x = 0.5f * in + gain * back;
            for (std::size_t i = 0; i < stages; ++i)
            {
                const auto y = dispersion * x + previousIn[i] - dispersion * previousOut[i];
                previousIn[i] = x;
                previousOut[i] = y;
                x = y;
            }
            loop.write (softClip (x));
            return x;
        }

        void clear() noexcept
        {
            loop.clear();
            previousIn.fill (0.0f);
            previousOut.fill (0.0f);
            lowPassed = dcBlock = 0.0f;
        }

        TickLine loop { 4096 };
        std::array<float, stages> previousIn {}, previousOut {};
        float lowPassed = 0.0f, dcBlock = 0.0f;
    };

    std::array<Spring, 2> sides;
    float feedback = 0.75f;
    bool crossSides = false;
};

// Shimmer: the reverb's output pitched up an octave and fed back into it, so every pass
// climbs another octave and the tail blooms upwards. The pitch shift is two read heads
// sweeping a short buffer at twice speed, each faded in and out (about 33 ms windows).
class OctaveShimmer
{
public:
    static constexpr int window = 2048;

    OctaveShimmer()
    {
        for (int i = 0; i < window; ++i)
        {
            const auto s = std::sin (3.14159265358979 * static_cast<double> (i) / window);
            fade[static_cast<std::size_t> (i)] = static_cast<float> (s * s);
        }
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        leftLine.write (inL);
        rightLine.write (inR);
        phase = (phase + 1) % window;
        const auto other = (phase + window / 2) % window;
        // Each head's delay falls by one a tick (it reads at twice speed): an octave up.
        const auto a = window - phase, b = window - other;
        const auto ga = fade[static_cast<std::size_t> (phase)], gb = fade[static_cast<std::size_t> (other)];
        outL = ga * leftLine.read (a) + gb * leftLine.read (b);
        outR = ga * rightLine.read (a) + gb * rightLine.read (b);
    }

    void clear() noexcept
    {
        leftLine.clear();
        rightLine.clear();
    }

private:
    TickLine leftLine { window + 2 }, rightLine { window + 2 };
    std::array<float, window> fade {};
    int phase = 0;
};
}
