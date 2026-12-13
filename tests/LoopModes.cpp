// v1 (BEHAVIOUR.md "Loop channel"): Tape's pitch at each speed and direction, Stretch keeping
// its pitch, Env's Modify as sensitivity, and no click where the loop wraps.

#include "TestRender.h"
#include "capsules/time-looper/Looper.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace testrender;
namespace param = timelooper::param;

namespace
{
// A loop of `input`, loop only, at the top Clock, then `seconds` of it playing.
std::vector<float> loopOf (const std::vector<float>& input, float mode, float modify, double seconds)
{
    PluginProcessor p;
    set (p, param::wetOn.id, 0.0f);
    set (p, param::mix.id, 100.0f);
    set (p, param::loopMode.id, mode);
    set (p, param::loopModify.id, modify);
    set (p, param::loopLength.id, 100.0f);
    p.prepareToPlay (sampleRate, 64);
    render (p, input);
    set (p, param::loopOn.id, 1.0f);
    return render (p, silence (seconds)).left;
}

float percentFor (int cc) { return static_cast<float> (cc) * 100.0f / 127.0f; }

// 300 to 600 Hz over 1.2 s.
std::vector<float> sweep()
{
    auto x = silence (1.2);
    auto phase = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        phase += 2.0 * juce::MathConstants<double>::pi * (300.0 + 250.0 * static_cast<double> (i) / sampleRate) / sampleRate;
        x[i] = 0.5f * static_cast<float> (std::sin (phase));
    }
    return x;
}
}

TEST_CASE ("Tape: each speed plays at its pitch, forward and reverse", "[loopmodes][tape][v1]")
{
    // Zones (MIDI manual p. 8), a CC inside each: Rev 4x, Rev 2x, Rev 1x, Rev 0.5x, 0.5x, 1x, 2x, 4x.
    const std::array<int, 8> cc { 2, 14, 33, 52, 73, 91, 108, 124 };
    const std::array<double, 8> speed { 4.0, 2.0, 1.0, 0.5, 0.5, 1.0, 2.0, 4.0 };
    for (std::size_t z = 0; z < cc.size(); ++z)
    {
        CAPTURE (z);
        const auto out = loopOf (sine (1.2, 440.0), 1.0f, percentFor (cc[z]), 0.6);
        CHECK (frequencyOf (out, 4800, out.size()) == Catch::Approx (440.0 * speed[z]).epsilon (0.02));
    }
    // Direction: a rising sweep keeps rising forward and falls in reverse (1x, eight 100 ms
    // windows, one of which may straddle the loop's wrap).
    for (const auto& [cc1x, rising] : { std::pair { 91, true }, std::pair { 33, false } })
    {
        CAPTURE (rising);
        const auto out = loopOf (sweep(), 1.0f, percentFor (cc1x), 0.9);
        int up = 0, down = 0;
        auto previous = 0.0;
        for (int w = 0; w < 8; ++w)
        {
            const auto f = frequencyOf (out, static_cast<std::size_t> (w * 4800 + 2400), static_cast<std::size_t> (w * 4800 + 7200));
            if (w > 0)
                (f > previous ? up : down)++;
            previous = f;
        }
        CHECK ((rising ? up : down) >= 6);
    }
}

TEST_CASE ("Stretch: every setting keeps the pitch", "[loopmodes][stretch][v1]")
{
    // Zones, a CC inside each: Rev none, Rev 1.5x, Rev 2x, Rev 4x, Stalled, 4x, 2x, 1.5x, None.
    for (const int cc : { 8, 23, 38, 53, 70, 88, 103, 118, 127 })
    {
        CAPTURE (cc);
        const auto out = loopOf (sine (1.2, 440.0), 2.0f, percentFor (cc), 1.5);
        CHECK (frequencyOf (out, 24000, out.size()) == Catch::Approx (440.0).epsilon (0.02));
    }
}

TEST_CASE ("Env: Modify is sensitivity; a quiet input holds the slice only when sensitive", "[loopmodes][env][v1]")
{
    using timelooper::Looper;
    using timelooper::LoopMode;
    // A ramp recorded, so the output's value says where in the loop it is (as in ReviewFixes.cpp).
    const auto moved = [] (float sensitivity) {
        Looper looper;
        looper.setLength (0.1f);
        looper.set (false, LoopMode::env, sensitivity);
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < Looper::bufferTicks; ++t)
        {
            const auto ramp = static_cast<float> (t) / static_cast<float> (Looper::bufferTicks);
            looper.tick (ramp, ramp, 0.0f, 0.0f, l, r);
        }
        looper.set (true, LoopMode::env, sensitivity);
        for (int t = 0; t < 5000; ++t)
            looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
        const auto before = l;
        for (int t = 0; t < 20000; ++t)   // a quiet input, about -26 dBFS
            looper.tick (0.0f, 0.0f, 0.05f, 0.05f, l, r);
        return l - before;
    };
    const auto sensitive = moved (1.0f), deaf = moved (0.0f);
    CAPTURE (sensitive, deaf);
    CHECK (sensitive < 0.1f);   // held: the loop barely moves on
    CHECK (deaf > 0.25f);       // not triggered: the loop runs on (20,000 of 64,000 ticks)
}

namespace
{
// The largest step between output samples once the loop plays, within 10 ms of each point
// where the loop wraps (every loop length from loop on: 49,152 samples at the top Clock).
// A 440 Hz sine's own largest step is about 0.029 (0.041 after the hold); a wrap without a
// declick jumps by up to the full 1.0.
// `offset` 0.5 measures half a loop away from each wrap instead, for comparison.
float largestStep (float mode, int cc, double offset = 0.0)
{
    const auto out = loopOf (sine (1.2, 440.0), mode, percentFor (cc), 3.0);
    const auto loop = static_cast<std::size_t> (64000.0 / timelooper::clockStepHz (10) * sampleRate + 0.5);
    auto step = 0.0f;
    for (auto at = static_cast<std::size_t> ((1.0 - offset) * static_cast<double> (loop)); at + 480 < out.size(); at += loop)
        for (auto i = at - 480; i < at + 480; ++i)
            step = std::max (step, std::abs (out[i] - out[i - 1]));
    return step;
}
}

TEST_CASE ("No click where the loop wraps: Tape forward and reverse, Env", "[loopmodes][v1]")
{
    CHECK (largestStep (1.0f, 91) < 0.042f);   // Tape 1x
    CHECK (largestStep (1.0f, 33) < 0.042f);   // Tape Rev 1x
    CHECK (largestStep (0.0f, 0) < 0.042f);    // Env
}

// Stretch's grains dip at the loop's ends with Tape's edge fade, so the wrap is no rougher
// than the rest of the loop. (Stretch's two summed grains step up to about 0.058 on this
// sine everywhere, wrap or not; before the fix the wrap jumped by 0.24.)
TEST_CASE ("No click where the loop wraps: Stretch", "[loopmodes][v1]")
{
    for (const int cc : { 127, 8 })   // None, Rev none
    {
        CAPTURE (cc);
        const auto atWrap = largestStep (2.0f, cc), midLoop = largestStep (2.0f, cc, 0.5);
        CAPTURE (atWrap, midLoop);
        CHECK (atWrap <= 1.05f * midLoop);
        CHECK (atWrap < 0.06f);
    }
}
