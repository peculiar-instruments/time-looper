#pragma once

#include "TickMath.h"
#include <array>

namespace timelooper
{
// Tick-domain multi-tap reverb.
//
// A cluster of taps spread over a "size" window (from Time), with the last tap fed
// back for decay (also from Time). Modify is the smear: allpass diffusers in the
// feedback and output paths. At minimum the taps stay separate echoes; at maximum
// they blur into a wash. Freeze stops the input and holds the tail.
//
// Tap pattern and constants are first guesses, to be tuned against the pedal's
// reverb reference clips.
class WetReverb
{
public:
    static constexpr int minimumSize = 600;
    static constexpr int maximumSize = 15000;
    static constexpr std::array<float, 8> tapPositions { 0.11f, 0.19f, 0.28f, 0.37f, 0.49f, 0.61f, 0.78f, 1.0f };
    // Matched loudness: at a musical level (about -18 dBFS RMS noise) the wet comes out
    // within a few dB of the input at any Time/Modify. Louder input is held under 0 dBFS
    // by the capsule's output soft clip. Set by ear later.
    static constexpr float outputLevel = 0.45f;
    static constexpr std::array<float, 8> tapGains { 0.9f, 0.8f, 0.72f, 0.64f, 0.56f, 0.5f, 0.44f, 0.4f };

    WetReverb()
        : left (maximumSize + 2), right (maximumSize + 2),
          feedbackLeft { Allpass (142), Allpass (379), Allpass (607) },
          feedbackRight { Allpass (151), Allpass (397), Allpass (631) },
          outputLeft { Allpass (113), Allpass (337), Allpass (1013) },
          outputRight { Allpass (127), Allpass (353), Allpass (1049) }
    {
    }

    void reset() noexcept
    {
        left.clear();
        right.clear();
        for (auto* chain : { &feedbackLeft, &feedbackRight, &outputLeft, &outputRight })
            for (auto& stage : *chain)
                stage.clear();
        dampLeft = dampRight = 0.0f;
        size = targetSize;
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearing.start(); }
    bool clearStep() noexcept
    {
        dampLeft = dampRight = 0.0f;
        return clearing.step (left, right,
                              feedbackLeft[0], feedbackLeft[1], feedbackLeft[2],
                              feedbackRight[0], feedbackRight[1], feedbackRight[2],
                              outputLeft[0], outputLeft[1], outputLeft[2],
                              outputRight[0], outputRight[1], outputRight[2]);
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        targetSize = static_cast<float> (minimumSize) + time * time * static_cast<float> (maximumSize - minimumSize);
        decay = 0.3f + 0.62f * time;
        smear = 0.72f * modify;
        frozen = freezeOn;
    }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        // Size glides so Time moves are a short slur, not a jump.
        size += 0.0005f * (targetSize - size);

        // Feedback: last tap of the other side (cross-feed for width), smeared, damped.
        const auto lastTap = static_cast<int> (size);
        auto backLeft = right.read (lastTap);
        auto backRight = left.read (lastTap);
        for (auto& stage : feedbackLeft)
            backLeft = stage.process (backLeft, smear);
        for (auto& stage : feedbackRight)
            backRight = stage.process (backRight, smear);

        const auto damping = frozen ? 1.0f : 0.55f;
        dampLeft += damping * (backLeft - dampLeft);
        dampRight += damping * (backRight - dampRight);

        const auto gain = frozen ? 1.0f : decay;
        const auto input = frozen ? 0.0f : 1.0f;
        left.write (softClip (input * inLeft + gain * dampLeft));
        right.write (softClip (input * inRight + gain * dampRight));

        // Output: the tap cluster, alternating sides, then the output smear.
        auto sumLeft = 0.0f;
        auto sumRight = 0.0f;
        for (std::size_t i = 0; i < tapPositions.size(); ++i)
        {
            const auto delay = std::max (1, static_cast<int> (tapPositions[i] * size));
            const auto& near = (i % 2 == 0) ? left : right;
            const auto& far = (i % 2 == 0) ? right : left;
            sumLeft += tapGains[i] * near.read (delay);
            sumRight += tapGains[i] * far.read (delay);
        }

        for (auto& stage : outputLeft)
            sumLeft = stage.process (sumLeft, smear);
        for (auto& stage : outputRight)
            sumRight = stage.process (sumRight, smear);

        outLeft = outputLevel * sumLeft;
        outRight = outputLevel * sumRight;
    }

private:
    TickLine left, right;
    std::array<Allpass, 3> feedbackLeft, feedbackRight;
    std::array<Allpass, 3> outputLeft, outputRight;
    ChunkedClear clearing;
    float size = minimumSize;
    float targetSize = minimumSize;
    float decay = 0.6f;
    float smear = 0.36f;
    float dampLeft = 0.0f;
    float dampRight = 0.0f;
    bool frozen = false;
};
}
