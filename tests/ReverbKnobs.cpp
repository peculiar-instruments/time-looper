// Every voicing knob audibly changes every reverb in the slot (listening build, issue #34).

#include "capsules/time-looper/ReverbSlot.h"
#include "capsules/time-looper/reverbs/ReverbTypes.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <random>
#include <vector>

#if TIMELOOPER_TUNING
namespace
{
using timelooper::ReverbSlot;
namespace reverbtype = timelooper::reverbtype;

struct Measure
{
    double t30 = 0;          // ticks for the tail to fall 30 dB (x2 = RT60)
    double onset = 0;        // first tick the output is heard after a click
    double brightness = 0;   // high-band share of the tail's energy
    double crest = 0;        // peak / RMS over the first 4000 ticks after the onset (low = diffuse)
    double centroid = 0;     // energy-weighted time of the first 20000 ticks after onset
};

Measure measure (std::size_t algorithm, std::size_t type, const reverbtype::Knobs& knobs)
{
    ReverbSlot slot;
    slot.select (algorithm);
    slot.setVoicing (reverbtype::voicing (type, knobs));
    slot.setSpread (false, 0.5f);
    slot.set (0.6f, 0.6f, false);
    slot.reset();
    const int total = 62500 * 10;
    std::vector<float> out (static_cast<std::size_t> (total));
    for (int t = 0; t < total; ++t)
    {
        slot.set (0.6f, 0.6f, false);
        float l = 0, r = 0;
        slot.tick (t == 0 ? 1.0f : 0.0f, t == 0 ? 1.0f : 0.0f, l, r);
        out[static_cast<std::size_t> (t)] = l;
    }
    Measure m;
    int onset = 0;
    while (onset < total - 1 && std::abs (out[static_cast<std::size_t> (onset)]) < 1.0e-4f)
        ++onset;
    m.onset = onset;
    // Smoothed energy envelope in 1000-tick blocks.
    std::vector<double> block;
    for (int b = 0; b + 1000 <= total; b += 1000)
    {
        double e = 0;
        for (int t = b; t < b + 1000; ++t)
            e += double (out[static_cast<std::size_t> (t)]) * out[static_cast<std::size_t> (t)];
        block.push_back (e);
    }
    std::size_t peak = 0;
    for (std::size_t i = 0; i < block.size(); ++i)
        if (block[i] > block[peak])
            peak = i;
    std::size_t end = peak;
    while (end < block.size() - 1 && block[end] > block[peak] * 1.0e-3)
        ++end;
    m.t30 = double (end - peak) * 1000.0;
    double hi = 0, all = 0;
    for (int t = onset + 20000; t < onset + 60000 && t < total; ++t)
    {
        const auto x = double (out[static_cast<std::size_t> (t)]);
        const auto d = x - double (out[static_cast<std::size_t> (t - 1)]);
        hi += d * d;
        all += x * x;
    }
    m.brightness = all > 0 ? hi / all : 0;
    double peakAbs = 0, sum = 0;
    for (int t = onset; t < onset + 4000; ++t)
    {
        const auto x = double (out[static_cast<std::size_t> (t)]);
        peakAbs = std::max (peakAbs, std::abs (x));
        sum += x * x;
    }
    m.crest = peakAbs / std::sqrt (sum / 4000.0 + 1e-30);
    double wsum = 0, esum = 0;
    for (int t = onset; t < onset + 20000; ++t)
    {
        const auto e = double (out[static_cast<std::size_t> (t)]) * out[static_cast<std::size_t> (t)];
        wsum += e * (t - onset);
        esum += e;
    }
    m.centroid = esum > 0 ? wsum / esum : 0;
    return m;
}
}

TEST_CASE ("Print what each reverb knob changes", "[.knob-print]")
{
    const char* knobNames[] = { "size", "decay", "preDelay", "highCut", "diffusion" };
    for (std::size_t a = 0; a < ReverbSlot::count; ++a)
    {
        const auto base = measure (a, 3, {});
        printf ("%s (Hall, knobs mid): t30 %.0f onset %.0f bright %.4f crest %.2f centroid %.0f\n", ReverbSlot::names[a], base.t30, base.onset, base.brightness, base.crest, base.centroid);
        for (int knob = 0; knob < 5; ++knob)
            for (const auto value : { 0.0f, 1.0f })
            {
                reverbtype::Knobs k;
                float* fields[] = { &k.size, &k.decay, &k.preDelay, &k.highCut, &k.diffusion };
                *fields[knob] = value;
                const auto m = measure (a, 3, k);
                printf ("   %-9s %.0f: t30 %.0f onset %.0f bright %.4f crest %.2f centroid %.0f\n", knobNames[knob], value, m.t30, m.onset, m.brightness, m.crest, m.centroid);
            }
    }
}
#endif

#if TIMELOOPER_TUNING
TEST_CASE ("Every voicing knob audibly changes every reverb", "[reverb-slot][knobs]")
{
    const auto eightLine = measure (0, 3, {});
    for (std::size_t a = 0; a < ReverbSlot::count; ++a)
    {
        INFO (ReverbSlot::names[a]);
        const auto with = [&] (float reverbtype::Knobs::*knob, float value) {
            reverbtype::Knobs k;
            k.*knob = value;
            return measure (a, 3, k);
        };
        const auto base = measure (a, 3, {});
        // Tails about as long as the 8-line's at the same settings, so the A/B is fair.
        CHECK (base.t30 > 0.66 * eightLine.t30);
        CHECK (base.t30 < 1.5 * eightLine.t30);
        // Decay: the tail at least three times as long from min to max.
        CHECK (with (&reverbtype::Knobs::decay, 1.0f).t30 > 3.0 * with (&reverbtype::Knobs::decay, 0.0f).t30);
        // Pre-delay: the reverb starts at least 60 ms later (at the top Clock step).
        CHECK (with (&reverbtype::Knobs::preDelay, 1.0f).onset - with (&reverbtype::Knobs::preDelay, 0.0f).onset > 3750.0);
        // Hi Cut (Tail): the tail at least three times brighter from min to max.
        CHECK (with (&reverbtype::Knobs::highCut, 1.0f).brightness > 3.0 * with (&reverbtype::Knobs::highCut, 0.0f).brightness);
        // Size: a bigger room, its energy arriving later.
        CHECK (with (&reverbtype::Knobs::size, 1.0f).centroid > 1.25 * with (&reverbtype::Knobs::size, 0.0f).centroid);
        // Diffusion: a smoother onset (lower peak against its level).
        CHECK (with (&reverbtype::Knobs::diffusion, 0.0f).crest > 1.1 * with (&reverbtype::Knobs::diffusion, 1.0f).crest);
    }
}
#endif

#if TIMELOOPER_TUNING
    #include "capsules/time-looper/Parameters.h"
    #include <PluginProcessor.h>
namespace
{
void setParameter (PluginProcessor& processor, const char* id, float value)
{
    for (auto* p : processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->getParameterID() == id)
            r->setValueNotifyingHost (r->convertTo0to1 (value));
}
}

TEST_CASE ("Print the reverb knob readouts", "[.readout-print]")
{
    namespace param = timelooper::param;
    PluginProcessor processor;
    const std::array knobs { &param::tuneReverbSize, &param::tuneReverbDecay, &param::tuneReverbPreDelay, &param::tuneReverbHighCut, &param::tuneReverbDiffusion };
    for (int a = 0; a < 4; ++a)
        for (const auto type : { 3, 1, 4 })
        {
            setParameter (processor, param::tuneReverb.id, float (a));
            setParameter (processor, param::tuneReverbType.id, float (type));
            printf ("%s %s:", ReverbSlot::names[std::size_t (a)], reverbtype::names[std::size_t (type)]);
            for (const auto* knob : knobs)
            {
                printf ("  %s", knob->name);
                for (const auto v : { 0.0f, 50.0f, 100.0f })
                {
                    setParameter (processor, knob->id, v);
                    printf (" [%s]", processor.describeParameter (knob->id).toRawUTF8());
                }
                setParameter (processor, knob->id, 50.0f);
            }
            printf ("\n");
        }
}
#endif

#if TIMELOOPER_TUNING
TEST_CASE ("Reverb knob readouts are in real units and move the right way", "[reverb-slot][readouts]")
{
    namespace param = timelooper::param;
    PluginProcessor processor;
    const auto read = [&] (const params::FloatParameter& knob, float value) {
        setParameter (processor, knob.id, value);
        const auto text = processor.describeParameter (knob.id);
        setParameter (processor, knob.id, 50.0f);
        return text;
    };
    // The number at the front, in Hz for Hi Cut.
    const auto number = [] (const juce::String& text) {
        return text.getDoubleValue() * (text.endsWith ("kHz") ? 1000.0 : 1.0);
    };
    for (int a = 0; a < static_cast<int> (ReverbSlot::count); ++a)
    {
        setParameter (processor, param::tuneReverb.id, static_cast<float> (a));
        setParameter (processor, param::tuneReverbType.id, 3.0f);   // Hall
        INFO (ReverbSlot::names[static_cast<std::size_t> (a)]);
        // Size in metres, bigger clockwise.
        CHECK (read (param::tuneReverbSize, 0.0f).endsWith (" m"));
        CHECK (number (read (param::tuneReverbSize, 100.0f)) > 2.0 * number (read (param::tuneReverbSize, 0.0f)));
        // Decay in seconds, longer clockwise.
        CHECK (read (param::tuneReverbDecay, 100.0f).endsWith (" s"));
        CHECK (read (param::tuneReverbDecay, 0.0f).endsWith ("ms"));
        // Pre-delay: None to 100 ms.
        CHECK (read (param::tuneReverbPreDelay, 0.0f) == "None");
        CHECK (read (param::tuneReverbPreDelay, 100.0f) == "100 ms");
        // Hi Cut (Tail) in kHz, higher (brighter) clockwise.
        const auto least = read (param::tuneReverbHighCut, 0.0f), middle = read (param::tuneReverbHighCut, 50.0f);
        CHECK (middle.endsWith ("Hz"));
        CHECK (number (middle) > 2.0 * number (least));
        // Diffusion 0% to 100%.
        CHECK (read (param::tuneReverbDiffusion, 0.0f) == "0%");
        CHECK (read (param::tuneReverbDiffusion, 100.0f) == "100%");
    }
}
#endif
