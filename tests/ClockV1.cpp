// v1 (BEHAVIOUR.md "Clock"): half Clock across the loop and the reverb, the loop's length in
// ticks, overdubs keeping their place when Clock moves, sample-and-hold images and aliasing
// at low Clock, and host tempo ignored. (Delay and Slip at half Clock: PrototypeEngine.cpp,
// Slip.cpp.)

#include "TestRender.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace testrender;
namespace param = timelooper::param;

namespace
{
// Loop only (wet off, fully wet so no dry): Tape 1x, the whole buffer.
void loopOnly (PluginProcessor& p, float clock)
{
    set (p, param::wetOn.id, 0.0f);
    set (p, param::mix.id, 100.0f);
    set (p, param::loopMode.id, 1.0f);       // Tape
    set (p, param::loopModify.id, 69.0f);    // 1x forward
    set (p, param::loopLength.id, 100.0f);
    set (p, param::clock.id, clock);
    p.prepareToPlay (sampleRate, 64);
}

std::vector<std::size_t> intervals (const std::vector<std::size_t>& at)
{
    std::vector<std::size_t> d;
    for (std::size_t i = 1; i < at.size(); ++i)
        d.push_back (at[i] - at[i - 1]);
    return d;
}

double hostSamples (int step, double ticks) { return ticks / timelooper::clockStepHz (step) * sampleRate; }
}

TEST_CASE ("Clock: the loop holds 64,000 ticks, so it lasts twice as long at half Clock", "[clock][v1]")
{
    for (const int step : { 10, 8 })
    {
        CAPTURE (step);
        PluginProcessor p;
        loopOnly (p, static_cast<float> (step));
        render (p, burst (0.6, 0.1));
        set (p, param::loopOn.id, 1.0f);
        const auto out = render (p, silence (7.0));
        const auto d = intervals (onsets (out.left, 0.05f, static_cast<std::size_t> (0.3 * sampleRate)));
        REQUIRE (d.size() >= 2);
        for (const auto period : d)
            CHECK (static_cast<double> (period) == Catch::Approx (hostSamples (step, 64000.0)).epsilon (0.01));
    }
}

TEST_CASE ("Clock: halving Clock drops a playing loop an octave", "[clock][v1]")
{
    PluginProcessor p;
    loopOnly (p, 10.0f);
    render (p, sine (1.2, 440.0));
    set (p, param::loopOn.id, 1.0f);
    const auto top = render (p, silence (0.5));
    CHECK (frequencyOf (top.left, 4800, 24000) == Catch::Approx (440.0).epsilon (0.02));
    set (p, param::clock.id, 8.0f);
    const auto half = render (p, silence (1.0));
    CHECK (frequencyOf (half.left, 24000, 48000) == Catch::Approx (220.0).epsilon (0.02));
}

TEST_CASE ("Clock: overdubbed material keeps its place in the loop when Clock moves", "[clock][overdub][v1]")
{
    PluginProcessor p;
    loopOnly (p, 10.0f);
    render (p, burst (0.6, 0.1));    // the first mark
    set (p, param::loopOn.id, 1.0f);
    render (p, silence (0.45));
    set (p, param::loopOverdub.id, 1.0f);
    render (p, burst (0.5, 0.25));   // the second mark, overdubbed
    set (p, param::loopOverdub.id, 0.0f);
    const auto gap = static_cast<std::size_t> (0.15 * sampleRate);
    const auto top = intervals (onsets (render (p, silence (3.0)).left, 0.05f, gap));
    set (p, param::clock.id, 8.0f);
    render (p, silence (1.0));
    const auto half = intervals (onsets (render (p, silence (6.0)).left, 0.05f, gap));
    REQUIRE (top.size() >= 3);
    REQUIRE (half.size() >= 3);
    const auto shortest = [] (const std::vector<std::size_t>& d) { return static_cast<double> (*std::min_element (d.begin(), d.end())); };
    CAPTURE (top, half);
    CHECK (shortest (top) < 0.8 * hostSamples (10, 64000.0));   // two marks per pass
    CHECK (shortest (half) == Catch::Approx (2.0 * shortest (top)).epsilon (0.02));
}

TEST_CASE ("Clock: the reverb tail lasts about twice as long at half Clock", "[clock][reverb][v1]")
{
    const auto tail = [] (float clock) {
        PluginProcessor p;
        set (p, param::wetMode.id, 0.0f);
        set (p, param::mix.id, 100.0f);
        set (p, param::clock.id, clock);
        p.prepareToPlay (sampleRate, 64);
        const auto out = render (p, burst (20.0, 0.1));
        const auto window = static_cast<std::size_t> (0.02 * sampleRate);
        auto peak = 0.0;
        std::size_t last = 0;
        for (std::size_t i = 0; i + window <= out.left.size(); i += window)
            peak = std::max (peak, power (out.left, i, i + window));
        for (std::size_t i = 0; i + window <= out.left.size(); i += window)
            if (db (power (out.left, i, i + window) / peak) > -40.0)
                last = i;
        return static_cast<double> (last) / sampleRate - 0.1;
    };
    const auto top = tail (10.0f), half = tail (8.0f);
    CAPTURE (top, half);
    CHECK (half / top > 1.6);
    CHECK (half / top < 2.5);
}

TEST_CASE ("Clock: at a low step, no anti-alias filter: images above and aliases below the tick rate's Nyquist", "[clock][v1]")
{
    const auto tick = timelooper::clockStepHz (0);   // about 1.95 kHz
    const auto through = [] (double hz) {
        PluginProcessor p;
        set (p, param::wetMode.id, 1.0f);   // Delay, shortest, no feedback
        set (p, param::wetTime.id, 0.0f);
        set (p, param::wetModify.id, 0.0f);
        set (p, param::mix.id, 100.0f);
        set (p, param::clock.id, 0.0f);
        p.prepareToPlay (sampleRate, 64);
        return render (p, sine (3.0, hz)).left;
    };
    const auto from = static_cast<std::size_t> (1.5 * sampleRate), to = static_cast<std::size_t> (3.0 * sampleRate);
    const auto low = through (300.0);
    const auto image = db (toneAt (low, from, to, tick - 300.0) / toneAt (low, from, to, 300.0));
    const auto high = through (1700.0);
    const auto alias = db (toneAt (high, from, to, tick - 1700.0) / 0.125);
    CAPTURE (image, alias);
    CHECK (image > -40.0);   // the hold's image of a 300 Hz tone
    CHECK (alias > -20.0);   // 1.7 kHz, above the 977 Hz Nyquist, folds to about 250 Hz
}

namespace
{
struct Tempo final : juce::AudioPlayHead
{
    double bpm = 120.0;
    std::int64_t at = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setBpm (bpm);
        info.setIsPlaying (true);
        info.setTimeInSamples (at);
        info.setPpqPosition (static_cast<double> (at) / sampleRate * bpm / 60.0);
        return info;
    }
};
}

TEST_CASE ("Clock: v1 runs free; host tempo and transport change nothing", "[clock][v1]")
{
    const auto play = [] (Tempo* head) {
        PluginProcessor p;
        set (p, param::wetMode.id, 1.0f);
        set (p, param::rampClock.id, 1.0f);
        set (p, param::rampMix.id, 1.0f);
        p.setPlayHead (head);
        p.prepareToPlay (sampleRate, 64);
        auto out = render (p, phrase (2.0));
        set (p, param::loopOn.id, 1.0f);
        return append (out, render (p, phrase (2.0)));
    };
    const auto free = play (nullptr);
    for (const double bpm : { 60.0, 180.0 })
    {
        CAPTURE (bpm);
        Tempo head;
        head.bpm = bpm;
        const auto synced = play (&head);
        CHECK (synced.left == free.left);
        CHECK (synced.right == free.right);
    }
}
