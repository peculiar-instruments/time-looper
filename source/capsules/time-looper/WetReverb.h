#pragma once

#include "TickMath.h"
#include <array>

namespace timelooper
{
// Tick-domain reverb: a small feedback delay network (four delay lines mixed through
// an orthogonal matrix), so the response stays dense and even instead of the deep
// comb notches a plain multi-tap cluster puts in a steady tone.
//
// Time sets the size (line lengths) and the decay. Modify is the smear (pedal p. 24:
// "leave at min for multi-tap delay, crank to max for reverb"). It does two things at
// once: it turns up the mixing between the lines (at min each line recirculates on its
// own, so you hear four separate trains of echoes; at max every echo feeds all four lines,
// a dense reverb) and it turns up allpass diffusers at the input and inside every line,
// sized with the lines, which blur each echo into the next. Freeze stops the input and
// holds the tail (the mixing stays energy-preserving, nothing decays).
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

    // The diffuser inside each line is this share of the line's length, so the blur scales
    // with the room: a few ms in a small one, tens of ms in a big one.
    // Two diffusers in each line, at these shares of its length; and the allpass gains at
    // full Smear for the input and in-line diffusers.
    static constexpr float inLineShare = 0.17f;
    static constexpr float inLineShareB = 0.071f;
    static constexpr float inputGainTop = 0.7f;
    static constexpr float lineGainTop = 0.62f;
    static constexpr int inLineMaximum = static_cast<int> (inLineShare * static_cast<float> (maximumSize)) + 2;
    static constexpr int inLineMaximumB = static_cast<int> (inLineShareB * static_cast<float> (maximumSize)) + 2;


    WetReverb()
        : lines { TickLine (maximumSize + 2), TickLine (maximumSize + 2), TickLine (maximumSize + 2), TickLine (maximumSize + 2) },
          inputLeft { Allpass (89), Allpass (211), Allpass (347), Allpass (557), Allpass (743), Allpass (1021), Allpass (1361), Allpass (1801) },
          inputRight { Allpass (97), Allpass (233), Allpass (373), Allpass (587), Allpass (787), Allpass (1069), Allpass (1423), Allpass (1871) },
          inLine { Allpass (inLineMaximum), Allpass (inLineMaximum), Allpass (inLineMaximum), Allpass (inLineMaximum) },
          inLineB { Allpass (inLineMaximumB), Allpass (inLineMaximumB), Allpass (inLineMaximumB), Allpass (inLineMaximumB) }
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
        for (auto& stage : inLineB)
            stage.clear();
        damped.fill (0.0f);
        size = targetSize;
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearing.start(); }
    bool clearStep() noexcept
    {
        damped.fill (0.0f);
        return clearing.step (lines[0], lines[1], lines[2], lines[3],
                              inputLeft[0], inputLeft[1], inputLeft[2], inputLeft[3],
                              inputLeft[4], inputLeft[5], inputLeft[6], inputLeft[7],
                              inputRight[0], inputRight[1], inputRight[2], inputRight[3],
                              inputRight[4], inputRight[5], inputRight[6], inputRight[7],
                              inLine[0], inLine[1], inLine[2], inLine[3],
                              inLineB[0], inLineB[1], inLineB[2], inLineB[3]);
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
        const auto amount = std::clamp (modify, 0.0f, 1.0f);
        const auto shaped = amount * std::sqrt (amount);   // amount^1.5
        inputDiffusion = inputGainTop * shaped;
        lineDiffusion = lineGainTop * shaped;
        // Mixing between the lines: a rotation of each pair by up to 45 degrees, which at the
        // top is the full Hadamard mix. Rotations keep the energy for any amount.
        // Shaped (amount^2.5), so the echoes thicken evenly across the knob rather than all
        // at the start: any mixing at all quickly makes the echoes dense.
        const auto angle = 0.78539816f * amount * amount * std::sqrt (amount);
        mixCos = std::cos (angle);
        mixSin = std::sin (angle);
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
            diffusedLeft = stage.process (diffusedLeft, inputDiffusion);
        for (auto& stage : inputRight)
            diffusedRight = stage.process (diffusedRight, inputDiffusion);
        const std::array<float, lineCount> feed { diffusedLeft, diffusedRight, diffusedLeft, diffusedRight };

        // Read the line ends, damp them, and mix them by the smear amount: two layers of
        // pair rotations (0-1, 2-3, then 0-2, 1-3). None at min, full Hadamard / 2 at max.
        std::array<float, lineCount> end {};
        const auto damping = frozen ? 1.0f : 0.55f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto length = std::max (1, static_cast<int> (lineShare[i] * size));
            damped[i] += damping * (lines[i].read (length) - damped[i]);
            end[i] = damped[i];
            inLine[i].setDelay (static_cast<int> (inLineShare * static_cast<float> (length)));
            inLineB[i].setDelay (static_cast<int> (inLineShareB * static_cast<float> (length)));
        }
        const auto c = mixCos, s = mixSin;
        const std::array<float, lineCount> first {
            c * end[0] + s * end[1], s * end[0] - c * end[1],
            c * end[2] + s * end[3], s * end[2] - c * end[3],
        };
        const std::array<float, lineCount> mixed {
            c * first[0] + s * first[2], c * first[1] + s * first[3],
            s * first[0] - c * first[2], s * first[1] - c * first[3],
        };

        // Each line loses the same share per second of delay, so a longer line decays by more per pass.
        const auto input = frozen ? 0.0f : 1.0f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto gain = frozen ? 1.0f : std::pow (decay, lineShare[i]);
            const auto smeared = inLineB[i].process (inLine[i].process (mixed[i], lineDiffusion), lineDiffusion);
            lines[i].write (softClip (input * feed[i] + gain * smeared));
        }

        // Stereo out from the line ends.
        const auto level = outputLevel * levelCompensation;
        outL = level * (end[0] - end[1] + end[2] - end[3]);
        outR = level * (end[0] + end[1] - end[2] - end[3]);
    }

private:
    std::array<TickLine, lineCount> lines;
    // Eight input diffusers per side, 1.4 to 30 ms at the top Clock step. In series they
    // spread each note's attack into a soft swell at full Smear, so even the first echoes
    // are blurred, not sharp copies of the note.
    std::array<Allpass, 8> inputLeft, inputRight;
    std::array<Allpass, lineCount> inLine, inLineB;
    ChunkedClear clearing;
    std::array<float, lineCount> damped {};
    float size = minimumSize;
    float targetSize = minimumSize;
    float decay = 0.6f;
    float inputDiffusion = 0.35f;
    float lineDiffusion = 0.31f;
    float mixCos = 0.92387953f, mixSin = 0.38268343f;
    float levelCompensation = 1.0f;
    bool frozen = false;
};
}
