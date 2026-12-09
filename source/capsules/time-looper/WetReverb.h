#pragma once

#include "TickMath.h"
#include <array>

namespace timelooper
{
// Tick-domain reverb: a small feedback delay network (four delay lines mixed through
// an orthogonal matrix), so the response stays dense and even instead of the deep
// comb notches a plain multi-tap cluster puts in a steady tone.
//
// Time sets the size (line lengths) and the decay. Modify is the smear: allpass
// diffusers at the input and inside every line. At minimum the lines stay clearly
// separate echoes; at maximum they blur into a wash. Freeze stops the input and holds
// the tail (the matrix keeps its energy, nothing decays).
//
// Constants are first guesses, to be tuned against the pedal's reverb reference clips.
class WetReverb
{
public:
    static constexpr int minimumSize = 600;
    static constexpr int maximumSize = 15000;
    static constexpr int lineCount = 4;
    // Line lengths as a share of the size, mutually "awkward" so the echoes don't line up.
    static constexpr std::array<float, lineCount> lineShare { 0.437f, 0.571f, 0.769f, 1.0f };

    // Matched loudness: at a musical level the wet comes out within a few dB of the input
    // at any Time/Modify, for noise and for steady tones. Louder input is held under
    // 0 dBFS by the capsule's output soft clip. Set by ear later.
    static constexpr float outputLevel = 0.46f;

    WetReverb()
        : lines { TickLine (maximumSize + 2), TickLine (maximumSize + 2), TickLine (maximumSize + 2), TickLine (maximumSize + 2) },
          inputLeft { Allpass (89), Allpass (211) },
          inputRight { Allpass (97), Allpass (233) },
          inLine { Allpass (113), Allpass (167), Allpass (223), Allpass (307) }
    {
    }

    void reset() noexcept
    {
        for (auto& line : lines)
            line.clear();
        for (auto& stage : inputLeft)
            stage.clear();
        for (auto& stage : inputRight)
            stage.clear();
        for (auto& stage : inLine)
            stage.clear();
        damped.fill (0.0f);
        size = targetSize;
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearing.start(); }
    bool clearDone() const noexcept { return clearing.done(); }
    bool clearStep() noexcept
    {
        damped.fill (0.0f);
        return clearing.step (lines[0], lines[1], lines[2], lines[3],
                              inputLeft[0], inputLeft[1], inputRight[0], inputRight[1],
                              inLine[0], inLine[1], inLine[2], inLine[3]);
    }

    // Size (longest line, in ticks) and per-pass decay for a Time position 0..1.
    static float sizeFor (float time) noexcept { return static_cast<float> (minimumSize) + time * time * static_cast<float> (maximumSize - minimumSize); }
    static float decayFor (float time) noexcept { return 0.3f + 0.56f * time; }

    // Rough RT60 in ticks (time to fall 60 dB), from the longest line and its decay per
    // pass. Ignores the diffusers, so it is an estimate for the UI readout only.
    static double decayTicksFor (float time) noexcept
    {
        return static_cast<double> (sizeFor (time)) * std::log (0.001) / std::log (static_cast<double> (decayFor (time)));
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        targetSize = sizeFor (time);
        decay = decayFor (time);
        smear = 0.72f * modify;
        // A longer decay piles up more energy, so turn the output down to keep the level
        // about the same at every Time (1 at the middle setting).
        levelCompensation = std::pow (std::sqrt (1.0f - decay * decay) / 0.8f, 0.7f);
        frozen = freezeOn;
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        // Size glides so Time moves are a short slur, not a jump.
        size += 0.0005f * (targetSize - size);

        // Input diffusion (Modify), then feed the lines: left into 0 and 2, right into 1 and 3.
        auto diffusedLeft = inL;
        auto diffusedRight = inR;
        for (auto& stage : inputLeft)
            diffusedLeft = stage.process (diffusedLeft, smear);
        for (auto& stage : inputRight)
            diffusedRight = stage.process (diffusedRight, smear);
        const std::array<float, lineCount> feed { diffusedLeft, diffusedRight, diffusedLeft, diffusedRight };

        // Read the line ends, damp them, and mix with an orthogonal 4x4 (Hadamard / 2).
        std::array<float, lineCount> end {};
        const auto damping = frozen ? 1.0f : 0.55f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto length = std::max (1, static_cast<int> (lineShare[i] * size));
            damped[i] += damping * (lines[i].read (length) - damped[i]);
            end[i] = damped[i];
        }
        const std::array<float, lineCount> mixed {
            0.5f * (end[0] + end[1] + end[2] + end[3]),
            0.5f * (end[0] - end[1] + end[2] - end[3]),
            0.5f * (end[0] + end[1] - end[2] - end[3]),
            0.5f * (end[0] - end[1] - end[2] + end[3]),
        };

        // Each line loses the same share per second of delay, so a longer line decays by more per pass.
        const auto input = frozen ? 0.0f : 1.0f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto gain = frozen ? 1.0f : std::pow (decay, lineShare[i]);
            const auto smeared = inLine[i].process (mixed[i], smear);
            lines[i].write (softClip (input * feed[i] + gain * smeared));
        }

        // Stereo out from the line ends.
        const auto level = outputLevel * levelCompensation;
        outL = level * (end[0] - end[1] + end[2] - end[3]);
        outR = level * (end[0] + end[1] - end[2] - end[3]);
    }

private:
    std::array<TickLine, lineCount> lines;
    std::array<Allpass, 2> inputLeft, inputRight;
    std::array<Allpass, lineCount> inLine;
    ChunkedClear clearing;
    std::array<float, lineCount> damped {};
    float size = minimumSize;
    float targetSize = minimumSize;
    float decay = 0.6f;
    float smear = 0.36f;
    float levelCompensation = 1.0f;
    bool frozen = false;
};
}
