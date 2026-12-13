// v1 (BEHAVIOUR.md "Delay"): at maximum Modify the repeats sustain stably, without running
// away and without dying out, at short and long Time and at top and low Clock.

#include "TestRender.h"
#include <catch2/catch_test_macros.hpp>

using namespace testrender;
namespace param = timelooper::param;

TEST_CASE ("Delay at maximum Modify: repeats sustain without running away", "[delay][v1]")
{
    struct Setting { float time, clock; };
    for (const auto s : { Setting { 0.0f, 10.0f }, Setting { 50.0f, 10.0f }, Setting { 100.0f, 10.0f }, Setting { 0.0f, 4.0f }, Setting { 50.0f, 4.0f } })
    {
        CAPTURE (s.time, s.clock);
        PluginProcessor processor;
        set (processor, param::wetMode.id, 1.0f);   // Delay
        set (processor, param::wetModify.id, 100.0f);
        set (processor, param::wetTime.id, s.time);
        set (processor, param::clock.id, s.clock);
        set (processor, param::mix.id, 100.0f);
        processor.prepareToPlay (sampleRate, 64);
        auto input = phrase (2.0);
        const auto tail = silence (28.0);
        input.insert (input.end(), tail.begin(), tail.end());
        const auto out = render (processor, input);

        auto peak = 0.0f;
        for (const auto v : out.left)
        {
            REQUIRE (std::isfinite (v));
            peak = std::max (peak, std::abs (v));
        }
        CHECK (peak <= 1.0f);
        const auto at = [] (double seconds) { return static_cast<std::size_t> (seconds * sampleRate); };
        const auto early = power (out.left, at (8.0), at (14.0)) + power (out.right, at (8.0), at (14.0));
        const auto late = power (out.left, at (24.0), at (30.0)) + power (out.right, at (24.0), at (30.0));
        CHECK (db (early) > -60.0);            // still repeating
        CHECK (db (late / early) <= 1.0);      // not growing
        CHECK (db (late / early) >= -6.0);     // not dying out
    }
}
