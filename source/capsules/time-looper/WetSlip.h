#pragma once

#include "TickMath.h"
#include <array>
#include <cmath>

namespace timelooper
{
// Tick-domain Slip: the wet channel continuously samples the input and plays it back at
// another speed, in either direction (pedal manual pp. 26-27).
//
// Time = sample size (the window). Short = instant pitch shifter, long = a phrase that
// "follows behind you". Modify = speed and direction in semitone steps, read from the
// manual's knob diagram (NEUTRAL at noon, REVERSE left, FORWARD right, 2x at both ends;
// medium confidence, to check against pedal recordings): noon is 1x forward, right of noon
// steps up +1 to +12 semitones (2x at full right); left of noon is reverse, 1x just left of
// noon up to 2x at full left. No pitch-down. Freeze stops writing and keeps playing the held
// window (a repeating tone). Nothing is filtered: Clock sets the sound.
//
// Two read taps half a window apart slide through the history at (1 - speed) ticks per
// tick, crossfaded with sin^2 weights that always sum to 1, so there is no click when a
// tap wraps. Their delays sweep from half a window to one and a half, centred one window
// behind: the tap at full weight (phase 0.5) is one window behind. At 1x forward the taps
// would stand still, so the phase glides to 0.5 instead (at one semitone step's rate) and
// tap A alone plays the input one window behind, as one continuous playback.
//
// Spread on (p. 38): a smooth pan from side to side, slower for a longer Time (and a lower
// Clock): one sweep every eight windows, never faster than 4 Hz at the top Clock step.
// Stereo Width sets how far it swings.
class WetSlip
{
public:
    static constexpr int minimumWindow = 128;
    static constexpr int maximumWindow = 30000;   // ~0.5 s at the top Clock step, 15 s at the lowest
    static constexpr int stepsPerSide = 13;       // 0 to +12 semitones each side of noon
    static constexpr int longestDelay = maximumWindow + maximumWindow / 2;

    WetSlip() : left (longestDelay + 8), right (longestDelay + 8) {}

    void reset() noexcept
    {
        left.clear();
        right.clear();
        phase = 0.5;
        window = targetWindow;
    }

    void startClear() noexcept { clearing.start(); }
    bool clearDone() const noexcept { return clearing.done(); }
    bool clearStep() noexcept { return clearing.step (left, right); }

    // Signed playback speed for a Modify position 0..1.
    static float speedFor (float modify) noexcept
    {
        const auto m = std::clamp (modify, 0.0f, 1.0f);
        const auto reverse = m < 0.5f;
        const auto across = reverse ? (0.5f - m) * 2.0f : (m - 0.5f) * 2.0f;     // 0 at noon, 1 at the ends
        const auto step = std::min (static_cast<int> (across * stepsPerSide), stepsPerSide - 1);
        const auto magnitude = std::exp2 (static_cast<float> (step) / 12.0f);     // 1x .. 2x
        return reverse ? -magnitude : magnitude;
    }

    // Window length in ticks for a Time position 0..1.
    static float windowFor (float time) noexcept
    {
        return static_cast<float> (minimumWindow) + time * time * static_cast<float> (maximumWindow - minimumWindow);
    }

    // Semitones (0..+12) for a Modify position, as speedFor plays it.
    static int semitonesFor (float modify) noexcept
    {
        return static_cast<int> (std::lround (12.0f * std::log2 (std::abs (speedFor (modify)))));
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        targetWindow = windowFor (time);
        speed = speedFor (modify);
        frozen = freezeOn;
    }

    void setSpread (bool on, float width) noexcept
    {
        spread.on = on;
        stereoWidth = std::clamp (width, 0.0f, 1.0f);
    }

    static constexpr double panWindows = 8.0;
    static constexpr double shortestPanTicks = 16000.0;

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        if (!frozen)
        {
            left.write (inLeft);
            right.write (inRight);
        }

        // The window glides to its target so Time moves do not jump the taps.
        window += 0.002f * (targetWindow - window);

        const auto phaseB = phase >= 0.5 ? phase - 0.5 : phase + 0.5;
        const auto weightA = weight (phase);
        const auto weightB = 1.0f - weightA;
        const auto delayA = 0.5f * window + static_cast<float> (phase) * (window - 2.0f);
        const auto delayB = 0.5f * window + static_cast<float> (phaseB) * (window - 2.0f);

        outLeft = weightA * tap (left, delayA) + weightB * tap (left, delayB);
        outRight = weightA * tap (right, delayA) + weightB * tap (right, delayB);
        const auto sweep = pan.next (std::max (shortestPanTicks, panWindows * static_cast<double> (window)));
        if (const auto amount = spread.next(); amount > 0.0f)
            autopan (amount * stereoWidth * sweep, outLeft, outRight);

        // The taps' delay grows by `advance` ticks per tick. While writing, the history moves
        // on by one tick per tick, so the read speed is 1 - advance = speed. Frozen, the
        // history stands still, so the delay must move by -speed for the same playback speed.
        // Dividing by the span the delay actually covers (window - 2) keeps semitones exact.
        const auto advance = frozen ? -speed : 1.0f - speed;
        if (advance == 0.0f)
        {
            // 1x forward: glide to phase 0.5 (tap A alone, one window behind) at one semitone
            // step's rate, then hold, rather than leaving two taps standing at half weight.
            const auto rate = static_cast<double> (oneStep) / static_cast<double> (window - 2.0f);
            phase += std::clamp (0.5 - phase, -rate, rate);
        }
        else
        {
            phase += static_cast<double> (advance) / static_cast<double> (window - 2.0f);
            phase -= std::floor (phase);
        }
    }

private:
    static constexpr float oneStep = 0.0594630944f;   // 2^(1/12) - 1

    static float weight (double phase) noexcept
    {
        const auto s = static_cast<float> (std::sin (3.14159265358979323846 * phase));
        return s * s;
    }

    static float tap (const TickLine& line, float delay) noexcept
    {
        const auto whole = static_cast<int> (delay);
        const auto fraction = delay - static_cast<float> (whole);
        const auto a = line.read (whole);
        const auto b = line.read (whole + 1);
        return a + fraction * (b - a);
    }

    TickLine left, right;
    ChunkedClear clearing;
    double phase = 0.25;
    float window = 4000.0f;
    float targetWindow = 4000.0f;
    float speed = 1.0f;
    bool frozen = false;
    SpreadFade spread;
    PanSweep pan;
    float stereoWidth = 0.5f;
};
}
