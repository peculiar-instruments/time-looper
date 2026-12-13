#pragma once

#include "../TickMath.h"
#include "EightLineReverb.h"
#include "Voicing.h"
#include <array>

namespace timelooper
{
// One of the reverbs that fit the wet engine's reverb slot (ReverbSlot.h): the plate from
// Jon Dattorro, "Effect Design, Part 1: Reverberator and Other Filters" (J. Audio Eng. Soc.,
// 1997), written here from the paper's figure and tables, in the tick domain. It is the
// figure-of-eight tank behind many classic studio plates: smooth, dense from the start, and
// bright, with a slow wobble in the tank that keeps long tails from ringing.
//
// The shape, as in the paper:
// - A gentle low-pass, then four input allpass diffusers in series.
// - A tank of two halves, each feeding the other: a modulated allpass, a delay, a damping
//   low-pass, the decay gain, a second allpass and a second delay.
// - Each output side is a sum of seven taps taken all round the tank, with signs, so the
//   two sides are different but equally dense.
//
// The paper's lengths are at 29761 Hz; here they are scaled to the tick rate (about
// 62.5k ticks/s at the top Clock step), so at the top step the plate is the paper's size.
// Time scales the whole tank (a small plate to a big one) and sets the decay; Modify is the
// smear, as on every reverb in the slot: at min the diffusers are off, so the tank's echoes
// are heard separately, and at max it is the paper's full diffusion plus the tank wobble.
//
// The tail lasts as long as the 8-line's at the same Time (the decay gain is worked out from
// that RT60 and the tank's length), so the Time readout and the A/B both line up.
//
// Freeze stops the input and holds the tail: unity decay, no damping; the allpasses keep
// the energy, and the safety clip is transparent at normal levels.
//
// Stereo: like the other reverbs, two identical tanks, one per side. Spread off: each side
// hears its own tank's left taps, so the input's image is kept and a mono input gives a
// centred plate. Spread on: the plate's own stereo (left and right taps), Stereo Width
// setting how wide.
class DattorroReverb
{
public:
    static constexpr const char* name = "Dattorro";
    // Output trim in the slot, so the reverbs on the selector are equally loud (matched by a
    // test against the 8-line).
    static constexpr float slotLevel = 1.0f;
    static constexpr VoicingSupport supports {};

    // Paper lengths (samples at 29761 Hz) to ticks at the top Clock step.
    static constexpr float tickScale = 62500.0f / 29761.0f;
    // The tank can be up to this many times the paper's size (big Time and Size).
    static constexpr float maximumScale = 2.0f;
    static constexpr float minimumScale = 0.3f;

    // Loudness, set against the 8-line by the slot's level test.
    static constexpr float outputLevel = 0.65f;

    DattorroReverb()
    {
        setModRate (1.0f);
        update();
    }

    void reset() noexcept
    {
        left.clear();
        right.clear();
        scale = targetScale;
    }

    void startClear() noexcept { clearCursor = 0; }
    bool clearDone() const noexcept { return clearCursor < 0; }
    bool clearStep() noexcept
    {
        if (clearCursor < 0)
            return true;
        left.clearRange (clearCursor, clearChunk);
        right.clearRange (clearCursor, clearChunk);
        clearCursor += clearChunk;
        if (clearCursor >= Tank::capacity())
            clearCursor = -1;
        return clearCursor < 0;
    }

    void setSpread (bool on, float width) noexcept
    {
        spread.on = on;
        stereoWidth = std::clamp (width, 0.0f, 1.0f);
    }

    // The tank's size for a Time position: the paper's plate at about two thirds of Time.
    static float scaleFor (float time) noexcept { return minimumScale + 1.6f * time * time; }

    // For the readouts: the longest delay in the tank (the room), and the damping
    // low-pass's corner in cycles per tick (0: no damping).
    static float tankScaleFor (float time, float size) noexcept
    {
        return std::clamp (scaleFor (std::clamp (time, 0.0f, 1.0f)) * size, minimumScale * 0.5f, maximumScale);
    }
    static double roomTicksFor (float time, float size) noexcept { return 4453.0 * tickScale * tankScaleFor (time, size); }
    static float dampingFor (float brightness) noexcept
    {
        // About 6 kHz at the top Clock step for a plate (bright), moved by brightness squared:
        // about 1.5 kHz (darker x2) to the top of the band (brighter x2).
        const auto cutoff = 6000.0f / 62500.0f * brightness * brightness;
        return std::clamp (1.0f - std::exp (-6.2831853f * cutoff), 0.05f, 1.0f);
    }
    static double dampingCyclesFor (float, const Voicing& v) noexcept
    {
        const auto a = dampingFor (v.brightness);
        return a >= 0.999f ? 0.0 : -std::log (1.0 - static_cast<double> (a)) / 6.283185307179586;
    }

    // The same tail length as the 8-line at this Time.
    static double decayTicksFor (float time) noexcept { return EightLineReverb::decayTicksFor (time); }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        const auto t = std::clamp (time, 0.0f, 1.0f);
        const auto m = std::clamp (modify, 0.0f, 1.0f);
        if (freezeOn != frozen || std::abs (t - timeSetting) > 1.0e-6f || std::abs (m - modifySetting) > 1.0e-6f)
        {
            frozen = freezeOn;
            timeSetting = t;
            modifySetting = m;
            update();
        }
    }

    void setVoicing (const Voicing& next) noexcept
    {
        const auto differs = [] (float a, float b) { return std::abs (a - b) > 1.0e-6f; };
        if (differs (next.modRate, voicing.modRate))
            setModRate (next.modRate);
        if (differs (next.size, voicing.size) || differs (next.decay, voicing.decay) || differs (next.brightness, voicing.brightness)
            || differs (next.diffusion, voicing.diffusion) || differs (next.modDepth, voicing.modDepth) || differs (next.modRate, voicing.modRate))
        {
            voicing = next;
            update();
        }
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        // Size glides, so Time moves are a short slur rather than a jump.
        scale += 0.0005f * (targetScale - scale);

        // The tank wobble: two slow sines in quadrature, one per half.
        const auto c = wobbleCos * rotateCos - wobbleSin * rotateSin;
        const auto s = wobbleSin * rotateCos + wobbleCos * rotateSin;
        const auto fix = 1.5f - 0.5f * (c * c + s * s);
        wobbleCos = c * fix;
        wobbleSin = s * fix;

        const Shape shape { scale, coefficients, wobbleSin, wobbleCos, frozen };
        float aL = 0, bL = 0, aR = 0, bR = 0;
        left.tick (inL, shape, aL, bL);
        right.tick (inR, shape, aR, bR);

        // Spread off: each side its own tank's left taps. Spread on: the plate's stereo, by
        // Width. At zero width the two agree for a mono input, so the switch moves smoothly.
        const auto amount = spread.next();
        auto l = aL, r = aR;
        if (amount > 0.0f)
        {
            const auto plateL = 0.5f * (aL + aR), plateR = 0.5f * (bL + bR);
            const auto mid = 0.5f * (plateL + plateR), side = 0.5f * (plateL - plateR) * stereoWidth;
            l += amount * (mid + side - l);
            r += amount * (mid - side - r);
        }
        const auto level = outputLevel * coefficients.levelCompensation;
        outL = level * l;
        outR = level * r;
    }

private:
    static constexpr int clearChunk = 1024;

    struct Coefficients
    {
        float bandwidth = 0.75f;
        std::array<float, 4> inputGain {};
        float decayDiffusion1 = 0.7f, decayDiffusion2 = 0.5f;
        float decay = 0.5f;
        float damping = 0.7f;
        float wobble = 0.0f;
        float levelCompensation = 1.0f;
    };

    struct Shape
    {
        float scale;
        const Coefficients& k;
        float wobbleA, wobbleB;
        bool frozen;
    };

    // The paper's lengths (samples at 29761 Hz).
    static constexpr std::array<float, 4> inputLength { 142.0f, 107.0f, 379.0f, 277.0f };
    static constexpr std::array<float, 4> inputGainFull { 0.75f, 0.75f, 0.625f, 0.625f };
    // Each half: modulated allpass, delay, allpass, delay.
    static constexpr std::array<float, 4> halfA { 672.0f, 4453.0f, 1800.0f, 3720.0f };
    static constexpr std::array<float, 4> halfB { 908.0f, 4217.0f, 2656.0f, 3163.0f };
    // The tank wobble's depth (paper: 16 samples).
    static constexpr float wobbleDepth = 16.0f;
    // One trip round the tank, at scale 1 (samples at 29761 Hz).
    static constexpr float roundTrip = 672.0f + 4453.0f + 1800.0f + 3720.0f + 908.0f + 4217.0f + 2656.0f + 3163.0f;

    static constexpr int lineFor (float paperLength) noexcept
    {
        return static_cast<int> (paperLength * tickScale * maximumScale) + 64;
    }

    void setModRate (float rate) noexcept
    {
        // About 1 Hz at the top Clock step, as in the paper.
        const auto step = 6.283185307179586 * static_cast<double> (rate) / 62500.0;
        rotateCos = static_cast<float> (std::cos (step));
        rotateSin = static_cast<float> (std::sin (step));
    }

    static float safety (float x) noexcept
    {
        constexpr float knee = 0.6f;
        const auto size = std::abs (x);
        if (size <= knee)
            return x;
        const auto bent = knee + (1.0f - knee) * softClip ((size - knee) / (1.0f - knee));
        return x < 0.0f ? -bent : bent;
    }

    void update() noexcept
    {
        auto& k = coefficients;
        targetScale = tankScaleFor (timeSetting, voicing.size);
        // Modify is the smear: diffusion and wobble grow with it, none at min.
        const auto smear = std::sqrt (modifySetting);
        const auto diffusion = std::clamp (smear * voicing.diffusion, 0.0f, 1.13f);
        for (std::size_t i = 0; i < 4; ++i)
            k.inputGain[i] = inputGainFull[i] * diffusion;
        k.decayDiffusion1 = std::min (0.85f, 0.7f * diffusion);
        k.wobble = wobbleDepth * tickScale * smear * voicing.modDepth;

        // Decay gain for the 8-line's RT60 at this Time (times Decay). As in the paper it is
        // applied twice in each half of the tank (after the damping, and into the other
        // half), so each half loses decay^2: 60 dB in rt60 means decay = 10^(-1.5 halfTrip / rt60).
        const auto rt60 = static_cast<float> (decayTicksFor (timeSetting)) * voicing.decay;
        const auto halfTrip = 0.5f * roundTrip * tickScale * targetScale;
        const auto decay = std::min (0.9995f, std::pow (10.0f, -1.5f * halfTrip / std::max (rt60, 1.0f)));
        k.decay = frozen ? 1.0f : decay;
        // The paper's second tank diffusion follows the decay.
        k.decayDiffusion2 = std::clamp (decay + 0.15f, 0.25f, 0.5f) * std::min (1.0f, diffusion);
        // Damping: a one-pole low-pass in the tank (dampingFor), as strong as on the others.
        k.damping = frozen ? 1.0f : dampingFor (voicing.brightness);
        // A longer decay piles up more energy: turn the output down to keep the level even.
        k.levelCompensation = std::pow (std::sqrt (1.0f - decay * decay) / 0.8f, 0.7f);
    }

    // A delay line with taps, for the tank.
    struct Delay
    {
        explicit Delay (float paperLength) : line (lineFor (paperLength)) {}
        TickLine line;
        float out = 0.0f;
        float process (float in, int length) noexcept
        {
            out = line.read (length - 1);
            line.write (in);
            return out;
        }
        float tap (int ticks) const noexcept { return line.read (ticks); }
    };

    // An allpass with taps and an optionally fractional (wobbling) length.
    struct TankAllpass
    {
        explicit TankAllpass (float paperLength) : line (lineFor (paperLength) + 64) {}
        TickLine line;
        float process (float in, float length, float gain) noexcept
        {
            const auto back = std::max (1.0f, length) - 1.0f;
            const auto whole = static_cast<int> (back);
            const auto fraction = back - static_cast<float> (whole);
            const auto a = line.read (whole);
            const auto delayed = a + fraction * (line.read (whole + 1) - a);
            const auto v = in + gain * delayed;
            line.write (v);
            return delayed - gain * v;
        }
        float tap (int ticks) const noexcept { return line.read (ticks); }
    };

    struct Tank
    {
        Tank()
            : input { TankAllpass (inputLength[0]), TankAllpass (inputLength[1]), TankAllpass (inputLength[2]), TankAllpass (inputLength[3]) },
              apA1 (halfA[0]), apA2 (halfA[2]), apB1 (halfB[0]), apB2 (halfB[2]),
              dA1 (halfA[1]), dA2 (halfA[3]), dB1 (halfB[1]), dB2 (halfB[3])
        {
        }

        // The longest line's buffer (TickLine rounds up to a power of two), without
        // building one: clearStep runs on the audio thread.
        static constexpr int capacity() noexcept
        {
            int size = 1;
            while (size < lineFor (4453.0f) + 64)
                size <<= 1;
            return size;
        }

        template <typename Action>
        void forEachLine (Action&& action) noexcept
        {
            for (auto& stage : input)
                action (stage.line);
            for (auto* stage : { &apA1, &apA2, &apB1, &apB2 })
                action (stage->line);
            for (auto* stage : { &dA1, &dA2, &dB1, &dB2 })
                action (stage->line);
        }

        void clear() noexcept
        {
            forEachLine ([] (TickLine& line) { line.clear(); });
            bandwidth = dampA = dampB = 0.0f;
        }

        void clearRange (int start, int count) noexcept
        {
            forEachLine ([&] (TickLine& line) { line.clearRange (start, count); });
            bandwidth = dampA = dampB = 0.0f;
        }

        // One tick: the plate's left (a) and right (b) output sums.
        void tick (float in, const Shape& shape, float& a, float& b) noexcept
        {
            const auto& k = shape.k;
            const auto length = [&] (float paper) { return std::max (2, static_cast<int> (paper * tickScale * shape.scale)); };
            const auto at = [&] (float paper) { return std::max (1, static_cast<int> (paper * tickScale * shape.scale)); };

            // Input: a gentle low-pass and four diffusers (fixed lengths: the plate's onset).
            bandwidth += k.bandwidth * ((shape.frozen ? 0.0f : in) - bandwidth);
            auto x = bandwidth;
            for (std::size_t i = 0; i < 4; ++i)
                x = input[i].process (x, inputLength[i] * tickScale, k.inputGain[i]);

            // The tank: each half is fed the input and the other half's end.
            const auto feedA = safety (x + k.decay * dB2.out);
            const auto feedB = safety (x + k.decay * dA2.out);

            auto sa = apA1.process (feedA, halfA[0] * tickScale * shape.scale + k.wobble * shape.wobbleA, -k.decayDiffusion1);
            sa = dA1.process (sa, length (halfA[1]));
            dampA += k.damping * (sa - dampA);
            sa = apA2.process (k.decay * dampA, halfA[2] * tickScale * shape.scale, k.decayDiffusion2);
            dA2.process (sa, length (halfA[3]));

            auto sb = apB1.process (feedB, halfB[0] * tickScale * shape.scale + k.wobble * shape.wobbleB, -k.decayDiffusion1);
            sb = dB1.process (sb, length (halfB[1]));
            dampB += k.damping * (sb - dampB);
            sb = apB2.process (k.decay * dampB, halfB[2] * tickScale * shape.scale, k.decayDiffusion2);
            dB2.process (sb, length (halfB[3]));

            // The paper's output taps (Table 2), scaled with the tank.
            a = dB1.tap (at (266.0f)) + dB1.tap (at (2974.0f)) - apB2.tap (at (1913.0f)) + dB2.tap (at (1996.0f))
                - dA1.tap (at (1990.0f)) - apA2.tap (at (187.0f)) - dA2.tap (at (1066.0f));
            b = dA1.tap (at (353.0f)) + dA1.tap (at (3627.0f)) - apA2.tap (at (1228.0f)) + dA2.tap (at (2673.0f))
                - dB1.tap (at (2111.0f)) - apB2.tap (at (335.0f)) - dB2.tap (at (121.0f));
        }

        std::array<TankAllpass, 4> input;
        TankAllpass apA1, apA2, apB1, apB2;
        Delay dA1, dA2, dB1, dB2;
        float bandwidth = 0.0f, dampA = 0.0f, dampB = 0.0f;
    };

    Tank left, right;
    SpreadFade spread;
    Coefficients coefficients;
    Voicing voicing;
    float wobbleCos = 1.0f, wobbleSin = 0.0f, rotateCos = 1.0f, rotateSin = 0.0f;
    float stereoWidth = 0.5f;
    float scale = 1.0f;
    float targetScale = 1.0f;
    float timeSetting = 0.5f;
    float modifySetting = 0.5f;
    int clearCursor = -1;
    bool frozen = false;
};
}
