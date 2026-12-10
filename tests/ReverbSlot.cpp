// The wet engine's reverb slot (issue #34): it plays the selected reverb exactly as that
// reverb plays on its own, and every listed reverb meets the slot's shape.

#include "capsules/time-looper/ReverbSlot.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <random>
#include <string>

using timelooper::EightLineReverb;
using timelooper::ReverbSlot;

static_assert (timelooper::SlotReverb<EightLineReverb>);
static_assert (ReverbSlot::count >= 1);

TEST_CASE ("Reverb slot plays the selected reverb sample for sample", "[reverb-slot]")
{
    ReverbSlot slot;
    EightLineReverb alone;
    REQUIRE (slot.current() == ReverbSlot::defaultAlgorithm);
    REQUIRE (std::string (ReverbSlot::names[ReverbSlot::defaultAlgorithm]) == std::string (EightLineReverb::name));

    std::mt19937 rng (11);
    std::normal_distribution<float> noise (0.0f, 0.3f);
    alone.setSpread (true, 0.6f);
    slot.setSpread (true, 0.6f);

    auto worst = 0.0f;
    for (int t = 0; t < 200000; ++t)
    {
        const auto time = t < 100000 ? 0.7f : 0.3f;
        const auto freeze = t > 120000 && t < 160000;
        slot.set (time, 0.4f, freeze);
        alone.set (time, 0.4f, freeze);
        const auto in = t < 20000 ? noise (rng) : 0.0f;
        float slotL = 0, slotR = 0, aloneL = 0, aloneR = 0;
        slot.tick (in, 0.5f * in, slotL, slotR);
        alone.tick (in, 0.5f * in, aloneL, aloneR);
        worst = std::max ({ worst, std::abs (slotL - aloneL), std::abs (slotR - aloneR) });
    }
    CHECK (worst < 1.0e-9f);
}

TEST_CASE ("Reverb slot falls back to the default for an unknown pick, and readouts follow the pick", "[reverb-slot]")
{
    ReverbSlot slot;
    slot.select (ReverbSlot::count + 3);
    CHECK (slot.current() == ReverbSlot::defaultAlgorithm);
    CHECK (ReverbSlot::decayTicksFor (ReverbSlot::defaultAlgorithm, 0.5f) > 0.0);
    CHECK (std::abs (ReverbSlot::decayTicksFor (ReverbSlot::defaultAlgorithm, 0.5f) - EightLineReverb::decayTicksFor (0.5f)) < 1.0e-9);
}
