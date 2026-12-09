#pragma once

#include "TickMath.h"

namespace timelooper
{
// Tick-domain delay. Time = delay length in ticks. Modify = feedback, max = infinite.
// A Time change crossfades between the old and new read point (no pitch bend).
class WetDelay
{
public:
    static constexpr int minimumTicks = 64;
    static constexpr int maximumTicks = 48000;   // ~0.77 s at the top Clock step, 24 s at the lowest
    static constexpr int crossfadeTicks = 512;

    WetDelay() : left (maximumTicks + 1), right (maximumTicks + 1) {}

    void reset() noexcept
    {
        left.clear();
        right.clear();
        current = next = target;
        fade = 0;
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearing.start(); }
    bool clearDone() const noexcept { return clearing.done(); }
    bool clearStep() noexcept { return clearing.step (left, right); }

    // Delay length in ticks for a Time position 0..1 (also used for the UI readout).
    static int ticksFor (float time) noexcept
    {
        const auto shaped = time * time;
        return minimumTicks + static_cast<int> (shaped * static_cast<float> (maximumTicks - minimumTicks));
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        target = ticksFor (time);
        feedback = modify;
        frozen = freezeOn;
    }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        if (fade == 0 && target != current)
        {
            next = target;
            fade = 1;
        }

        auto wetLeft = left.read (current - 1);
        auto wetRight = right.read (current - 1);
        if (fade > 0)
        {
            const auto amount = static_cast<float> (fade) / static_cast<float> (crossfadeTicks);
            wetLeft += amount * (left.read (next - 1) - wetLeft);
            wetRight += amount * (right.read (next - 1) - wetRight);
            if (++fade > crossfadeTicks)
            {
                current = next;
                fade = 0;
            }
        }

        const auto gain = frozen ? 1.0f : feedback;
        const auto input = frozen ? 0.0f : 1.0f;
        left.write (softClip (input * inLeft + gain * wetLeft));
        right.write (softClip (input * inRight + gain * wetRight));
        outLeft = wetLeft;
        outRight = wetRight;
    }

private:
    TickLine left, right;
    ChunkedClear clearing;
    int current = maximumTicks / 4;
    int target = maximumTicks / 4;
    int next = maximumTicks / 4;
    int fade = 0;
    float feedback = 0.5f;
    bool frozen = false;
};
}
