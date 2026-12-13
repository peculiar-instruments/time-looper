// v1 (BEHAVIOUR.md "Delay", "Freeze"): changing Time crossfades with no pitch bend, and
// Freeze in Delay loops the echo and takes nothing new in.

#include "TestRender.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace testrender;
namespace param = timelooper::param;

TEST_CASE ("Delay: changing Time crossfades to the new time with no pitch bend", "[delay][v1]")
{
    PluginProcessor p;
    set (p, param::wetMode.id, 1.0f);
    set (p, param::wetModify.id, 0.0f);
    set (p, param::mix.id, 100.0f);
    set (p, param::wetTime.id, 30.0f);
    p.prepareToPlay (sampleRate, 64);
    const auto tone = sine (4.0, 440.0);
    auto out = render (p, std::vector<float> (tone.begin(), tone.begin() + 48000));
    set (p, param::wetTime.id, 70.0f);
    out = append (out, render (p, std::vector<float> (tone.begin() + 48000, tone.end())));
    const auto window = static_cast<std::size_t> (0.04 * sampleRate);
    const auto loud = power (out.left, 24000, 48000);
    for (auto i = static_cast<std::size_t> (0.9 * sampleRate); i + window <= out.left.size(); i += window)
    {
        if (db (power (out.left, i, i + window) / loud) < -20.0)
            continue;   // the crossfade's quietest moment, if any
        CAPTURE (i);
        CHECK (frequencyOf (out.left, i, i + window) == Catch::Approx (440.0).epsilon (0.03));
    }
}

TEST_CASE ("Delay: Freeze loops the echo and takes nothing new in", "[delay][freeze][v1]")
{
    PluginProcessor p;
    set (p, param::wetMode.id, 1.0f);
    set (p, param::wetModify.id, 50.0f);
    set (p, param::wetTime.id, 30.0f);
    set (p, param::mix.id, 100.0f);
    p.prepareToPlay (sampleRate, 64);
    render (p, phrase (1.0));
    set (p, param::wetFreeze.id, 1.0f);
    const auto out = render (p, sine (4.0, 1000.0)).left;   // new input while frozen
    const auto at = [] (double s) { return static_cast<std::size_t> (s * sampleRate); };
    const auto early = power (out, at (1.0), at (2.0)), late = power (out, at (3.0), at (4.0));
    CAPTURE (db (early), db (late));
    CHECK (db (early) > -40.0);
    CHECK (std::abs (db (late / early)) < 3.0);
    CHECK (db (toneAt (out, at (1.0), at (4.0), 1000.0) / power (out, at (1.0), at (4.0))) < -30.0);
}
