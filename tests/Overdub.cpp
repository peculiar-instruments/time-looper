// Overdub (pedal pp. 30-31, MIDI CC106): records the clean input on top of the playing loop.

#include "capsules/time-looper/TimeLooperCapsule.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
using timelooper::Looper;
using timelooper::LoopMode;

constexpr float tapeOneX = 0.69f;    // Tape 1x forward
constexpr float tapeTwoX = 0.866f;   // Tape 2x forward (CC 110)
constexpr float noteA = 0.07f;       // radians per tick
constexpr float noteB = 0.2f;

// Strength of one frequency (radians per tick) as an amplitude: the median over short
// windows, so the few windows that straddle the loop's wrap point don't skew it.
double amplitudeAt (const std::vector<float>& x, double omega)
{
    constexpr std::size_t window = 1024;
    std::vector<double> amplitudes;
    for (std::size_t from = 0; from + window <= x.size(); from += window)
    {
        double re = 0.0, im = 0.0;
        for (std::size_t n = 0; n < window; ++n)
        {
            re += x[from + n] * std::cos (omega * static_cast<double> (n));
            im += x[from + n] * std::sin (omega * static_cast<double> (n));
        }
        amplitudes.push_back (2.0 * std::sqrt (re * re + im * im) / static_cast<double> (window));
    }
    std::nth_element (amplitudes.begin(), amplitudes.begin() + static_cast<std::ptrdiff_t> (amplitudes.size() / 2), amplitudes.end());
    return amplitudes[amplitudes.size() / 2];
}

float largestStep (const std::vector<float>& x)
{
    auto largest = 0.0f;
    for (std::size_t i = 1; i < x.size(); ++i)
        largest = std::max (largest, std::abs (x[i] - x[i - 1]));
    return largest;
}

struct Run
{
    Looper looper;
    int ticks = 0;
    float l = 0.0f, r = 0.0f;

    explicit Run (float modify)
    {
        looper.setLength (0.5f);
        looper.set (false, LoopMode::tape, modify);
        // Fill the buffer with note A, then play the loop.
        for (int t = 0; t < Looper::bufferTicks; ++t)
            tick (0.5f * std::sin (noteA * static_cast<float> (t)));
        looper.set (true, LoopMode::tape, modify);
    }
    float tick (float in)
    {
        looper.tick (in, in, in, in, l, r);
        ++ticks;
        return l;
    }
    std::vector<float> play (int count, float omega = 0.0f, float amplitude = 0.0f)
    {
        std::vector<float> out (static_cast<std::size_t> (count));
        for (auto& sample : out)
            sample = tick (amplitude * std::sin (omega * static_cast<float> (ticks)));
        return out;
    }
};

const int loopTicks = Looper::lengthFor (0.5f);
}

TEST_CASE ("Overdub layers the input onto the loop, and the loop keeps it after overdub ends", "[overdub]")
{
    for (const auto dub : { false, true })
    {
        CAPTURE (dub);
        Run run (tapeOneX);
        run.play (4000);
        run.looper.setOverdub (dub);
        run.play (loopTicks, noteB, 0.3f);   // one pass of note B over the loop
        run.looper.setOverdub (false);
        run.play (512, noteB, 0.3f);         // still playing while overdub fades out
        run.play (2000);
        const auto after = run.play (loopTicks);   // input silent: only the loop plays

        CHECK (amplitudeAt (after, noteA) > 0.3);   // the original loop is still there
        if (dub)
        {
            CHECK (amplitudeAt (after, noteB) > 0.2);
            // Layered with fades, not cut in: no step bigger than the two notes' own.
            CHECK (largestStep (after) < 1.2f * (0.5f * noteA + 0.3f * noteB) + 0.01f);
        }
        else
        {
            CHECK (amplitudeAt (after, noteB) < 0.01);
        }
    }
}

TEST_CASE ("Overdub is armed but records nothing while the loop is not playing", "[overdub]")
{
    const auto firstPass = [] (bool armed) {
        Looper looper;
        looper.setLength (0.5f);
        looper.set (false, LoopMode::tape, tapeOneX);
        looper.setOverdub (armed);
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < Looper::bufferTicks; ++t)
        {
            const auto in = 0.5f * std::sin (noteA * static_cast<float> (t));
            looper.tick (in, in, in, in, l, r);
        }
        CHECK_FALSE (looper.isOverdubbing());
        looper.set (true, LoopMode::tape, tapeOneX);
        looper.setOverdub (false);
        std::vector<float> out (static_cast<std::size_t> (2 * loopTicks));
        for (auto& sample : out)
            looper.tick (0.0f, 0.0f, 0.0f, 0.0f, sample, r);
        return out;
    };
    CHECK (firstPass (true) == firstPass (false));
}

TEST_CASE ("Overdubbing at Tape 2x plays back at the pitch it was played, at 2x", "[overdub]")
{
    // Like tape: recorded while the loop runs at 2x, it plays back at the played pitch for as
    // long as the loop runs at 2x.
    constexpr float noteC = 0.05f;
    Run run (tapeTwoX);
    run.play (4000);
    run.looper.setOverdub (true);
    run.play (loopTicks / 2, noteC, 0.3f);   // one pass at 2x
    run.looper.setOverdub (false);
    run.play (512, noteC, 0.3f);
    run.play (2000);
    const auto after = run.play (loopTicks);
    CHECK (amplitudeAt (after, noteC) > 0.15);
    CHECK (amplitudeAt (after, 2.0 * noteC) < 0.05);
}

TEST_CASE ("Overdub records only the clean input, never the wet channel", "[overdub][routing]")
{
    // Pedal p. 30: the wet is heard while overdubbing but not recorded. What overdub adds to
    // the loop must be the same whatever the wet channel is doing.
    const auto added = [] (timelooper::WetMode mode) {
        const auto loopAfter = [mode] (bool dub) {
            timelooper::Capsule capsule;
            timelooper::Settings s;
            s.wetMode = mode;
            s.wetTime = 0.4f;
            s.wetModify = 0.3f;
            s.loopLength = 0.5f;
            capsule.set (s);
            capsule.reset();
            float l = 0.0f, r = 0.0f;
            for (int t = 0; t < Looper::bufferTicks; ++t)
                capsule.tick (0.0f, 0.0f, l, r);   // an empty loop
            s.loopOn = true;
            capsule.set (s);
            for (int t = 0; t < 4000; ++t)
                capsule.tick (0.0f, 0.0f, l, r);
            s.loopOverdub = dub;
            capsule.set (s);
            for (int t = 0; t < loopTicks + 512; ++t)
            {
                if (t == loopTicks)
                {
                    s.loopOverdub = false;   // keep playing while overdub fades out
                    capsule.set (s);
                }
                const auto in = 0.3f * std::sin (noteB * static_cast<float> (t));
                capsule.tick (in, in, l, r);
            }
            for (int t = 0; t < 250000; ++t)   // the wet's tail dies away
                capsule.tick (0.0f, 0.0f, l, r);
            std::vector<float> out (static_cast<std::size_t> (loopTicks));
            for (auto& sample : out)
                capsule.tick (0.0f, 0.0f, sample, r);
            return out;
        };
        auto dubbed = loopAfter (true);
        const auto plain = loopAfter (false);
        for (std::size_t i = 0; i < dubbed.size(); ++i)
            dubbed[i] -= plain[i];
        return dubbed;
    };
    const auto withReverb = added (timelooper::WetMode::reverb);
    const auto withDelay = added (timelooper::WetMode::delay);
    CHECK (amplitudeAt (withReverb, noteB) > 0.2);
    auto worst = 0.0f;
    for (std::size_t i = 0; i < withReverb.size(); ++i)
        worst = std::max (worst, std::abs (withReverb[i] - withDelay[i]));
    CHECK (worst < 1.0e-4f);
}

TEST_CASE ("Overdubs stack cleanly: eight layers all stay at the level they were played", "[overdub]")
{
    // The pedal's loops are "stable and infinite"; it is Classic mode whose loops degrade and
    // distort. Each layer must keep its level and the original must not be squashed, however
    // many are stacked (the output stage, not the loop, keeps the result under 0 dBFS).
    const float notes[] { 0.05f, 0.08f, 0.11f, 0.14f, 0.17f, 0.2f, 0.23f, 0.26f };
    Run run (tapeOneX);
    run.play (3000);
    for (const auto note : notes)
    {
        run.looper.setOverdub (true);
        run.play (loopTicks, note, 0.4f);
        run.looper.setOverdub (false);
        run.play (512, note, 0.4f);
        run.play (1000);
    }
    const auto after = run.play (loopTicks);
    CHECK (amplitudeAt (after, noteA) > 0.45);   // the original loop, recorded at 0.5
    for (const auto note : notes)
    {
        CAPTURE (note);
        CHECK (amplitudeAt (after, note) > 0.34);
        CHECK (amplitudeAt (after, note) < 0.46);
    }
}

TEST_CASE ("Fade makes the loop fade a little on each overdubbed pass, and only while overdubbing", "[overdub][fade]")
{
    for (const auto fade : { 1.0f, 0.5f, 0.0f })
    {
        CAPTURE (fade);
        Run run (tapeOneX);
        run.looper.setFade (fade, false);
        run.play (3000);
        const auto before = amplitudeAt (run.play (loopTicks), noteA);
        run.play (2 * loopTicks);   // not overdubbing: nothing fades
        CHECK (amplitudeAt (run.play (loopTicks), noteA) > 0.95 * before);

        run.looper.setOverdub (true);
        run.play (3 * loopTicks);   // three overdubbed passes, playing nothing
        run.looper.setOverdub (false);
        run.play (1000);
        const auto after = amplitudeAt (run.play (loopTicks), noteA);
        const auto expected = before * std::pow (static_cast<double> (Looper::keepFor (fade)), 3.0);
        CAPTURE (before, after, expected);
        CHECK (after > 0.8 * expected);
        CHECK (after < 1.25 * expected + 0.005);
    }
}

TEST_CASE ("No Dub replaces the loop with what is played while overdubbing", "[overdub][nodub]")
{
    Run run (tapeOneX);
    run.looper.setFade (1.0f, true);
    run.play (3000);
    run.looper.setOverdub (true);
    run.play (loopTicks, noteB, 0.3f);
    run.looper.setOverdub (false);
    run.play (512, noteB, 0.3f);
    run.play (1000);
    const auto after = run.play (loopTicks);
    CHECK (amplitudeAt (after, noteA) < 0.02);    // the old loop is gone
    CHECK (amplitudeAt (after, noteB) > 0.25);    // replaced by what was played
    CHECK (largestStep (after) < 1.2f * 0.3f * noteB + 0.01f);
}

TEST_CASE ("Fade's floor (the prototype tuning knob) sets the loss per pass at the bottom of Fade", "[overdub][fade]")
{
    CHECK (std::abs (20.0 * std::log10 (static_cast<double> (Looper::keepFor (0.0f)))) - 14.0 < 0.05);
    for (const auto floorDb : { -24.0f, -14.0f, -6.0f, -1.0f })
    {
        CAPTURE (floorDb);
        CHECK (std::abs (20.0 * std::log10 (static_cast<double> (Looper::keepFor (0.0f, floorDb))) - floorDb) < 0.05);
        CHECK (Looper::keepFor (1.0f, floorDb) == 1.0f);   // the top never fades
        CHECK (Looper::keepFor (0.5f, floorDb) > Looper::keepFor (0.0f, floorDb));
    }

    Run run (tapeOneX);
    run.looper.setFade (0.0f, false, -6.0f);
    run.play (3000);
    const auto before = amplitudeAt (run.play (loopTicks), noteA);
    run.looper.setOverdub (true);
    run.play (2 * loopTicks);
    run.looper.setOverdub (false);
    run.play (1000);
    const auto after = amplitudeAt (run.play (loopTicks), noteA);
    const auto expected = before * 0.25;   // -6 dB twice
    CAPTURE (before, after, expected);
    CHECK (after > 0.8 * expected);
    CHECK (after < 1.25 * expected + 0.005);
}

TEST_CASE ("Fade acts once per loop pass in Stretch, even stalled or slow", "[overdub][fade][stretch]")
{
    // A stalled or slow Stretch replays the same spot many times per pass; Fade must still
    // take off only its per-pass amount for each loop's worth of time.
    for (const auto modify : { 0.55f /* Stalled */, 0.75f /* 4x */ })
    {
        CAPTURE (modify);
        Looper looper;
        looper.setLength (0.5f);
        looper.set (false, LoopMode::stretch, modify);
        float l = 0.0f, r = 0.0f;
        int t = 0;
        for (; t < Looper::bufferTicks; ++t)
        {
            const auto in = 0.5f * std::sin (noteA * static_cast<float> (t));
            looper.tick (in, in, in, in, l, r);
        }
        looper.set (true, LoopMode::stretch, modify);
        looper.setFade (0.5f, false);   // keeps 0.6 a pass (-4.4 dB)
        const auto play = [&] (int count) {
            std::vector<float> out (static_cast<std::size_t> (count));
            for (auto& sample : out)
            {
                looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
                sample = l;
            }
            return out;
        };
        play (3000);
        const auto before = amplitudeAt (play (8192), noteA);
        looper.setOverdub (true);
        play (Looper::bufferTicks);   // one loop's worth of time (Stretch plays the whole snapshot)
        looper.setOverdub (false);
        play (1000);
        const auto after = amplitudeAt (play (8192), noteA);
        CAPTURE (before, after);
        CHECK (after > 0.45 * before);   // about 0.6; before the fix, many times smaller
    }
}
