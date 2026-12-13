#pragma once

#include "TickMath.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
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
    static constexpr float dubFadeStep = 1.0f / 256.0f;   // overdub in/out, no click
    static constexpr double dubJumpTicks = 8.0;           // a bigger move is a jump, not playback
    static constexpr float maximumLevel = 64.0f;          // +36 dBFS: only stops a runaway, never heard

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
    // `capacity` is how much the loop holds: the whole buffer, or half with Half Loop on.
    static int lengthFor (float lengthAmount, int capacity = bufferTicks) noexcept
    {
        const auto shaped = lengthAmount * lengthAmount;
        return std::clamp (static_cast<int> (static_cast<float> (minimumTicks) + shaped * static_cast<float> (capacity - minimumTicks)),
                           minimumTicks, capacity);
    }
    static int capacityFor (bool half) noexcept { return half ? bufferTicks / 2 : bufferTicks; }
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
        lastFaded.assign (bufferTicks, neverFaded);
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
        layers = 0;
        dubPasses = 0.0;
        scanBin = scanIndex = 0;
        scanPeak = 0.0f;
    }

    // The loop window in the UI (display.js). The audio thread writes it, any thread reads
    // it, lock-free. `peaks` are the loudest sample in each of `displayBins` equal parts of
    // what the window shows: while listening, the audio the loop would catch if engaged now
    // (the last full or half buffer); while playing, the caught loop. `position` is the
    // playhead 0..1 (1 while listening: the newest audio is at the right). `windowStart` is
    // where Tape's Length window begins, 0..1 (0 in the other modes). `layers` counts
    // overdubbed passes, 1 for a fresh loop, 0 while listening.
    static constexpr int displayBins = 512;
    struct Display
    {
        std::array<std::atomic<float>, displayBins> peaks {};
        std::atomic<float> position { 1.0f };
        std::atomic<float> windowStart { 0.0f };
        std::atomic<int> layers { 0 };
    };
    const Display& display() const noexcept { return shownDisplay; }

    // Measures up to `budget` samples of the loop buffer for the display, carrying on where
    // the last call stopped, so the whole picture refreshes every so often at a fixed cost.
    // Audio thread only (it reads the buffer). Never allocates; at most `budget` reads and
    // one pass over the bins.
    void scanDisplay (int budget) noexcept
    {
        const auto extent = playing ? available : std::min (recorded, capacity);
        if (extent <= 0)
        {
            for (auto& peak : shownDisplay.peaks)
                peak.store (0.0f, std::memory_order_relaxed);
            shownDisplay.position.store (1.0f, std::memory_order_relaxed);
            shownDisplay.windowStart.store (0.0f, std::memory_order_relaxed);
            shownDisplay.layers.store (0, std::memory_order_relaxed);
            return;
        }

        // Where the shown audio starts in the buffer, oldest first.
        const auto base = playing ? endIndex - available : writeIndex - extent;
        const auto extentD = static_cast<double> (extent);
        const auto tape = (playing ? shown : requestedMode) == LoopMode::tape;
        const auto tapeSpan = std::min (length, extent);
        shownDisplay.position.store (playing ? static_cast<float> (std::clamp (heard / extentD, 0.0, 1.0)) : 1.0f, std::memory_order_relaxed);
        shownDisplay.windowStart.store (tape ? static_cast<float> (extent - tapeSpan) / static_cast<float> (extent) : 0.0f, std::memory_order_relaxed);
        shownDisplay.layers.store (playing ? layers : 0, std::memory_order_relaxed);

        for (int visited = 0; budget > 0 && visited <= displayBins; ++visited)
        {
            const auto from = static_cast<int> (static_cast<std::int64_t> (scanBin) * extent / displayBins);
            const auto to = std::max (from + 1, static_cast<int> (static_cast<std::int64_t> (scanBin + 1) * extent / displayBins));
            auto i = std::clamp (scanIndex, from, to);
            for (; i < to && budget > 0; ++i, --budget)
            {
                const auto at = wrap (base + i);
                scanPeak = std::max ({ scanPeak, std::abs (left[at]), std::abs (right[at]) });
            }
            if (i < to)
            {
                scanIndex = i;
                break;
            }
            shownDisplay.peaks[static_cast<std::size_t> (scanBin)].store (std::min (1.0f, scanPeak), std::memory_order_relaxed);
            scanPeak = 0.0f;
            scanBin = scanBin + 1 == displayBins ? 0 : scanBin + 1;
            scanIndex = 0;
        }
    }

    // modify 0..1: Tape speed zone, Stretch zone, or Env sensitivity (1 = triggers on the
    // quietest input), depending on `mode`. Length is set per tick with setLength().
    void set (bool on, LoopMode mode, float modify) noexcept
    {
        engaged = on;
        speed = speeds[speedZone (modify)];
        stretchRate = stretchRates[stretchZone (modify)];
        const auto sensitivity = modify;
        const auto open = 1.0f - std::clamp (sensitivity, 0.0f, 1.0f);
        threshold = 0.002f + 0.3f * open * open;
        requestedMode = mode;
        if (!playing)
            shown = mode;
    }

    // Length 0..1. Called every tick with the glided knob value, so a Length move is a
    // property of ticks and Clock, never of the host's block size.
    void setLength (float lengthAmount) noexcept
    {
        length = lengthFor (lengthAmount, capacity);
        sliceTicks = sliceFor (length);
    }

    // Overdub (pedal pp. 30-31): while on and the loop plays, the clean input is recorded on
    // top of the loop at the point being heard. While the loop is not playing it is armed and
    // does nothing (the always-listening capture carries on as usual).
    void setOverdub (bool on) noexcept { overdubOn = on; }

    // Half Loop (pedal p. 17, the Loop Length toggle): the loop holds half as much, so every
    // Length is half as long and engaging the loop catches only the last half-buffer. A loop
    // already playing keeps what it caught; Length's range follows at once.
    void setHalf (bool half) noexcept { capacity = capacityFor (half); }

    // Spread (pedal p. 38), at full depth (Stereo Width is for the wet channel):
    //  Tape:    the right side plays the loop forward, the left side a reversed copy.
    //  Stretch: a slow pan from side to side, faster the faster the loop moves.
    //  Env:     the loop keeps its stereo image until the input passes the threshold, then
    //           pans from side to side while the slice repeats, at a speed set by Length.
    void setSpread (bool on) noexcept { spread.on = on; }
    static constexpr double stretchPanTicks = 96000.0;   // one sweep at full stretch rate
    static constexpr double shortestEnvPanTicks = 8000.0;

    // Fade 0..1 (pedal hidden option, MIDI CC26): how much of the loop each overdubbed pass
    // keeps. 1 (the default) keeps it all; lower, the loop fades a little each pass for
    // slowly evolving loops, down to delay-like repeats at the minimum. No Dub (CC77): the
    // loop keeps nothing, so overdubbing replaces it with what you play (a pseudo-live
    // effect that tracks you more closely the higher Clock is). Both act only while
    // overdubbing.
    void setFade (float fade, bool noDub, float floorDb = defaultFloorDb) noexcept { keep = noDub ? 0.0f : keepFor (fade, floorDb); }

    // What a pass keeps for a Fade position 0..1. At the minimum it loses `floorDb` a pass
    // (default about -14 dB, repeats like a short delay); the top keeps everything. The
    // floor is a guess the manual doesn't give: the Tuning panel's Fade Floor sets it by ear.
    static constexpr float defaultFloorDb = -14.0f;
    static float keepFor (float fade, float floorDb = defaultFloorDb) noexcept
    {
        const auto floor = std::pow (10.0f, std::min (floorDb, 0.0f) / 20.0f);
        return floor + (1.0f - floor) * std::clamp (fade, 0.0f, 1.0f);
    }
    bool isOverdubbing() const noexcept { return playing && dubGain > 0.0f; }

    // True while Loop is on but still gathering enough audio before it plays.
    bool isWaiting() const noexcept { return engaged && !playing; }
    bool isPlaying() const noexcept { return playing; }

    // record: what the always-listening buffer captures (input plus wet). detect: the input
    // alone, for Env's detector.
    void tick (float recordLeft, float recordRight, float detectLeft, float detectRight, float& outLeft, float& outRight) noexcept
    {
        if (!playing && engaged && recorded >= ticksNeeded())
        {
            // Snapshot "what just happened".
            endIndex = writeIndex;
            available = std::min (recorded, capacity);
            // Positions count from the start of the snapshot. Tape starts at its window (the
            // last Length of the snapshot); Stretch and Env start at the snapshot's start.
            position = requestedMode == LoopMode::tape ? static_cast<double> (available - std::min (length, available)) : 0.0;
            playing = true;
            modeGain = 1.0f;
            shown = requestedMode;
            startMode();
            dubGain = 0.0f;
            heardValid = false;
            layers = 1;
            dubPasses = 0.0;
        }

        if (!playing)
        {
            left[static_cast<std::size_t> (writeIndex)] = recordLeft;
            right[static_cast<std::size_t> (writeIndex)] = recordRight;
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
        const auto spreading = spread.next();
        switch (shown)
        {
            case LoopMode::tape: tickTape (l, r, spreading); break;
            case LoopMode::stretch: tickStretch (l, r); break;
            case LoopMode::env: tickEnv (detectLeft, detectRight, l, r); break;
        }
        // The pans run all the time, so turning Spread on joins a sweep already moving.
        const auto stretchSweep = pan.next (stretchPanTicks / (0.5 + std::abs (static_cast<double> (stretchRate))));
        if (spreading > 0.0f && shown == LoopMode::stretch)
            autopan (spreading * stretchSweep, l, r);
        const auto envSweep = envPan.next (std::max (shortestEnvPanTicks, 4.0 * static_cast<double> (sliceTicks)));
        if (spreading > 0.0f && shown == LoopMode::env)
            autopan (spreading * holdGain * envSweep, l, r);
        const auto level = gain * modeGain;
        outLeft = level * l;
        outRight = level * r;

        // Overdub fades in and out, and stays out while the loop or a mode change fades, so
        // it never records across a jump in the play point. Only the clean input is recorded
        // (p. 30): the wet is heard but never fed back into the loop.
        const auto dubbing = overdubOn && engaged && requestedMode == shown;
        dubGain = dubbing ? std::min (1.0f, dubGain + dubFadeStep) : std::max (0.0f, dubGain - dubFadeStep);
        // Fade acts once per pass of the loop. Tape passes every window / speed ticks; Stretch
        // and Env play at normal speed but can revisit a spot within one pass (a stalled or
        // slow grain, a held slice), and must not fade it again until a whole loop has gone by.
        ++dubClock;
        const auto period = static_cast<double> (window()) / (shown == LoopMode::tape ? std::max (0.0625, static_cast<double> (std::abs (speed))) : 1.0);
        fadeGate = static_cast<std::int64_t> (0.9 * period);
        // For the display: every full pass recorded while overdubbing adds a layer. No Dub
        // replaces the loop instead, so it stays one layer.
        if (dubGain >= 1.0f && keep > 0.0f)
        {
            dubPasses += 1.0 / std::max (1.0, period);
            if (dubPasses >= 1.0)
            {
                dubPasses -= 1.0;
                ++layers;
            }
        }
        // Keep fades with the overdub too, so Fade and No Dub never cut in or out.
        overdub (detectLeft * dubGain, detectRight * dubGain, 1.0f - dubGain * (1.0f - keep));
    }

private:
    // A Stretch grain: where in the snapshot it started, and how far it has played (it
    // always plays at normal speed, so pitch is kept).
    struct Grain
    {
        double start = 0.0;
        double offset = 0.0;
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

    // Starts the shown mode from the current play position. `position` means the same in
    // every mode (ticks from the start of the snapshot), so it carries over unchanged.
    void startMode() noexcept
    {
        const auto availableD = static_cast<double> (available);
        position = std::fmod (position, availableD);
        if (position < 0.0)
            position += availableD;
        if (shown == LoopMode::stretch)
        {
            grainPhase = 0.0;
            grains[0] = { position, 0.0 };
            grains[1] = { position, 0.5 * static_cast<double> (currentSlice()) };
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

    void tickTape (float& l, float& r, float spreading) noexcept
    {
        // Tape plays the last `span` ticks of the snapshot. The read point stays where it is
        // when Length moves; only the window's start moves, and the read point wraps into the
        // window if it falls outside it.
        const auto span = window();
        const auto spanD = static_cast<double> (span);
        const auto windowStart = static_cast<double> (available - span);
        auto inWindow = std::fmod (position - windowStart, spanD);
        if (inWindow < 0.0)
            inWindow += spanD;
        position = windowStart + inWindow;

        sample (position, available, l, r);
        heard = position;
        // Spread: the left side plays the same window backwards, from its other end.
        if (spreading > 0.0f)
        {
            float reverseLeft, reverseRight;
            sample (windowStart + std::fmod (spanD - inWindow, spanD), available, reverseLeft, reverseRight);
            l += spreading * (reverseLeft - l);
        }
        const auto edge = edgeFade (inWindow, spanD);
        l *= edge;
        r *= edge;
        position += static_cast<double> (speed);
    }

    // Two grains half a grain apart, both timed by one grain clock: grain A's window is
    // sin^2 of the clock and grain B's is cos^2, so they always sum to exactly 1, whatever
    // Length does. Each grain restarts at the current position only at its own silent point.
    // Length sets how fast the clock runs, so a Length move is heard at once.
    void tickStretch (float& l, float& r) noexcept
    {
        const auto span = window();
        const auto weightA = std::sin (3.14159265358979323846 * grainPhase);
        const auto a = static_cast<float> (weightA * weightA);
        float al, ar, bl, br;
        sample (grains[0].start + grains[0].offset, span, al, ar);
        sample (grains[1].start + grains[1].offset, span, bl, br);
        // A grain reading across the snapshot's ends (newest tick beside oldest) dips there
        // with Tape's edge fade, so the seam is not heard as a click.
        const auto spanD = static_cast<double> (span);
        const auto seam = [spanD] (const Grain& g) {
            const auto where = std::fmod (g.start + g.offset, spanD);
            return edgeFade (where < 0.0 ? where + spanD : where, spanD);
        };
        const auto weightAEdge = a * seam (grains[0]), weightBEdge = (1.0f - a) * seam (grains[1]);
        l = weightAEdge * al + weightBEdge * bl;
        r = weightAEdge * ar + weightBEdge * br;
        // The louder grain is what is heard; it always plays at normal speed.
        const auto& loud = a >= 0.5f ? grains[0] : grains[1];
        heard = std::fmod (loud.start + loud.offset, static_cast<double> (span));
        if (heard < 0.0)
            heard += static_cast<double> (span);
        grains[0].offset += 1.0;
        grains[1].offset += 1.0;

        const auto before = grainPhase;
        grainPhase += 1.0 / static_cast<double> (currentSlice());
        if (grainPhase >= 1.0)
        {
            grainPhase -= std::floor (grainPhase);
            grains[0] = { position, 0.0 };   // A is silent here
        }
        if (before < 0.5 && grainPhase >= 0.5)
            grains[1] = { position, 0.0 };   // B is silent here

        position += static_cast<double> (stretchRate);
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

        // The loop runs underneath; the held slice repeats on top of it. Once the slice has
        // fully taken over, the loop waits, so tapping makes it "slow to a crawl" and it
        // resumes from where it was interrupted (pedal p. 32).
        float ll, lr;
        sample (position, span, ll, lr);
        const auto edge = edgeFade (position, spanD);
        ll *= edge;
        lr *= edge;

        l = ll;
        r = lr;
        heard = holdGain >= 0.5f ? std::fmod (sliceStart + slicePosition, spanD) : position;
        if (heard < 0.0)
            heard += spanD;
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

        if (!holding || holdGain < 1.0f)
        {
            position += 1.0;
            if (position >= spanD)
                position -= spanD;
        }
    }

    // Records the input where the loop is being heard. Each tick the play point moves on by
    // the playback speed; the input is spread over every loop tick it passed (2x, 4x) or
    // averaged into the one it reached (0.5x), so it plays back at the pitch it was played
    // whenever the loop runs at the speed it was recorded at, and stays where it was played
    // when Clock moves (p. 31). Layers are summed cleanly with the buffer's float headroom,
    // never clipped here: the pedal's loops are "stable and infinite" (it is Classic mode
    // whose loops degrade and distort). The output stage keeps the result under 0 dBFS.
    void overdub (float inLeft, float inRight, float keepNow) noexcept
    {
        const auto now = heard;
        if (!heardValid || std::abs (now - lastHeard) > dubJumpTicks)
        {
            // First tick, a loop wrap, or a grain switch: start again from here.
            lastHeard = now;
            heardValid = true;
            pendingLeft = pendingRight = 0.0f;
            pendingCount = 0;
            return;
        }
        pendingLeft += inLeft;
        pendingRight += inRight;
        ++pendingCount;

        const auto from = static_cast<long> (std::floor (lastHeard));
        const auto to = static_cast<long> (std::floor (now));
        lastHeard = now;
        if (from == to)
            return;

        const auto valueLeft = pendingLeft / static_cast<float> (pendingCount);
        const auto valueRight = pendingRight / static_cast<float> (pendingCount);
        pendingLeft = pendingRight = 0.0f;
        pendingCount = 0;
        if (valueLeft == 0.0f && valueRight == 0.0f && keepNow >= 1.0f)
            return;

        const auto step = to > from ? 1L : -1L;
        const auto start = endIndex - available;
        for (auto k = to > from ? from + 1 : from; k != (to > from ? to + 1 : to); k += step)
        {
            auto inSnapshot = static_cast<int> (k % available);
            if (inSnapshot < 0)
                inSnapshot += available;
            const auto i = wrap (start + inSnapshot);
            // Fade once per pass. No Dub (nothing kept) always replaces with the newest input.
            auto keepHere = keepNow;
            if (keepNow > 0.0f && keepNow < 1.0f)
            {
                if (dubClock - lastFaded[i] >= fadeGate)
                    lastFaded[i] = dubClock;
                else
                    keepHere = 1.0f;
            }
            left[i] = std::clamp (keepHere * left[i] + valueLeft, -maximumLevel, maximumLevel);
            right[i] = std::clamp (keepHere * right[i] + valueRight, -maximumLevel, maximumLevel);
        }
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
    int capacity = bufferTicks;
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

    bool overdubOn = false;
    float keep = 1.0f;
    float dubGain = 0.0f;
    double heard = 0.0;        // the loop tick being heard this tick, from the snapshot's start
    double lastHeard = 0.0;
    bool heardValid = false;
    float pendingLeft = 0.0f, pendingRight = 0.0f;
    int pendingCount = 0;
    // When each loop tick last faded, in ticks of dubClock: Fade acts once per pass.
    static constexpr std::int64_t neverFaded = std::numeric_limits<std::int64_t>::min() / 2;
    std::vector<std::int64_t> lastFaded;
    std::int64_t dubClock = 0;
    std::int64_t fadeGate = 0;
    double grainPhase = 0.0;

    SpreadFade spread;
    PanSweep pan, envPan;

    // The display (see scanDisplay).
    Display shownDisplay;
    int layers = 0;
    double dubPasses = 0.0;
    int scanBin = 0;
    int scanIndex = 0;
    float scanPeak = 0.0f;

    float envelope = 0.0f;
    bool holding = false;
    float holdGain = 0.0f;
    int sliceLength = 1024;
    double sliceStart = 0.0;
    double slicePosition = 0.0;
};
}
