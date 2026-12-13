#pragma once

#include "../TickMath.h"
#include "Voicing.h"
#include <array>

namespace timelooper
{
// One of the reverbs that fit the wet engine's reverb slot (ReverbSlot.h): the four-line
// tank from PR #29 (plus Spread), kept as it was so it can be compared by ear with the
// eight-line one (issue #34). Its Freeze fades slowly (the soft clip is in the loop); that
// is part of what is being compared, so it is left alone.
//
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
// Stereo (pp. 36-39): two identical tanks, one per side. With Spread off each side's
// reverb stays on its side, so the input's stereo image is kept (a mono input gives a
// centred reverb). With Spread on, each line's echoes are panned to their own place, so
// the reflections scatter across the field; Stereo Width sets how far.
//
// Constants are first guesses, to be tuned against the pedal's reverb reference clips.
class FourLineReverb
{
public:
    // Shown on the slot's selector (ReverbSlot.h).
    static constexpr const char* name = "4-line";
    // Output trim in the slot, so the reverbs on the selector are equally loud.
    static constexpr float slotLevel = 1.0f;
    // No modulation in this tank, so Mod Depth and Mod Rate do nothing.
    static constexpr VoicingSupport supports { .modulation = false };

    static constexpr int minimumSize = 600;
    static constexpr int maximumSize = 15000;
    // The lines have room for twice the largest Time, for the voicing's Size (Hall).
    static constexpr int bufferSize = 2 * maximumSize;
    static constexpr int lineCount = 4;
    // Line lengths as a share of the size, mutually "awkward" so the echoes don't line up.
    static constexpr std::array<float, lineCount> lineShare { 0.437f, 0.571f, 0.769f, 1.0f };

    // Matched loudness: at a musical level the wet comes out within a few dB of the input
    // at any Time/Modify, for noise and for steady tones. Louder input is held under
    // 0 dBFS by the capsule's output soft clip. Set by ear later.
    static constexpr float outputLevel = 0.46f;

    // The diffuser inside each line is this share of the line's length, so the blur scales
    // with the room: a few ms in a small one, tens of ms in a big one.
    static constexpr float inLineShare = 0.17f;
    static constexpr int inLineMaximum = static_cast<int> (inLineShare * static_cast<float> (bufferSize)) + 2;


    // Where each line's echoes sit with Spread on, at full Stereo Width (-1 left, +1 right).
    static constexpr std::array<float, lineCount> scatter { -1.0f, 1.0f / 3.0f, 1.0f, -1.0f / 3.0f };

    void reset() noexcept
    {
        left.clear();
        right.clear();
        size = targetSize;
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearing.start(); }
    bool clearDone() const noexcept { return clearing.done(); }
    bool clearStep() noexcept
    {
        left.damped.fill (0.0f);
        right.damped.fill (0.0f);
        return clearing.step (left.lines[0], left.lines[1], left.lines[2], left.lines[3],
                              left.input[0], left.input[1], left.input[2], left.input[3],
                              left.inLine[0], left.inLine[1], left.inLine[2], left.inLine[3],
                              right.lines[0], right.lines[1], right.lines[2], right.lines[3],
                              right.input[0], right.input[1], right.input[2], right.input[3],
                              right.inLine[0], right.inLine[1], right.inLine[2], right.inLine[3]);
    }

    void setSpread (bool on, float width) noexcept
    {
        spread.on = on;
        stereoWidth = std::clamp (width, 0.0f, 1.0f);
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

    // For the readouts: the longest line (the room), and the damping low-pass's corner in
    // cycles per tick (0: no damping).
    static double roomTicksFor (float time, float size) noexcept
    {
        return std::min (static_cast<double> (sizeFor (std::clamp (time, 0.0f, 1.0f)) * size), static_cast<double> (bufferSize));
    }
    static double dampingCyclesFor (float, const Voicing& v) noexcept
    {
        const auto a = std::clamp (0.55f * v.brightness, 0.05f, 1.0f);
        return a >= 0.999f ? 0.0 : -std::log (1.0 - static_cast<double> (a)) / 6.283185307179586;
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        targetSize = std::min (sizeFor (time) * voicing.size, static_cast<float> (bufferSize));
        decay = decayFor (time);
        // Voicing: lines voicing.size longer and a tail voicing.decay as long, so each pass
        // keeps decay^(size / decay). The default voicing leaves it exactly as it was.
        if (std::abs (voicing.size - voicing.decay) > 1.0e-6f)
            decay = std::min (0.9995f, std::pow (decay, voicing.size / voicing.decay));
        const auto amount = std::clamp (modify, 0.0f, 1.0f);
        const auto shaped = amount * std::sqrt (amount);   // amount^1.5
        inputDiffusion = std::min (0.85f, 0.7f * shaped * voicing.diffusion);
        lineDiffusion = std::min (0.85f, 0.62f * shaped * voicing.diffusion);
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

    // Voicing on top of Time and Modify (listening build). Taken up on the next set().
    void setVoicing (const Voicing& next) noexcept { voicing = next; }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        // Size glides so Time moves are a short slur, not a jump.
        size += 0.0005f * (targetSize - size);

        const Shape shape { size, decay, inputDiffusion, lineDiffusion, mixCos, mixSin, std::clamp (0.55f * voicing.brightness, 0.05f, 1.0f), frozen };
        const auto& endL = left.tick (inL, shape);
        const auto& endR = right.tick (inR, shape);

        // Spread off: each side's own reverb, its lines signed so they decorrelate.
        // Spread on: every line of both tanks panned to its own place. At zero width the two
        // agree exactly for a mono input, so Width and the switch move smoothly.
        const auto level = outputLevel * levelCompensation;
        const auto amount = spread.next();
        auto ownL = 0.0f, ownR = 0.0f, scatteredL = 0.0f, scatteredR = 0.0f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto sign = (i % 2 == 0) ? 1.0f : -1.0f;
            ownL += sign * endL[i];
            ownR += sign * endR[i];
            if (amount > 0.0f)
            {
                auto l = 0.5f * sign * (endL[i] + endR[i]);
                auto r = l;
                autopan (scatter[i] * stereoWidth, l, r);
                scatteredL += l;
                scatteredR += r;
            }
        }
        outL = level * (ownL + amount * (scatteredL - ownL));
        outR = level * (ownR + amount * (scatteredR - ownR));
    }

private:
    struct Shape
    {
        float size, decay, inputDiffusion, lineDiffusion, mixCos, mixSin, damping;
        bool frozen;
    };

    // One side's reverb: four lines mixed through the smear rotations. Returns the line ends.
    struct Tank
    {
        Tank()
            : lines { TickLine (bufferSize + 2), TickLine (bufferSize + 2), TickLine (bufferSize + 2), TickLine (bufferSize + 2) },
              input { Allpass (89), Allpass (211), Allpass (347), Allpass (557) },
              inLine { Allpass (inLineMaximum), Allpass (inLineMaximum), Allpass (inLineMaximum), Allpass (inLineMaximum) }
        {
        }

        void clear() noexcept
        {
            for (auto& line : lines)
                line.clear();
            for (auto& stage : input)
                stage.clear();
            for (auto& stage : inLine)
                stage.clear();
            damped.fill (0.0f);
        }

        const std::array<float, lineCount>& tick (float in, const Shape& shape) noexcept
        {
            // Input diffusion (Modify), then into every line.
            auto diffused = in;
            for (auto& stage : input)
                diffused = stage.process (diffused, shape.inputDiffusion);

            // Read the line ends, damp them, and mix them by the smear amount: two layers of
            // pair rotations (0-1, 2-3, then 0-2, 1-3). None at min, full Hadamard / 2 at max.
            const auto damping = shape.frozen ? 1.0f : shape.damping;
            for (std::size_t i = 0; i < lineCount; ++i)
            {
                const auto length = std::max (1, static_cast<int> (lineShare[i] * shape.size));
                damped[i] += damping * (lines[i].read (length) - damped[i]);
                end[i] = damped[i];
                inLine[i].setDelay (static_cast<int> (inLineShare * static_cast<float> (length)));
            }
            const auto c = shape.mixCos, s = shape.mixSin;
            const std::array<float, lineCount> first {
                c * end[0] + s * end[1], s * end[0] - c * end[1],
                c * end[2] + s * end[3], s * end[2] - c * end[3],
            };
            const std::array<float, lineCount> mixed {
                c * first[0] + s * first[2], c * first[1] + s * first[3],
                s * first[0] - c * first[2], s * first[1] - c * first[3],
            };

            // Each line loses the same share per second of delay, so a longer line decays by more per pass.
            const auto feed = shape.frozen ? 0.0f : diffused;
            for (std::size_t i = 0; i < lineCount; ++i)
            {
                const auto gain = shape.frozen ? 1.0f : std::pow (shape.decay, lineShare[i]);
                const auto smeared = inLine[i].process (mixed[i], shape.lineDiffusion);
                lines[i].write (softClip (feed + gain * smeared));
            }
            return end;
        }

        std::array<TickLine, lineCount> lines;
        // Short input diffusers (1.4 to 9 ms at the top Clock step): long allpasses ring as
        // echoes of their own, so the input blur stays short and the in-line ones scale.
        // The same on both sides, so a mono input stays mono with Spread off.
        std::array<Allpass, 4> input;
        std::array<Allpass, lineCount> inLine;
        std::array<float, lineCount> damped {};
        std::array<float, lineCount> end {};
    };

    Tank left, right;
    ChunkedClear clearing;
    SpreadFade spread;
    float stereoWidth = 0.5f;
    float size = minimumSize;
    float targetSize = minimumSize;
    float decay = 0.6f;
    float inputDiffusion = 0.35f;
    float lineDiffusion = 0.31f;
    float mixCos = 0.92387953f, mixSin = 0.38268343f;
    float levelCompensation = 1.0f;
    Voicing voicing;
    bool frozen = false;
};
}
