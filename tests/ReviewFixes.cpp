// Tests for the PR 21 prototype review findings: each fails on the code before the fix.

#include "PluginProcessor.h"
#include "capsules/time-looper/TimeLooperCapsule.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>

namespace
{
using timelooper::Looper;
using timelooper::LoopMode;

int zeroCrossings (const std::vector<float>& x)
{
    int count = 0;
    for (std::size_t i = 1; i < x.size(); ++i)
        if ((x[i - 1] < 0.0f) != (x[i] < 0.0f))
            ++count;
    return count;
}

float sineAt (int tick) { return 0.5f * std::sin (0.07f * static_cast<float> (tick)); }
}

TEST_CASE ("Frozen Slip keeps playing at its speed: 1x, 2x and Rev 1x", "[review][slip][freeze]")
{
    // Finding 1: frozen, the taps read the held history at speed - 1, so 1x froze to DC.
    struct Case { float modify; float speed; };
    for (const auto c : { Case { 0.5f, 1.0f }, Case { 1.0f, 2.0f }, Case { 0.48f, 1.0f } })   // noon 1x, full right 2x, just left of noon Rev 1x
    {
        CAPTURE (c.modify);
        timelooper::WetSlip slip;
        slip.set (0.5f, c.modify, false);
        slip.reset();
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < 40000; ++t)
            slip.tick (sineAt (t), sineAt (t), l, r);

        slip.set (0.5f, c.modify, true);
        std::vector<float> frozen (20000);
        for (auto& sample : frozen)
            slip.tick (0.0f, 0.0f, sample, r);

        // The input sine crosses zero 0.07 / pi times per tick; played back at |speed|.
        const auto expected = 20000.0 * 0.07 / 3.14159265 * static_cast<double> (c.speed);
        const auto crossings = static_cast<double> (zeroCrossings (frozen));
        CAPTURE (crossings, expected);
        CHECK (crossings > 0.85 * expected);
        CHECK (crossings < 1.15 * expected);
    }
}

TEST_CASE ("Stretch keeps a steady level when Length moves", "[review][loop][stretch]")
{
    // Finding 2: after a Length change the two grains fell out of step and gated 0..1.
    for (const auto modify : { 1.0f, 0.5f, 0.2f })   // None, Stalled, Rev
    {
        CAPTURE (modify);
        Looper looper;
        looper.setLength (0.5f);
        looper.set (false, LoopMode::stretch, modify);
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < 64000; ++t)
            looper.tick (0.5f, 0.5f, 0.0f, 0.0f, l, r);
        looper.set (true, LoopMode::stretch, modify);
        for (int t = 0; t < 4000; ++t)
            looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);

        // Steady, except the short declick dip where a grain crosses the loop's ends (as in
        // Tape): no dip may last longer than two edge fades.
        auto high = 0.0f;
        int dip = 0, longestDip = 0;
        for (int t = 0; t < 60000; ++t)
        {
            // Length sweeps down and back up again while it plays.
            const auto amount = 0.5f - 0.3f * std::sin (static_cast<float> (t) * 0.0001f);
            looper.setLength (amount);
            looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
            dip = l < 0.49f ? dip + 1 : 0;
            longestDip = std::max (longestDip, dip);
            high = std::max (high, l);
        }
        CAPTURE (longestDip, high);
        CHECK (longestDip <= 2 * Looper::edgeTicks);
        CHECK (high < 0.51f);
    }
}

TEST_CASE ("A Tape Length sweep sounds the same whatever the host block size", "[review][loop][tape]")
{
    // Finding 3: Length reached the looper once per host block, so the read point jumped at
    // the block rate. Now it glides per tick: settings updated every 512 ticks must sound
    // like settings updated every tick.
    const auto largestStep = [] (int updateEvery) {
        timelooper::Capsule capsule;
        timelooper::Settings settings;
        settings.wetFreeze = true;   // the wet is frozen while empty: the loop alone
        settings.loopLength = 0.6f;
        capsule.set (settings);
        capsule.reset();
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < 64000; ++t)
            capsule.tick (sineAt (t), sineAt (t), l, r);
        settings.loopOn = true;
        capsule.set (settings);
        for (int t = 0; t < 2000; ++t)
            capsule.tick (0.0f, 0.0f, l, r);

        auto largest = 0.0f, previous = 0.0f;
        for (int t = 0; t < 62500; ++t)
        {
            if (t % updateEvery == 0)
            {
                settings.loopLength = 0.6f - 0.2f * static_cast<float> (t) / 62500.0f;
                capsule.set (settings);
            }
            capsule.tick (0.0f, 0.0f, l, r);
            if (t > 0)
                largest = std::max (largest, std::abs (l - previous));
            previous = l;
        }
        return largest;
    };
    const auto perTick = largestStep (1);
    for (const auto block : { 37, 64, 512, 2048 })
    {
        const auto perBlock = largestStep (block);
        CAPTURE (block, perTick, perBlock);
        CHECK (perBlock <= 1.5f * perTick + 0.01f);
    }
}

TEST_CASE ("Env holds the loop back while a slice repeats, then resumes where it stopped", "[review][loop][env]")
{
    // Finding 8: tapping should make the loop "slow to a crawl" (pedal p. 32), so the loop
    // must not keep running underneath a held slice. A ramp is recorded, so the output's
    // value says where in the loop it is.
    Looper looper;
    looper.setLength (0.1f);
    looper.set (false, LoopMode::env, 1.0f);
    float l = 0.0f, r = 0.0f;
    for (int t = 0; t < Looper::bufferTicks; ++t)
    {
        const auto ramp = static_cast<float> (t) / static_cast<float> (Looper::bufferTicks);
        looper.tick (ramp, ramp, 0.0f, 0.0f, l, r);
    }
    looper.set (true, LoopMode::env, 1.0f);
    for (int t = 0; t < 5000; ++t)
        looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
    const auto before = l;

    for (int t = 0; t < 20000; ++t)   // loud input: a slice repeats
        looper.tick (0.0f, 0.0f, 0.5f, 0.5f, l, r);
    for (int t = 0; t < 15000; ++t)   // quiet: the hold releases and the loop resumes
        looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
    const auto after = l;

    CAPTURE (before, after);
    CHECK (before > 0.05f);
    // Running underneath, the loop would be 40,000 ticks on (0.7). Held back, it has moved
    // on only for the ticks it was not held.
    CHECK (after - before < 0.25f);
    CHECK (after > before);
}

TEST_CASE ("No peak above 0 dBFS at the default Mix with a hot input, in every wet mode", "[review][level]")
{
    // Finding 4: at Mix 50% dry and wet are both at unity and summed to 1.6.
    for (int mode = 0; mode < 3; ++mode)
        for (const auto loopOn : { false, true })
        {
            CAPTURE (mode, loopOn);
            PluginProcessor processor;
            for (auto* p : processor.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
                {
                    if (ranged->getParameterID() == timelooper::param::wetMode.id)
                        ranged->setValueNotifyingHost (ranged->convertTo0to1 (static_cast<float> (mode)));
                    if (ranged->getParameterID() == timelooper::param::loopOn.id)
                        ranged->setValueNotifyingHost (loopOn ? 1.0f : 0.0f);
                }
            processor.prepareToPlay (48000.0, 512);
            juce::AudioBuffer<float> audio (2, 512);
            juce::MidiBuffer midi;
            auto peak = 0.0f;
            for (int block = 0; block < 48000 * 3 / 512; ++block)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const auto x = 0.9f * std::sin (2.0f * 3.14159265f * 220.0f * static_cast<float> (block * 512 + i) / 48000.0f);
                    audio.setSample (0, i, x);
                    audio.setSample (1, i, x);
                }
                processor.processBlock (audio, midi);
                peak = std::max (peak, audio.getMagnitude (0, 512));
            }
            CAPTURE (peak);
            CHECK (peak <= 1.0f);
        }
}
