#pragma once

#include "../TickMath.h"
#include "Voicing.h"
#include <array>

namespace timelooper
{
// One of the reverbs that fit the wet engine's reverb slot (ReverbSlot.h).
//
// Tick-domain reverb: a feedback delay network of eight lines mixed through an
// energy-preserving matrix, per side. Pedal p. 24: "a dense cluster of echoes that can be
// smudged and softened into a beautiful haze".
//
// Time sets the size (line lengths) and the decay. Modify is the smear ("leave at min for
// multi-tap delay, crank to max for reverb"). It turns up two things at once: the mixing
// between the lines (at min each line recirculates on its own, so you hear separate trains
// of echoes; at max every echo feeds all eight, a dense reverb) and allpass diffusers at the
// input and inside every line, sized with the lines, which blur each echo into the next.
//
// What makes it sound expensive rather than metallic:
// - Line lengths in ratios that never line up, so the echoes don't reinforce one another.
// - Every line decays at the same rate per second (its gain follows its length).
// - Highs die sooner than lows: each line has a low-pass set so the top end's decay is a
//   share of the body's, a smaller share for longer Times, as in a real room.
// - Slow shimmer: what you hear is read from each line at a position that drifts by a
//   millisecond or two, at slow rates that never line up. It moves the heard tail by a few
//   cents and breaks up any note that would otherwise ring. It is outside the feedback, so
//   the tail itself stays clean and Freeze holds exactly.
// All of it runs per tick, so Clock changes its speed and colour like everything else.
//
// Freeze stops the input and holds the tail: no damping, unity gain, the mixing keeps the
// energy, and the safety clip in the loop is exactly transparent at normal levels, so
// nothing decays.
//
// Stereo (pp. 36-39): two identical tanks, one per side. With Spread off each side's reverb
// stays on its side, so the input's stereo image is kept (a mono input gives a centred
// reverb). With Spread on, each line's echoes are panned to their own place, so the
// reflections scatter across the field; Stereo Width sets how far.
//
// Constants are first guesses, to be tuned by ear against the pedal's reverb clips.
class EightLineReverb
{
public:
    // Shown on the slot's selector (ReverbSlot.h).
    static constexpr const char* name = "8-line";
    // Output trim in the slot, so the reverbs on the selector are equally loud.
    static constexpr float slotLevel = 1.0f;
    // Uses every voicing control (Voicing.h).
    static constexpr VoicingSupport supports {};

    static constexpr int minimumSize = 600;
    static constexpr int maximumSize = 15000;
    static constexpr int lineCount = 8;
    // The lines have room for twice the largest Time, for the voicing's Size (Hall).
    static constexpr int bufferSize = 2 * maximumSize;
    // Line lengths as a share of the size, about evenly spaced in log, nudged so no two are
    // near a simple ratio (no pair within 2% of anything with a denominator up to 5).
    static constexpr std::array<float, lineCount> lineShare { 0.330f, 0.379f, 0.448f, 0.521f, 0.639f, 0.705f, 0.816f, 1.0f };

    // Matched loudness: at a musical level the wet comes out within a few dB of the input
    // at any Time/Modify, for noise and for steady tones. Louder input is held under
    // 0 dBFS by the capsule's output soft clip.
    static constexpr float outputLevel = 0.35f;
    // Twice the lines of the old four-line tank: feed each at 1/sqrt 2 so the total stays put.
    static constexpr float feedLevel = 0.70710678f;

    // The diffuser inside each line is this share of the line's length, so the blur scales
    // with the room: a few ms in a small one, tens of ms in a big one.
    static constexpr float inLineShare = 0.17f;
    static constexpr int inLineMaximum = static_cast<int> (inLineShare * static_cast<float> (bufferSize)) + 2;

    // Shimmer: how far each heard tap drifts at full Modify (ticks, about 1.8 ms at the top Clock step) and
    // each line's drift period (ticks, about 2.4 to 5 s at the top step: 0.2 to 0.4 Hz).
    // Together a few cents of pitch movement, not a chorus wobble.
    static constexpr float shimmerDepth = 112.0f;
    static constexpr std::array<double, lineCount> shimmerPeriod { 151000.0, 263000.0, 190000.0, 307000.0, 173000.0, 241000.0, 281000.0, 211000.0 };

    // The signs each line is fed with and heard with. The full smear mix is a Hadamard
    // matrix; feeding every line the same (or hearing them in plain alternation) lines up with
    // one of its rows, so the sound would go round in a few fixed patterns. These patterns
    // spread across its rows instead (as evenly as eight signs can), so the echoes scatter.
    static constexpr std::array<float, lineCount> inputSign { 1.0f, 1.0f, 1.0f, -1.0f, 1.0f, -1.0f, -1.0f, -1.0f };
    static constexpr std::array<float, lineCount> outputSign { 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f };

    // Where each line's echoes sit with Spread on, at full Stereo Width (-1 left, +1 right).
    // Spread evenly, alternating sides, centred overall.
    static constexpr std::array<float, lineCount> scatter { -1.0f, 3.0f / 7.0f, -5.0f / 7.0f, 1.0f, -1.0f / 7.0f, 5.0f / 7.0f, -3.0f / 7.0f, 1.0f / 7.0f };

    EightLineReverb()
    {
        setShimmerRate (1.0f);
        resetShimmer();
        update();
    }

    void reset() noexcept
    {
        left.clear();
        right.clear();
        size = targetSize;
        resetShimmer();
        update();
    }

    // Clear the old tail a chunk per tick while this mode is not playing.
    void startClear() noexcept { clearCursor = 0; }
    bool clearDone() const noexcept { return clearCursor < 0; }
    bool clearStep() noexcept
    {
        if (clearCursor < 0)
            return true;
        left.clearRange (clearCursor, clearChunk);
        right.clearRange (clearCursor, clearChunk);
        clearCursor += clearChunk;
        if (clearCursor >= left.capacity())
            clearCursor = -1;
        return clearCursor < 0;
    }

    void setSpread (bool on, float width) noexcept
    {
        spread.on = on;
        stereoWidth = std::clamp (width, 0.0f, 1.0f);
    }

    // Size (longest line, in ticks) and per-pass decay for a Time position 0..1.
    static float sizeFor (float time) noexcept { return static_cast<float> (minimumSize) + time * time * static_cast<float> (maximumSize - minimumSize); }
    static float decayFor (float time) noexcept { return 0.3f + 0.56f * time; }
    // How long the top end lasts against the body: half as long at short Times, under a
    // third at long ones.
    static float brightDecayShare (float time) noexcept { return 0.5f - 0.22f * time; }

    // Rough RT60 in ticks (time to fall 60 dB), from the longest line and its decay per
    // pass. Ignores the diffusers, so it is an estimate for the UI readout only.
    static double decayTicksFor (float time) noexcept
    {
        return static_cast<double> (sizeFor (time)) * std::log (0.001) / std::log (static_cast<double> (decayFor (time)));
    }

    // For the readouts (listening build): the longest line in ticks (the room), and the
    // damping low-pass's corner on the longest line in cycles per tick (0: no damping).
    static double roomTicksFor (float time, float size) noexcept
    {
        return std::min (static_cast<double> (sizeFor (std::clamp (time, 0.0f, 1.0f)) * size), static_cast<double> (bufferSize));
    }
    static double dampingCyclesFor (float time, const Voicing& v) noexcept
    {
        const auto t = std::clamp (time, 0.0f, 1.0f);
        auto logDecay = std::log (decayFor (t));
        if (std::abs (v.size - v.decay) > 1.0e-6f)
            logDecay = std::min (logDecay * v.size / v.decay, -0.0005f);
        const auto brightExtra = 1.0f / std::clamp (brightDecayShare (t) * v.brightness, 0.05f, 0.95f) - 1.0f;
        return cyclesFor (lowPassFor (std::exp (logDecay * brightExtra)));
    }
    // A one-pole low-pass's corner (cycles per tick) from its coefficient; 0 when it passes all.
    static double cyclesFor (float coefficient) noexcept
    {
        return coefficient >= 0.999f ? 0.0 : -std::log (1.0 - static_cast<double> (coefficient)) / 6.283185307179586;
    }

    // Called every tick. Cheap: the per-line coefficients are worked out again only every
    // few ticks while Time or Modify moves (and at once when Freeze changes).
    void set (float time, float modify, bool freezeOn) noexcept
    {
        const auto t = std::clamp (time, 0.0f, 1.0f);
        const auto m = std::clamp (modify, 0.0f, 1.0f);
        targetSize = std::min (sizeFor (t) * voicing.size, static_cast<float> (bufferSize));
        if (freezeOn != frozen)
        {
            frozen = freezeOn;
            timeSetting = t;
            modifySetting = m;
            update();
            return;
        }
        if (std::abs (t - timeSetting) > 1.0e-6f || std::abs (m - modifySetting) > 1.0e-6f)
        {
            timeSetting = t;
            modifySetting = m;
            stale = true;
        }
    }

    // Voicing on top of Time and Modify (listening build). The default changes nothing.
    void setVoicing (const Voicing& next) noexcept
    {
        const auto differs = [] (float a, float b) { return std::abs (a - b) > 1.0e-6f; };
        if (differs (next.modRate, voicing.modRate))
            setShimmerRate (next.modRate);
        if (differs (next.size, voicing.size) || differs (next.decay, voicing.decay) || differs (next.brightness, voicing.brightness)
            || differs (next.diffusion, voicing.diffusion) || differs (next.modDepth, voicing.modDepth) || differs (next.modRate, voicing.modRate))
        {
            voicing = next;
            stale = true;
        }
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        if (stale && ++sinceUpdate >= updateEvery)
            update();

        // Size glides so Time moves are a short slur (and a pitch warp), not a jump.
        size += 0.0005f * (targetSize - size);

        // Shimmer phases: one rotation per line, kept on the unit circle.
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto c = shimmerCos[i] * rotateCos[i] - shimmerSin[i] * rotateSin[i];
            const auto s = shimmerSin[i] * rotateCos[i] + shimmerCos[i] * rotateSin[i];
            const auto fix = 1.5f - 0.5f * (c * c + s * s);
            shimmerCos[i] = c * fix;
            shimmerSin[i] = s * fix;
        }

        const Shape shape { size, coefficients, shimmerSin, frozen };
        const auto& tapL = left.tick (inL, shape);
        const auto& tapR = right.tick (inR, shape);

        // Spread off: each side's own reverb, its lines signed so they decorrelate.
        // Spread on: every line of both tanks panned to its own place. At zero width the two
        // agree exactly for a mono input, so Width and the switch move smoothly.
        const auto level = outputLevel * coefficients.levelCompensation;
        const auto amount = spread.next();
        auto ownL = 0.0f, ownR = 0.0f, scatteredL = 0.0f, scatteredR = 0.0f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto sign = outputSign[i];
            ownL += sign * tapL[i];
            ownR += sign * tapR[i];
            if (amount > 0.0f)
            {
                auto l = 0.5f * sign * (tapL[i] + tapR[i]);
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
    static constexpr int updateEvery = 16;
    static constexpr int clearChunk = 1024;

    // Everything Time, Modify and Freeze decide, worked out together.
    struct Coefficients
    {
        float inputDiffusion = 0.0f, lineDiffusion = 0.0f, mixCos = 1.0f, mixSin = 0.0f;
        float levelCompensation = 1.0f;
        float shimmerDepth = 0.0f;
        std::array<float, lineCount> gain {};
        std::array<float, lineCount> damping {};
    };

    struct Shape
    {
        float size;
        const Coefficients& k;
        const std::array<float, lineCount>& shimmer;
        bool frozen;
    };

    void setShimmerRate (float rate) noexcept
    {
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto step = 6.283185307179586 * static_cast<double> (rate) / shimmerPeriod[i];
            rotateCos[i] = static_cast<float> (std::cos (step));
            rotateSin[i] = static_cast<float> (std::sin (step));
        }
    }

    void resetShimmer() noexcept
    {
        // Start the lines at spread-out phases, so they never move together.
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto phase = 6.283185307179586 * static_cast<double> (i) / lineCount;
            shimmerCos[i] = static_cast<float> (std::cos (phase));
            shimmerSin[i] = static_cast<float> (std::sin (phase));
        }
    }

    // The tank's safety net: exactly transparent below the knee, then a soft curve that never
    // passes 1. A soft clip that bends at every level (as a plain one does) takes a little off
    // every pass, so a frozen tail would fade by about 10 dB a minute; this one only acts on
    // peaks near full scale.
    static constexpr float knee = 0.6f;
    static float safety (float x) noexcept
    {
        const auto size = std::abs (x);
        if (size <= knee)
            return x;
        const auto bent = knee + (1.0f - knee) * softClip ((size - knee) / (1.0f - knee));
        return x < 0.0f ? -bent : bent;
    }

    // One-pole low-pass coefficient (y += a (x - y)) whose gain at an eighth of the tick
    // rate is `target` (0 < target <= 1).
    static float lowPassFor (float target) noexcept
    {
        if (target >= 0.9999f)
            return 1.0f;
        const auto m2 = target * target;
        const auto c = 0.70710678f;   // cos (pi / 4)
        const auto b = (2.0f - 2.0f * m2 * c) / (m2 - 1.0f);   // negative
        const auto pole = 0.5f * (-b - std::sqrt (std::max (0.0f, b * b - 4.0f)));
        return std::clamp (1.0f - pole, 0.02f, 1.0f);
    }

    void update() noexcept
    {
        stale = false;
        sinceUpdate = 0;
        auto& k = coefficients;
        const auto decay = decayFor (timeSetting);
        const auto shaped = modifySetting * std::sqrt (modifySetting);   // amount^1.5
        k.inputDiffusion = std::min (0.85f, 0.7f * shaped * voicing.diffusion);
        k.lineDiffusion = std::min (0.85f, 0.62f * shaped * voicing.diffusion);
        // Shimmer grows with the smear: none at min, so the multi-tap echoes stay crisp.
        k.shimmerDepth = shimmerDepth * std::sqrt (modifySetting) * voicing.modDepth;
        // Mixing between the lines: a rotation of each pair by up to 45 degrees, which at the
        // top is the full Hadamard mix. Rotations keep the energy for any amount.
        // Shaped (amount^2.5), so the echoes thicken evenly across the knob rather than all
        // at the start: any mixing at all quickly makes the echoes dense.
        const auto angle = 0.78539816f * modifySetting * modifySetting * std::sqrt (modifySetting);
        k.mixCos = std::cos (angle);
        k.mixSin = std::sin (angle);
        // A longer decay piles up more energy, so turn the output down to keep the level
        // about the same at every Time (1 at the middle setting).
        // Voicing: the lines are voicing.size longer, so for the tail to last voicing.decay
        // as long, each pass keeps decay^(size / decay). Never quite 1, so it still dies away.
        auto logDecay = std::log (decay);
        auto passDecay = decay;
        if (std::abs (voicing.size - voicing.decay) > 1.0e-6f)
        {
            logDecay = std::min (logDecay * voicing.size / voicing.decay, -0.0005f);
            passDecay = std::exp (logDecay);
        }
        k.levelCompensation = std::pow (std::sqrt (1.0f - passDecay * passDecay) / 0.8f, 0.7f);

        // Each line loses the same share per second of delay, so a longer line decays by
        // more per pass. Its top end loses more again: by the power 1 / share - 1 per pass,
        // so the highs' decay time is `share` of the body's.
        const auto brightExtra = 1.0f / std::clamp (brightDecayShare (timeSetting) * voicing.brightness, 0.05f, 0.95f) - 1.0f;
        for (std::size_t i = 0; i < lineCount; ++i)
        {
            const auto gain = std::exp (lineShare[i] * logDecay);
            k.gain[i] = frozen ? 1.0f : gain;
            k.damping[i] = frozen ? 1.0f : lowPassFor (std::exp (lineShare[i] * logDecay * brightExtra));
        }
    }

    // One side's reverb: eight lines mixed through the smear rotations. Returns the heard
    // taps.
    struct Tank
    {
        Tank()
            : lines { line(), line(), line(), line(), line(), line(), line(), line() },
              input { Allpass (89), Allpass (211), Allpass (347), Allpass (557) },
              inLine { stage(), stage(), stage(), stage(), stage(), stage(), stage(), stage() }
        {
        }

        static TickLine line() { return TickLine (bufferSize + 2); }
        static Allpass stage() { return Allpass (inLineMaximum); }

        int capacity() const noexcept { return lines[0].capacity(); }

        void clear() noexcept
        {
            for (auto& l : lines)
                l.clear();
            for (auto& s : input)
                s.clear();
            for (auto& s : inLine)
                s.clear();
            damped.fill (0.0f);
        }

        void clearRange (int start, int count) noexcept
        {
            for (auto& l : lines)
                l.clearRange (start, count);
            for (auto& s : input)
                s.clearRange (start, count);
            for (auto& s : inLine)
                s.clearRange (start, count);
            damped.fill (0.0f);
        }

        const std::array<float, lineCount>& tick (float in, const Shape& shape) noexcept
        {
            const auto& k = shape.k;

            // Input diffusion (Modify), then into every line.
            auto diffused = in;
            for (auto& s : input)
                diffused = s.process (diffused, k.inputDiffusion);

            // Read the line ends, damp them, and hear each line at its drifting tap.
            for (std::size_t i = 0; i < lineCount; ++i)
            {
                const auto length = std::max (2, static_cast<int> (lineShare[i] * shape.size));
                damped[i] += k.damping[i] * (lines[i].read (length) - damped[i]);
                inLine[i].setDelay (static_cast<int> (inLineShare * static_cast<float> (length)));

                const auto depth = std::min (k.shimmerDepth, 0.25f * static_cast<float> (length));
                const auto back = static_cast<float> (length) - 0.5f * depth * (1.0f + shape.shimmer[i]);
                const auto whole = static_cast<int> (back);
                const auto fraction = back - static_cast<float> (whole);
                const auto newer = lines[i].read (whole);
                heard[i] = newer + fraction * (lines[i].read (whole + 1) - newer);
            }

            // Mix by the smear amount: three layers of pair rotations (neighbours, then
            // pairs two apart, then four apart). None at min, full Hadamard / sqrt 8 at max.
            const auto c = k.mixCos, s = k.mixSin;
            auto mixed = damped;
            for (const std::size_t stride : { std::size_t { 1 }, std::size_t { 2 }, std::size_t { 4 } })
                for (std::size_t i = 0; i < lineCount; ++i)
                    if ((i & stride) == 0)
                    {
                        const auto a = mixed[i], b = mixed[i + stride];
                        mixed[i] = c * a + s * b;
                        mixed[i + stride] = s * a - c * b;
                    }

            const auto feed = shape.frozen ? 0.0f : feedLevel * diffused;
            for (std::size_t i = 0; i < lineCount; ++i)
            {
                const auto smeared = inLine[i].process (mixed[i], k.lineDiffusion);
                lines[i].write (safety (inputSign[i] * feed + k.gain[i] * smeared));
            }
            return heard;
        }

        std::array<TickLine, lineCount> lines;
        // Short input diffusers (1.4 to 9 ms at the top Clock step): long allpasses ring as
        // echoes of their own, so the input blur stays short and the in-line ones scale.
        // The same on both sides, so a mono input stays mono with Spread off.
        std::array<Allpass, 4> input;
        std::array<Allpass, lineCount> inLine;
        std::array<float, lineCount> damped {};
        std::array<float, lineCount> heard {};
    };

    Tank left, right;
    SpreadFade spread;
    Coefficients coefficients;
    Voicing voicing;
    std::array<float, lineCount> shimmerCos {}, shimmerSin {}, rotateCos {}, rotateSin {};
    float stereoWidth = 0.5f;
    float size = minimumSize;
    float targetSize = minimumSize;
    float timeSetting = 0.5f;
    float modifySetting = 0.5f;
    int sinceUpdate = 0;
    int clearCursor = -1;
    bool stale = false;
    bool frozen = false;
};
}
