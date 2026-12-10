// The wet engine's reverb slot (issue #34): it plays the selected reverb exactly as that
// reverb plays on its own, and every listed reverb meets the slot's shape.

#include "capsules/time-looper/ReverbSlot.h"
#include "capsules/time-looper/reverbs/ReverbTypes.h"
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

namespace
{
// Loudness (dB) of a reverb, with its slot trim, on steady noise after the tail has built.
template <typename Reverb>
double noiseLevel (float time, float modify)
{
    Reverb reverb;
    reverb.set (time, modify, false);
    reverb.reset();
    std::mt19937 rng (7);
    std::normal_distribution<float> noise (0.0f, 0.1f);
    double energy = 0.0;
    float l = 0, r = 0;
    for (int t = 0; t < 200000; ++t)
    {
        const auto x = noise (rng);
        reverb.tick (x, x, l, r);
        if (t >= 62500)
            energy += double (l * Reverb::slotLevel) * double (l * Reverb::slotLevel) + double (r * Reverb::slotLevel) * double (r * Reverb::slotLevel);
    }
    return 10.0 * std::log10 (energy / (2.0 * 137500.0));
}
}

namespace
{
template <typename Reverb>
void checkAsLoudAsEightLine()
{
    static_assert (timelooper::SlotReverb<Reverb>);
    for (const auto time : { 0.2f, 0.5f, 0.8f })
        for (const auto modify : { 0.0f, 0.5f, 1.0f })
        {
            const auto difference = noiseLevel<Reverb> (time, modify) - noiseLevel<EightLineReverb> (time, modify);
            INFO ("Time " << time << " Modify " << modify << ": " << Reverb::name << " minus 8-line " << difference << " dB");
            CHECK (std::abs (difference) < 2.0);
        }
}
}

TEST_CASE ("Reverbs on the selector are equally loud, so the louder one doesn't win the A/B", "[reverb-slot]")
{
    checkAsLoudAsEightLine<timelooper::FourLineReverb>();
    checkAsLoudAsEightLine<timelooper::DattorroReverb>();
    checkAsLoudAsEightLine<timelooper::DiffuseFdnReverb>();
}

TEST_CASE ("Diff FDN at Modify min is the 8-line exactly (no front diffusion)", "[reverb-slot]")
{
    timelooper::DiffuseFdnReverb diffuse;
    EightLineReverb plain;
    std::mt19937 rng (3);
    std::normal_distribution<float> noise (0.0f, 0.3f);
    auto worst = 0.0f;
    for (int t = 0; t < 60000; ++t)
    {
        diffuse.set (0.6f, 0.0f, false);
        plain.set (0.6f, 0.0f, false);
        const auto in = t < 10000 ? noise (rng) : 0.0f;
        float a = 0, b = 0, c = 0, d = 0;
        diffuse.tick (in, in, a, b);
        plain.tick (in, in, c, d);
        worst = std::max ({ worst, std::abs (a - c), std::abs (b - d) });
    }
    CHECK (worst < 1.0e-9f);
}

#if TIMELOOPER_TUNING
namespace
{
template <typename Reverb>
void checkSwitchTo (std::size_t index)
{
    ReverbSlot slot;
    Reverb alone;
    std::mt19937 rng (5);
    std::normal_distribution<float> noise (0.0f, 0.2f);
    const int switchAt = 80000;
    auto biggestStepBefore = 0.0f, biggestStepDuring = 0.0f, previous = 0.0f, worstAfter = 0.0f;
    for (int t = 0; t < switchAt + 3 * ReverbSlot::fadeTicks; ++t)
    {
        if (t == switchAt)
            slot.select (index);
        slot.set (0.6f, 0.5f, false);
        alone.set (0.6f, 0.5f, false);
        const auto in = noise (rng);
        float l = 0, r = 0, aloneL = 0, aloneR = 0;
        slot.tick (in, in, l, r);
        alone.tick (in, in, aloneL, aloneR);
        const auto step = std::abs (l - previous);
        previous = l;
        if (t > switchAt - 20000 && t < switchAt)
            biggestStepBefore = std::max (biggestStepBefore, step);
        if (t >= switchAt && t < switchAt + ReverbSlot::fadeTicks)
            biggestStepDuring = std::max (biggestStepDuring, step);
        if (t >= switchAt + ReverbSlot::fadeTicks)
            worstAfter = std::max ({ worstAfter, std::abs (l - aloneL * Reverb::slotLevel), std::abs (r - aloneR * Reverb::slotLevel) });
    }
    INFO (Reverb::name << ": biggest step before " << biggestStepBefore << ", during the switch " << biggestStepDuring);
    CHECK (biggestStepDuring < 1.25f * biggestStepBefore);
    CHECK (worstAfter < 1.0e-6f);
    CHECK (slot.current() == index);
}
}

TEST_CASE ("Switching reverbs crossfades without a click and lands on the new reverb's own sound", "[reverb-slot]")
{
    REQUIRE (ReverbSlot::count == 4);
    checkSwitchTo<timelooper::FourLineReverb> (1);
    checkSwitchTo<timelooper::DattorroReverb> (2);
    checkSwitchTo<timelooper::DiffuseFdnReverb> (3);
}
#endif

#if TIMELOOPER_TUNING
namespace
{
struct Run
{
    double peak = 0.0, late = 0.0;
    bool finite = true;
};

// A second of noise into the slot, then silence: the loudest tick, and the loudest in the
// last second.
Run burst (std::size_t algorithm, std::size_t type, const timelooper::reverbtype::Knobs& knobs, float time, float modify, int seconds)
{
    ReverbSlot slot;
    slot.select (algorithm);
    slot.setVoicing (timelooper::reverbtype::voicing (type, knobs));
    slot.setSpread (true, 1.0f);
    slot.set (time, modify, false);
    slot.reset();
    std::mt19937 rng (9);
    std::normal_distribution<float> noise (0.0f, 0.3f);
    Run run;
    const int total = seconds * 62500;
    for (int t = 0; t < total; ++t)
    {
        slot.set (time, modify, false);
        const auto in = t < 62500 ? noise (rng) : 0.0f;
        float l = 0, r = 0;
        slot.tick (in, in, l, r);
        const auto size = std::max (std::abs (l), std::abs (r));
        run.finite = run.finite && std::isfinite (l) && std::isfinite (r);
        run.peak = std::max (run.peak, double (size));
        if (t >= total - 62500)
            run.late = std::max (run.late, double (size));
    }
    return run;
}
}

TEST_CASE ("Every reverb type dies away and none runs away, Shimmer and Spring included", "[reverb-slot][types]")
{
    using timelooper::reverbtype::count;
    using timelooper::reverbtype::Knobs;
    using timelooper::reverbtype::names;
    for (std::size_t algorithm = 0; algorithm < ReverbSlot::count; ++algorithm)
        for (std::size_t type = 0; type < count; ++type)
        {
            INFO (ReverbSlot::names[algorithm] << " " << names[type]);
            // Knobs in the middle, a big Time: gone (60 dB down) within 25 s.
            const auto normal = burst (algorithm, type, Knobs {}, 0.8f, 0.7f, 25);
            CHECK (normal.finite);
            CHECK (normal.peak < 2.0);
            // Shimmer feeds its own tail back an octave up, so it blooms longer: 40 dB (the
            // Dattorro, the densest tail, reaches about 42 dB in 25 s; the others 45 or more).
            const auto shimmer = std::string (names[type]) == "Shimmer";
            CHECK (normal.late < (shimmer ? 0.01 : 0.001) * normal.peak);
            // Everything at its longest and densest: still bounded and still finite.
            const Knobs extreme { 1.0f, 1.0f, 1.0f, 0.0f, 1.0f };
            const auto longest = burst (algorithm, type, extreme, 1.0f, 1.0f, 12);
            CHECK (longest.finite);
            CHECK (longest.peak < 2.0);
            CHECK (longest.late < longest.peak);
        }
}
#endif
