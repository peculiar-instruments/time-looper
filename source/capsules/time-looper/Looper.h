#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace timelooper
{
enum class LoopMode { tape = 0, stretch = 1, env = 2 };

// Always-recording loop buffer with three playback modes (Tape, Stretch, Env).
//
// While the loop is not playing it records every tick into a fixed 64,000-tick
// buffer (about 1 s at the top Clock step, 32 s at the lowest). Turning the loop on
// plays what just happened. Recording pauses while it plays (no overdub yet) and
// resumes after it fades out.
//
// If Loop is on but there is not yet enough audio (just after loading a project saved
// with Loop on, or engaging right after start), it keeps recording until there is, then
// starts looping. So Loop on is never silent.
//
//  Tape:    the last Length ticks, played at the Tape speed (pedal pp. 30-31).
//  Stretch: granular time stretch of the snapshot (pp. 34-35). Length = grain size,
//           Stretch = how fast the grain start moves through the loop (none, 1.5x, 2x, 4x,
//           stalled) forward or reverse. Grains play at normal speed, so no pitch change.
//  Env:     plays the loop; while the input is above a threshold it repeats the current
//           slice instead (pp. 32-33). Length = slice size, sensitivity = threshold.
//
// All of it runs per tick on the loop buffer: no added latency, no allocation.
class Looper
{
public:
    static constexpr int bufferTicks = 64000;
    static constexpr int minimumTicks = 256;
    static constexpr int edgeTicks = 32;      // short fade at the loop boundary (declick)
    static constexpr float fadeStep = 1.0f / 512.0f;
    static constexpr float modeFadeStep = 1.0f / 256.0f;
    static constexpr float holdFadeStep = 1.0f / 64.0f;

    // One Modify knob, read by the loop mode (pedal pp. 32-35). Tape and Stretch split the
    // knob into zones, left to right; Env reads it as sensitivity. The zones are not equal:
    // their edges are the pedal's published MIDI value ranges (MIDI manual p. 8, CC19), so a
    // knob position (0..1 = CC 0..127) lands on the same setting as on the pedal.

    // Tape speeds, left to right: reverse fastest ... forward fastest.
    static constexpr std::array<float, 8> speeds { -4.0f, -2.0f, -1.0f, -0.5f, 0.5f, 1.0f, 2.0f, 4.0f };

    // Stretch, left to right: reverse none ... stalled at noon ... forward none.
    // Value = grain start movement per tick (1 = no stretch, 0 = stalled, negative = reverse).
    static constexpr std::array<float, 9> stretchRates { -1.0f, -1.0f / 1.5f, -0.5f, -0.25f, 0.0f, 0.25f, 0.5f, 1.0f / 1.5f, 1.0f };

    // Highest CC value (0..127) of each zone, left to right.
    static constexpr std::array<int, 8> speedZoneTops { 4, 23, 42, 61, 84, 97, 119, 127 };
    static constexpr std::array<int, 9> stretchZoneTops { 15, 30, 46, 60, 80, 96, 111, 126, 127 };

    // Names of the Tape and Stretch zones, for the UI readout.
    static constexpr std::array<const char*, 8> speedNames { "Rev 4x", "Rev 2x", "Rev 1x", "Rev 0.5x", "0.5x", "1x", "2x", "4x" };
    static constexpr std::array<const char*, 9> stretchNames { "Rev none", "Rev 1.5x", "Rev 2x", "Rev 4x", "Stalled", "4x", "2x", "1.5x", "None" };

    // Loop length in ticks for a Length position 0..1 (Tape). In Stretch and Env, Length is
    // the slice size over the same range, up to the whole loop: the pedal's slices run from
    // "microscopic grains" to "short phrases", "closer to your full loop" at max (pp. 32-35,
    // first-generation manual).
    static int lengthFor (float lengthAmount) noexcept
    {
        const auto shaped = lengthAmount * lengthAmount;
        return std::clamp (static_cast<int> (static_cast<float> (minimumTicks) + shaped * static_cast<float> (bufferTicks - minimumTicks)),
                           minimumTicks, bufferTicks);
    }
    static int sliceFor (int lengthTicks) noexcept { return std::clamp (lengthTicks, minimumTicks, bufferTicks); }

    // Which zone a Modify position 0..1 is in, given each zone's highest CC value.
    template <std::size_t N>
    static std::size_t zone (float modify, const std::array<int, N>& zoneTops) noexcept
    {
        const auto cc = static_cast<int> (std::lround (std::clamp (modify, 0.0f, 1.0f) * 127.0f));
        for (std::size_t i = 0; i < N; ++i)
            if (cc <= zoneTops[i])
                return i;
        return N - 1;
    }
    static std::size_t speedZone (float modify) noexcept { return zone (modify, speedZoneTops); }
    static std::size_t stretchZone (float modify) noexcept { return zone (modify, stretchZoneTops); }

    Looper()
    {
        left.assign (bufferTicks, 0.0f);
        right.assign (bufferTicks, 0.0f);
    }

    void reset() noexcept
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        writeIndex = recorded = 0;
        playing = false;
        gain = 0.0f;
        position = 0.0;
        envelope = 0.0f;
        holding = false;
        holdGain = 0.0f;
        modeGain = 1.0f;
        shown = requestedMode;
    }

    // lengthAmount 0..1, modify 0..1: Tape speed zone, Stretch zone, or Env sensitivity
    // (1 = triggers on the quietest input), depending on `mode`.
    void set (bool on, float lengthAmount, LoopMode mode, float modify) noexcept
    {
        engaged = on;
        speed = speeds[speedZone (modify)];
        stretchRate = stretchRates[stretchZone (modify)];
        const auto sensitivity = modify;
        length = lengthFor (lengthAmount);
        sliceTicks = sliceFor (length);
        const auto open = 1.0f - std::clamp (sensitivity, 0.0f, 1.0f);
        threshold = 0.002f + 0.3f * open * open;
        requestedMode = mode;
        if (!playing)
            shown = mode;
    }

    // True while Loop is on but still gathering enough audio before it plays.
    bool isWaiting() const noexcept { return engaged && !playing; }
    bool isPlaying() const noexcept { return playing; }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        if (!playing && engaged && recorded >= ticksNeeded())
        {
            // Snapshot "what just happened".
            endIndex = writeIndex;
            available = recorded;
            position = 0.0;
            playing = true;
            modeGain = 1.0f;
            shown = requestedMode;
            startMode();
        }

        if (!playing)
        {
            left[static_cast<std::size_t> (writeIndex)] = inLeft;
            right[static_cast<std::size_t> (writeIndex)] = inRight;
            writeIndex = writeIndex + 1 == bufferTicks ? 0 : writeIndex + 1;
            recorded = std::min (recorded + 1, bufferTicks);
            outLeft = outRight = 0.0f;
            return;
        }

        gain = engaged ? std::min (1.0f, gain + fadeStep) : std::max (0.0f, gain - fadeStep);
        if (!engaged && gain <= 0.0f)
        {
            playing = false;
            outLeft = outRight = 0.0f;
            return;
        }

        // Changing the loop mode fades out, restarts the new mode from the current spot, fades in.
        if (requestedMode != shown)
        {
            modeGain -= modeFadeStep;
            if (modeGain <= 0.0f)
            {
                modeGain = 0.0f;
                shown = requestedMode;
                startMode();
            }
        }
        else if (modeGain < 1.0f)
        {
            modeGain = std::min (1.0f, modeGain + modeFadeStep);
        }

        float l = 0.0f, r = 0.0f;
        switch (shown)
        {
            case LoopMode::tape: tickTape (l, r); break;
            case LoopMode::stretch: tickStretch (l, r); break;
            case LoopMode::env: tickEnv (inLeft, inRight, l, r); break;
        }
        const auto level = gain * modeGain;
        outLeft = level * l;
        outRight = level * r;
    }

private:
    struct Grain
    {
        double start = 0.0;
        int length = 1024;
        int phase = 0;
    };

    int ticksNeeded() const noexcept
    {
        // Tape needs a full Length; Stretch and Env need at least one slice.
        return requestedMode == LoopMode::tape ? length : sliceTicks;
    }

    int window() const noexcept
    {
        return shown == LoopMode::tape ? std::min (length, available) : available;
    }

    int currentSlice() const noexcept
    {
        return std::clamp (sliceTicks, 16, std::max (16, available));
    }

    // Starts the shown mode from the current play position.
    void startMode() noexcept
    {
        const auto span = static_cast<double> (window());
        position = std::fmod (position, span);
        if (position < 0.0)
            position += span;
        if (shown == LoopMode::stretch)
        {
            const auto g = currentSlice();
            grains[0] = { position, g, 0 };
            grains[1] = { position, g, g / 2 };
        }
        else if (shown == LoopMode::env)
        {
            holding = false;
            holdGain = 0.0f;
            envelope = 0.0f;
        }
    }

    // Interpolated read of the snapshot at `where` ticks from its start, wrapping inside `span`.
    void sample (double where, int span, float& l, float& r) const noexcept
    {
        const auto spanD = static_cast<double> (span);
        where = std::fmod (where, spanD);
        if (where < 0.0)
            where += spanD;
        const auto whole = std::min (static_cast<int> (where), span - 1);
        const auto fraction = static_cast<float> (where - whole);
        const auto start = endIndex - available;
        const auto a = wrap (start + whole);
        const auto b = wrap (start + (whole + 1 >= span ? 0 : whole + 1));
        l = left[a] + fraction * (left[b] - left[a]);
        r = right[a] + fraction * (right[b] - right[a]);
    }

    static float edgeFade (double where, double span) noexcept
    {
        return std::min ({ 1.0f,
                           static_cast<float> (where) / static_cast<float> (edgeTicks),
                           static_cast<float> (span - where) / static_cast<float> (edgeTicks) });
    }

    void tickTape (float& l, float& r) noexcept
    {
        const auto span = window();
        // Tape plays the last `span` ticks of the snapshot, so it reads from the end of it.
        const auto spanD = static_cast<double> (span);
        position = std::fmod (position, spanD);
        if (position < 0.0)
            position += spanD;

        const auto whole = static_cast<int> (position);
        const auto fraction = static_cast<float> (position - whole);
        const auto start = endIndex - span;
        const auto a = wrap (start + whole);
        const auto b = wrap (start + (whole + 1 == span ? 0 : whole + 1));
        const auto edge = edgeFade (position, spanD);
        l = edge * (left[a] + fraction * (left[b] - left[a]));
        r = edge * (right[a] + fraction * (right[b] - right[a]));
        position += static_cast<double> (speed);
    }

    void tickStretch (float& l, float& r) noexcept
    {
        l = r = 0.0f;
        const auto span = window();
        for (auto& grain : grains)
        {
            const auto x = static_cast<float> (grain.phase) / static_cast<float> (grain.length);
            const auto s = std::sin (3.14159265f * x);
            float gl, gr;
            sample (grain.start + grain.phase, span, gl, gr);
            l += s * s * gl;
            r += s * s * gr;
            if (++grain.phase >= grain.length)
            {
                grain.phase = 0;
                grain.start = position;
                grain.length = currentSlice();
            }
        }
        position += static_cast<double> (stretchRate);
        const auto spanD = static_cast<double> (span);
        position -= spanD * std::floor (position / spanD);
    }

    void tickEnv (float inLeft, float inRight, float& l, float& r) noexcept
    {
        const auto span = window();
        const auto spanD = static_cast<double> (span);

        envelope = std::max (std::max (std::abs (inLeft), std::abs (inRight)), envelope * 0.999f);
        if (!holding && envelope > threshold)
        {
            holding = true;
            sliceLength = currentSlice();
            sliceStart = std::floor (position / sliceLength) * sliceLength;
            slicePosition = position - sliceStart;
        }
        else if (holding && envelope < 0.6f * threshold)
        {
            holding = false;
        }
        holdGain = holding ? std::min (1.0f, holdGain + holdFadeStep) : std::max (0.0f, holdGain - holdFadeStep);

        // The loop keeps running underneath; the held slice repeats on top of it.
        float ll, lr;
        sample (position, span, ll, lr);
        const auto edge = edgeFade (position, spanD);
        ll *= edge;
        lr *= edge;

        l = ll;
        r = lr;
        if (holdGain > 0.0f)
        {
            float sl, sr;
            sample (sliceStart + slicePosition, span, sl, sr);
            const auto sliceEdge = edgeFade (slicePosition, static_cast<double> (sliceLength));
            l += holdGain * (sliceEdge * sl - ll);
            r += holdGain * (sliceEdge * sr - lr);
            slicePosition += 1.0;
            if (slicePosition >= static_cast<double> (sliceLength))
                slicePosition -= static_cast<double> (sliceLength);
        }

        position += 1.0;
        if (position >= spanD)
            position -= spanD;
    }

    static std::size_t wrap (int index) noexcept
    {
        index %= bufferTicks;
        return static_cast<std::size_t> (index < 0 ? index + bufferTicks : index);
    }

    std::vector<float> left, right;
    int writeIndex = 0;
    int recorded = 0;
    int endIndex = 0;
    int available = 1;
    int length = bufferTicks;
    int sliceTicks = 1024;
    double position = 0.0;
    float speed = 1.0f;
    float stretchRate = 1.0f;
    float threshold = 0.1f;
    float gain = 0.0f;
    float modeGain = 1.0f;
    bool playing = false;
    bool engaged = false;
    LoopMode requestedMode = LoopMode::tape;
    LoopMode shown = LoopMode::tape;

    std::array<Grain, 2> grains {};

    float envelope = 0.0f;
    bool holding = false;
    float holdGain = 0.0f;
    int sliceLength = 1024;
    double sliceStart = 0.0;
    double slicePosition = 0.0;
};
}
