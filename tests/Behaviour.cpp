// Behavioural regression suite. These tests judge what the plugin DOES (levels, audible
// change, clicks, tails, state round trips), not how it is built, so a change that makes
// it quieter, silent, clicky or deaf fails here. See docs/DIRECTION.md "Every setting
// must survive save and reload".
//
// Set TL_RENDER_DIR to also write short listening WAVs of a standard phrase per mode
// (the "[render]" test below); CI uploads them as an artifact.

#include "capsules/time-looper/TimeLooperCapsule.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <random>
#include <string_view>

namespace
{
namespace param = timelooper::param;
constexpr double sampleRate = 48000.0;

juce::RangedAudioParameter& find (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}

void set (PluginProcessor& processor, const char* id, float value)
{
    auto& p = find (processor, id);
    p.setValueNotifyingHost (p.convertTo0to1 (value));
}

struct Stereo
{
    std::vector<float> left, right;
};

Stereo render (PluginProcessor& processor, const std::vector<float>& input, int blockSize = 64)
{
    Stereo out { std::vector<float> (input.size()), std::vector<float> (input.size()) };
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    const auto total = static_cast<int> (input.size());
    for (int start = 0; start < total; start += blockSize)
    {
        const auto count = std::min (blockSize, total - start);
        audio.setSize (2, count, false, false, true);
        for (int i = 0; i < count; ++i)
        {
            audio.setSample (0, i, input[static_cast<std::size_t> (start + i)]);
            audio.setSample (1, i, input[static_cast<std::size_t> (start + i)]);
        }
        processor.processBlock (audio, midi);
        for (int i = 0; i < count; ++i)
        {
            out.left[static_cast<std::size_t> (start + i)] = audio.getSample (0, i);
            out.right[static_cast<std::size_t> (start + i)] = audio.getSample (1, i);
        }
    }
    return out;
}

// The standard phrase: four plucked notes over 2 s, decaying, with a few harmonics.
// Deterministic, and peaks at `peak`.
std::vector<float> phrase (double seconds, float peak = 0.5f)
{
    std::vector<float> signal (static_cast<std::size_t> (seconds * sampleRate), 0.0f);
    const std::array<double, 4> notes { 220.0, 277.18, 329.63, 440.0 };
    for (std::size_t n = 0; n < notes.size(); ++n)
    {
        const auto start = static_cast<std::size_t> (static_cast<double> (n) * 0.5 * sampleRate);
        for (std::size_t i = start; i < signal.size(); ++i)
        {
            const auto t = static_cast<double> (i - start) / sampleRate;
            if (t > 1.2)
                break;
            const auto envelope = std::exp (-3.0 * t) * std::min (1.0, t * 400.0);
            auto v = 0.0;
            for (int h = 1; h <= 3; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * notes[n] * h * t) / h;
            signal[i] += static_cast<float> (envelope * v);
        }
    }
    auto top = 0.0f;
    for (const auto s : signal)
        top = std::max (top, std::abs (s));
    for (auto& s : signal)
        s *= peak / top;
    return signal;
}

std::vector<float> silence (double seconds)
{
    return std::vector<float> (static_cast<std::size_t> (seconds * sampleRate), 0.0f);
}

std::vector<float> join (std::vector<float> a, const std::vector<float>& b)
{
    a.insert (a.end(), b.begin(), b.end());
    return a;
}

double power (const std::vector<float>& x, std::size_t from = 0, std::size_t to = static_cast<std::size_t> (-1))
{
    to = std::min (to, x.size());
    auto sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double> (x[i]) * x[i];
    return sum / static_cast<double> (std::max<std::size_t> (to - from, 1));
}

double db (double ratio)
{
    return 10.0 * std::log10 (ratio + 1.0e-20);
}

float peakOf (const Stereo& s)
{
    auto peak = 0.0f;
    for (std::size_t i = 0; i < s.left.size(); ++i)
        peak = std::max ({ peak, std::abs (s.left[i]), std::abs (s.right[i]) });
    return peak;
}

float largestStep (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    auto step = 0.0f;
    for (auto i = std::max<std::size_t> (from, 1); i < std::min (to, x.size()); ++i)
        step = std::max (step, std::abs (x[i] - x[i - 1]));
    return step;
}

// How different two renders are, in dB relative to the first one's power. Identical = very
// negative; unrelated or one silent = about 0 dB.
double differenceDb (const std::vector<float>& a, const std::vector<float>& b)
{
    auto error = 0.0, total = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        error += static_cast<double> (a[i] - b[i]) * (a[i] - b[i]);
        total += static_cast<double> (a[i]) * a[i];
    }
    return db (error / std::max (total, 1.0e-12));
}

// ---- Scenarios -------------------------------------------------------------------

// Everything at 100% wet, reverb, and the loop primed: 2 s of phrase (which the loop
// records, so the end of it is the fourth note still ringing), then Loop on while a
// quieter phrase keeps playing live. Every parameter matters somewhere in it.
constexpr double phraseSeconds = 2.0;
constexpr double loopSeconds = 2.0;

Stereo standardScenario (const std::function<void (PluginProcessor&)>& configure)
{
    PluginProcessor processor;
    set (processor, param::mix.id, 100.0f);
    set (processor, param::loopLength.id, 50.0f);
#if TIMELOOPER_TUNING
    // The listening build opens on the Hall reverb type; judge the reverb as it ships.
    set (processor, param::tuneReverbType.id, 0.0f);
#endif
    configure (processor);
    processor.prepareToPlay (sampleRate, 64);
    auto first = render (processor, phrase (phraseSeconds));
    set (processor, param::loopOn.id, 1.0f);
    const auto second = render (processor, phrase (loopSeconds, 0.3f));   // playing over the loop
    first.left.insert (first.left.end(), second.left.begin(), second.left.end());
    first.right.insert (first.right.end(), second.right.begin(), second.right.end());
    return first;
}
}

// ---- 1. Every exposed parameter audibly changes the output --------------------------

TEST_CASE ("Every exposed parameter audibly changes the output at min, mid and max", "[behaviour][params]")
{
    struct Entry
    {
        const char* id;
        std::vector<float> values;
        bool loopSection = false;   // compare only the loop-playing part (where it matters)
        float loopMode = 1.0f;      // the loop mode to test in: 0 Env, 1 Tape (default), 2 Stretch
        bool overdub = false;       // overdub held while playing over the loop (Fade, No Dub)
        std::function<void (PluginProcessor&)> extra {};   // the setup it needs to matter
        bool testedElsewhere = false;   // needs a move mid-render; has its own test below
    };
    const auto is = [] (const char* id, const auto& p) { return std::string_view (id) == p.id; };
    const auto loopControl = [&] (const char* id) {
        return is (id, param::loopLength) || is (id, param::routing) || is (id, param::loopMode) || is (id, param::loopModify)
            || is (id, param::loopFade) || std::string_view (id) == "fade_floor" || is (id, param::levelBalance)
            || is (id, param::directLoop) || is (id, param::loopHalf);
    };
    // Fade and its prototype tuning floor only act while overdubbing.
    const auto needsOverdub = [&] (const char* id) { return is (id, param::loopFade) || std::string_view (id) == "fade_floor"; };
    std::vector<Entry> entries;
    entries.push_back ({ params::outputGain.id, { params::outputGain.minimum, -30.0f, params::outputGain.maximum } });
    entries.push_back ({ params::inputTrim.id, { params::inputTrim.minimum, -6.0f, params::inputTrim.maximum } });
    for (const auto* p : param::floats)
    {
        // The prototype Fade floor's bottom half all but erases the loop each pass, so only
        // its two ends are told apart; its exact effect is tested in Overdub.cpp.
        if (std::string_view (p->id) == "fade_floor")
            entries.push_back ({ p->id, { p->minimum, p->maximum }, true, 1.0f, true });
        // Reverb Hi Cut (Tail) only moves the highs, and Pre-delay has nothing to shorten on the
        // Pedal type (no gap of its own): told apart at their two ends.
        else if (std::string_view (p->id) == "reverb_high_cut" || std::string_view (p->id) == "reverb_predelay")
            entries.push_back ({ p->id, { p->minimum, p->maximum }, loopControl (p->id), 1.0f, needsOverdub (p->id) });
        else
            entries.push_back ({ p->id, { p->minimum, 0.5f * (p->minimum + p->maximum), p->maximum }, loopControl (p->id), 1.0f, needsOverdub (p->id) });
    }
    // Direct only matters with the loop routed into the wet.
    for (auto& e : entries)
        if (is (e.id, param::directLoop))
            e.extra = [] (PluginProcessor& p) { set (p, param::routing.id, 2.0f); };
    for (const auto* p : param::stepped)
    {
        std::vector<float> values { 0.0f };
        if (p->count > 2)
            values.push_back (static_cast<float> (p->count / 2));
        values.push_back (static_cast<float> (p->count - 1));
        entries.push_back ({ p->id, values, loopControl (p->id) });
    }
    // The loop Modify knob must also change the sound in Stretch and in Env.
    entries.push_back ({ param::loopModify.id, { 0.0f, 50.0f, 100.0f }, true, 2.0f });   // Stretch
    entries.push_back ({ param::loopModify.id, { 0.0f, 50.0f, 100.0f }, true, 0.0f });   // Env
    for (const auto* p : param::bools)
        entries.push_back ({ p->id, { 0.0f, 1.0f }, is (p->id, param::loopOn) || is (p->id, param::loopOverdub) || is (p->id, param::loopNoDub) || is (p->id, param::loopHalf), 1.0f,
                             is (p->id, param::loopNoDub) });
    for (auto& e : entries)
    {
        // At 100% Mix there is no dry to kill.
        if (is (e.id, param::dryKill))
            e.extra = [] (PluginProcessor& p) { set (p, param::mix.id, 50.0f); };
        // Width and Spread Solo only act with Spread on; Spread is tested at full width.
        if (is (e.id, param::stereoWidth) || is (e.id, param::spreadSolo))
            e.extra = [] (PluginProcessor& p) { set (p, param::spread.id, 1.0f); };
        if (is (e.id, param::spread))
            e.extra = [] (PluginProcessor& p) { set (p, param::stereoWidth.id, 100.0f); };
        // The ramp's speed, shape and sweep only act while something bounces: bounce Clock.
        if (is (e.id, param::rampSpeed) || is (e.id, param::rampShape) || is (e.id, param::rampSweepTop))
            e.extra = [] (PluginProcessor& p) {
                set (p, param::rampClock.id, 1.0f);
                set (p, param::clock.id, 6.0f);   // mid-range, so both sweeps move it
            };
        // Clock and Mix sit at the top of their ranges here: bounce them down (Sweep Top).
        if (is (e.id, param::rampClock) || is (e.id, param::rampMix))
            e.extra = [] (PluginProcessor& p) { set (p, param::rampSweepTop.id, 1.0f); };
        // Smooth only matters with Clock between two steps.
        if (is (e.id, param::smooth))
            e.extra = [] (PluginProcessor& p) { set (p, param::clock.id, 7.5f); };
        // Trails only acts when the wet is switched off with a tail ringing.
        if (is (e.id, param::trails))
            e.testedElsewhere = true;
        // Reset All is a held trigger, not a sound of its own: tested in ResetAll.cpp.
        if (is (e.id, param::resetAll))
            e.testedElsewhere = true;
#if TIMELOOPER_TUNING
        // Reset Knobs is a trigger (it puts the reverb knobs back), not a sound of its own:
        // tested in MidiLearn.cpp.
        if (is (e.id, param::tuneReverbReset))
            e.testedElsewhere = true;
#endif
    }

    // Every parameter the plugin exposes must be covered above.
    PluginProcessor probe;
    for (auto* p : probe.getParameters())
    {
        const auto id = dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID();
        CAPTURE (id);
        CHECK (std::any_of (entries.begin(), entries.end(), [&] (const auto& e) { return id == e.id; }));
    }

    for (const auto& entry : entries)
    {
        if (entry.testedElsewhere)
            continue;
        std::vector<std::vector<float>> renders;
        const auto from = entry.loopSection ? static_cast<std::ptrdiff_t> (phraseSeconds * sampleRate) : 0;
        for (const auto value : entry.values)
        {
            const auto whole = standardScenario ([&] (PluginProcessor& p) {
                                   set (p, param::loopMode.id, entry.loopMode);
                                   if (entry.overdub)
                                       set (p, param::loopOverdub.id, 1.0f);
                                   if (std::string_view (entry.id) == "fade_floor")
                                       set (p, param::loopFade.id, 0.0f);   // the floor is the bottom of Fade
                                   if (entry.extra)
                                       entry.extra (p);
                                   set (p, entry.id, value);
                               }).left;
            renders.emplace_back (whole.begin() + from, whole.end());
        }

        for (std::size_t a = 0; a < renders.size(); ++a)
        {
            CHECK (power (renders[a]) > 1.0e-9);   // never silent (freeze/loop-only cases still sound)
            for (std::size_t b = a + 1; b < renders.size(); ++b)
            {
                CAPTURE (entry.id, entry.values[a], entry.values[b]);
                CHECK (differenceDb (renders[a], renders[b]) > -10.0);
            }
        }
    }
}

// ---- 2. Loudness: 100% wet is about as loud as the dry, peaks under 0 dBFS ----------

TEST_CASE ("Every wet mode at 100% is within 4 dB of the dry (about 1 dB at normal settings), peaks under 0 dBFS", "[behaviour][level]")
{
    for (const auto mode : { 0.0f, 1.0f, 2.0f })
        for (const auto time : { 10.0f, 50.0f, 100.0f })
            for (const auto modify : { 0.0f, 50.0f })
            {
                CAPTURE (mode, time, modify);
                PluginProcessor processor;
                set (processor, param::mix.id, 100.0f);
                set (processor, param::wetMode.id, mode);
                set (processor, param::wetTime.id, time);
                set (processor, param::wetModify.id, modify);
                processor.prepareToPlay (sampleRate, 64);

                const auto input = join (phrase (3.0), silence (2.0));
                const auto output = render (processor, input);
                const auto gain = db (power (output.left) / power (input));
                CAPTURE (gain);
                CHECK (gain >= -4.0);
                CHECK (gain <= 4.0);
            }

    for (const auto mode : { 0.0f, 1.0f, 2.0f })
    {
        CAPTURE (mode);
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::wetMode.id, mode);
        set (processor, param::wetModify.id, 90.0f);
        processor.prepareToPlay (sampleRate, 64);
        CHECK (peakOf (render (processor, join (phrase (3.0, 1.0f), silence (2.0)))) <= 1.0f);
    }
}

TEST_CASE ("Every loop mode at 100% is within 4 dB of the dry (about 1 dB at normal settings), peaks under 0 dBFS", "[behaviour][level]")
{
    // Every Tape and Stretch zone of the loop Modify knob (the middle of each zone's MIDI
    // value range, on a whole-% knob step), and Env sensitivities.
    using timelooper::Looper;
    struct Setting
    {
        float loopMode;
        float value;
    };
    const auto centre = [] (const auto& tops, std::size_t zone) {
        const auto low = zone == 0 ? 0 : tops[zone - 1] + 1;
        return std::round (100.0f * static_cast<float> (low + tops[zone]) / 2.0f / 127.0f);
    };
    std::vector<Setting> settings;
    for (std::size_t speed = 0; speed < Looper::speeds.size(); ++speed)
    {
        settings.push_back ({ 1.0f, centre (Looper::speedZoneTops, speed) });
        REQUIRE (Looper::speedZone (settings.back().value / 100.0f) == speed);
    }
    for (std::size_t stretch = 0; stretch < Looper::stretchRates.size(); ++stretch)
    {
        settings.push_back ({ 2.0f, centre (Looper::stretchZoneTops, stretch) });
        REQUIRE (Looper::stretchZone (settings.back().value / 100.0f) == stretch);
    }
    for (const auto sensitivity : { 0.0f, 50.0f, 100.0f })
        settings.push_back ({ 0.0f, sensitivity });

    for (const auto& setting : settings)
    {
        CAPTURE (setting.loopMode, setting.value);
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        // Wet frozen while empty: it adds nothing, live or to what the loop captures.
        set (processor, param::wetFreeze.id, 1.0f);
        set (processor, param::loopLength.id, 50.0f);
        set (processor, param::loopMode.id, setting.loopMode);
        set (processor, param::loopModify.id, setting.value);
        processor.prepareToPlay (sampleRate, 64);

        // A steady tone fills the loop, then Loop on over silence: only the loop is heard.
        std::vector<float> tone (static_cast<std::size_t> (2.0 * sampleRate));
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] = 0.5f * std::sin (static_cast<float> (i) * 0.07f);
        render (processor, tone);
        set (processor, param::loopOn.id, 1.0f);
        const auto output = render (processor, silence (1.0));

        const auto gain = db (power (output.left, 12000, 48000) / power (tone));
        CAPTURE (gain);
        CHECK (gain >= -4.0);
        CHECK (gain <= 4.0);
        CHECK (peakOf (output) <= 1.0f);
    }
}

// ---- 3. Switches: no clicks, no stale tails, no silence ------------------------------

TEST_CASE ("Wet mode and routing switches give no clicks, stale tails or silence", "[behaviour][switches]")
{
    // Continuous playing through the switches: the phrase repeated, a note every half second.
    std::vector<float> input;
    for (int repeat = 0; repeat < 3; ++repeat)
        input = join (input, phrase (2.0));
    const auto switchAt = static_cast<std::size_t> (3.0 * sampleRate);

    const auto run = [&] (const std::function<void (PluginProcessor&)>& beforeSwitch,
                          const std::function<void (PluginProcessor&)>& doSwitch) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        beforeSwitch (processor);
        processor.prepareToPlay (sampleRate, 64);
        auto output = render (processor, { input.begin(), input.begin() + static_cast<std::ptrdiff_t> (switchAt) });
        doSwitch (processor);
        const auto after = render (processor, { input.begin() + static_cast<std::ptrdiff_t> (switchAt), input.end() });
        output.left.insert (output.left.end(), after.left.begin(), after.left.end());
        return output.left;
    };

    struct Switch
    {
        const char* name;
        const char* id;
        float from, to;
    };
    for (const auto& sw : { Switch { "reverb to delay", param::wetMode.id, 0.0f, 1.0f },
                            Switch { "delay to reverb", param::wetMode.id, 1.0f, 0.0f },
                            Switch { "reverb to slip", param::wetMode.id, 0.0f, 2.0f },
                            Switch { "slip to delay", param::wetMode.id, 2.0f, 1.0f },
                            Switch { "delay to slip", param::wetMode.id, 1.0f, 2.0f },
                            Switch { "routing input to both", param::routing.id, 0.0f, 1.0f },
                            Switch { "routing both to input", param::routing.id, 1.0f, 0.0f } })
    {
        CAPTURE (sw.name);
        // The reference is how jumpy each of the two settings is on its own: the new mode may
        // simply have a rougher output than the old one.
        const auto untouchedFrom = run ([&] (PluginProcessor& p) { set (p, sw.id, sw.from); }, [] (PluginProcessor&) {});
        const auto untouchedTo = run ([&] (PluginProcessor& p) { set (p, sw.id, sw.to); }, [] (PluginProcessor&) {});
        const auto switched = run ([&] (PluginProcessor& p) { set (p, sw.id, sw.from); },
                                  [&] (PluginProcessor& p) { set (p, sw.id, sw.to); });

        // No click: the biggest sample-to-sample jump around the switch stays within 1.5x the
        // biggest jump either setting makes on its own.
        const auto window = switchAt + 4800;
        const auto reference = std::max (largestStep (untouchedFrom, switchAt - 100, window), largestStep (untouchedTo, switchAt - 100, window));
        CHECK (largestStep (switched, switchAt - 100, window) <= 1.5f * reference + 1.0e-4f);

        // No silence: the wet comes back after the switch, at a comparable level.
        const auto before = power (switched, switchAt - 48000, switchAt);
        const auto later = power (switched, switchAt + 24000, switchAt + 72000);
        CHECK (db (later / before) > -12.0);
    }

    // No stale tail: tail built up in one mode must not come back after a round trip.
    for (int firstIndex = 0; firstIndex < 3; ++firstIndex)
        for (int otherIndex = 0; otherIndex < 3; ++otherIndex)
    {
        if (otherIndex == firstIndex)
            continue;
        const auto first = static_cast<float> (firstIndex);
        const auto other = static_cast<float> (otherIndex);
        CAPTURE (first, other);
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::wetMode.id, first);
        set (processor, param::wetTime.id, 80.0f);
        set (processor, param::wetModify.id, 80.0f);
        processor.prepareToPlay (sampleRate, 64);
        render (processor, phrase (2.0));
        // Freeze while away, so an uncleared buffer would still hold the phrase when we
        // come back (Slip's window is short enough that silence alone would flush it).
        set (processor, param::wetFreeze.id, 1.0f);
        set (processor, param::wetMode.id, other);
        render (processor, silence (1.0));          // time for the old mode to be cleared
        set (processor, param::wetFreeze.id, 0.0f);
        set (processor, param::wetMode.id, first);
        const auto back = render (processor, silence (1.0));
        CHECK (power (back.left) < 1.0e-10);
    }
}

TEST_CASE ("Loop mode switches while the loop plays give no clicks or silence", "[behaviour][switches][loop]")
{
    // Fill the loop with the phrase, play it, switch loop mode a second later.
    const auto switchAt = static_cast<std::size_t> (1.0 * sampleRate);
    const auto run = [&] (float from, float to, bool doSwitch) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::wetFreeze.id, 1.0f);   // wet frozen while empty: the loop alone
        set (processor, param::loopLength.id, 50.0f);
        set (processor, param::loopMode.id, from);
        processor.prepareToPlay (sampleRate, 64);
        render (processor, phrase (2.0));
        set (processor, param::loopOn.id, 1.0f);
        auto output = render (processor, silence (1.0));
        if (doSwitch)
            set (processor, param::loopMode.id, to);
        const auto after = render (processor, silence (2.0));
        output.left.insert (output.left.end(), after.left.begin(), after.left.end());
        return output.left;
    };

    for (int fromIndex = 0; fromIndex < 3; ++fromIndex)
        for (int toIndex = 0; toIndex < 3; ++toIndex)
        {
            if (fromIndex == toIndex)
                continue;
            const auto from = static_cast<float> (fromIndex);
            const auto to = static_cast<float> (toIndex);
            CAPTURE (from, to);
            const auto untouchedFrom = run (from, to, false);
            const auto untouchedTo = run (to, from, false);
            const auto switched = run (from, to, true);

            const auto window = switchAt + 4800;
            // The new mode resumes from the same spot in the loop, which the untouched runs
            // may not be playing then, so the switched run's own steepest content in the
            // second after the switch counts too: a click is steeper than any of it.
            const auto ownContent = largestStep (switched, window, window + 48000);
            const auto reference = std::max ({ largestStep (untouchedFrom, switchAt - 100, window), largestStep (untouchedTo, switchAt - 100, window), ownContent });
            CAPTURE (ownContent, reference);
            CHECK (largestStep (switched, switchAt - 100, window) <= 1.5f * reference + 1.0e-4f);

            const auto before = power (switched, switchAt - 24000, switchAt);
            const auto later = power (switched, switchAt + 24000, switchAt + 72000);
            CHECK (db (later / before) > -12.0);
        }
}

// ---- 4. Save and reload renders identically ------------------------------------------

TEST_CASE ("A saved and reloaded plugin renders identically", "[behaviour][state]")
{
    for (const auto seed : { 1u, 2u, 3u })
    {
        CAPTURE (seed);
        std::mt19937 random (seed);
        std::uniform_real_distribution<float> unit (0.0f, 1.0f);

        PluginProcessor original;
        for (auto* p : original.getParameters())
        {
            // Switches take on or off, the rest anywhere in their range.
            const auto isSwitch = dynamic_cast<juce::AudioParameterBool*> (p) != nullptr;
            const auto value = unit (random);
            dynamic_cast<juce::RangedAudioParameter*> (p)->setValueNotifyingHost (isSwitch ? (value < 0.5f ? 0.0f : 1.0f) : value);
        }
        set (original, param::mix.id, 100.0f);
        set (original, param::loopOn.id, 1.0f);   // saved with Loop on

        juce::MemoryBlock state;
        original.getStateInformation (state);
        PluginProcessor restored;
        restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));

        for (auto* p : original.getParameters())
        {
            const auto id = dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID();
            CAPTURE (id);
            CHECK (find (restored, id.toRawUTF8()).getValue() == Catch::Approx (find (original, id.toRawUTF8()).getValue()));
        }

        const auto input = join (phrase (3.0), silence (1.0));
        original.prepareToPlay (sampleRate, 64);
        restored.prepareToPlay (sampleRate, 64);
        const auto a = render (original, input);
        const auto b = render (restored, input);
        CHECK (differenceDb (a.left, b.left) < -90.0);
        CHECK (differenceDb (a.right, b.right) < -90.0);
    }
}

// ---- 5. Listening renders ---------------------------------------------------------------

namespace
{
void writeWav (const juce::File& file, const Stereo& audio)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (auto* fileStream = dynamic_cast<juce::FileOutputStream*> (stream.get()); fileStream != nullptr)
        fileStream->setPosition (0), fileStream->truncate();
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                   .withSampleRate (sampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (16));
    REQUIRE (writer != nullptr);
    juce::AudioBuffer<float> buffer (2, static_cast<int> (audio.left.size()));
    buffer.copyFrom (0, 0, audio.left.data(), buffer.getNumSamples());
    buffer.copyFrom (1, 0, audio.right.data(), buffer.getNumSamples());
    REQUIRE (writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()));
}
}

TEST_CASE ("Render listening WAVs of the standard phrase per mode", "[behaviour][render]")
{
    const auto* directory = std::getenv ("TL_RENDER_DIR");
    if (directory == nullptr)
    {
        SUCCEED ("TL_RENDER_DIR not set, no WAVs written");
        return;
    }
    const juce::File folder { juce::String::fromUTF8 (directory) };
    REQUIRE (folder.createDirectory().wasOk());

    struct Render
    {
        const char* name;
        std::function<void (PluginProcessor&)> configure;
        bool loop;
        bool liveOverLoop = false;   // keep playing (quieter) while the loop plays, for Env
    };
    const std::vector<Render> renders {
        { "01-dry-reference", [] (PluginProcessor& p) { set (p, param::mix.id, 0.0f); }, false },
        { "02-reverb-mix50-default", [] (PluginProcessor&) {}, false },
        { "03-reverb-mix100", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); }, false },
        { "04-reverb-long-smeared", [] (PluginProcessor& p) { set (p, param::wetTime.id, 90.0f); set (p, param::wetModify.id, 100.0f); }, false },
        { "05-reverb-clock-6kHz", [] (PluginProcessor& p) { set (p, param::clock.id, 3.0f); }, false },
        { "06-reverb-clock-2kHz", [] (PluginProcessor& p) { set (p, param::clock.id, 0.0f); }, false },
        { "07-delay-short-feedback", [] (PluginProcessor& p) { set (p, param::wetMode.id, 1.0f); set (p, param::wetTime.id, 40.0f); set (p, param::wetModify.id, 50.0f); }, false },
        { "08-delay-long-infinite", [] (PluginProcessor& p) { set (p, param::wetMode.id, 1.0f); set (p, param::wetTime.id, 70.0f); set (p, param::wetModify.id, 100.0f); }, false },
        { "09-loop-tape-1x", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); }, true },
        { "10-loop-tape-half", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopModify.id, 56.0f); }, true },
        { "11-loop-tape-double", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopModify.id, 81.0f); }, true },
        { "12-loop-tape-reverse", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopModify.id, 31.0f); }, true },
        { "13-slip-short-octave-up", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::wetMode.id, 2.0f); set (p, param::wetTime.id, 15.0f); set (p, param::wetModify.id, 100.0f); }, false },
        { "14-slip-long-1x", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::wetMode.id, 2.0f); set (p, param::wetTime.id, 80.0f); set (p, param::wetModify.id, 50.0f); }, false },
        { "15-slip-reverse", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::wetMode.id, 2.0f); set (p, param::wetTime.id, 60.0f); set (p, param::wetModify.id, 25.0f); }, false },
        { "16-loop-stretch-2x", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopMode.id, 2.0f); set (p, param::loopModify.id, 82.0f); }, true },
        { "17-loop-stretch-stalled", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopMode.id, 2.0f); set (p, param::loopModify.id, 50.0f); }, true },
        { "18-loop-stretch-reverse", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopMode.id, 2.0f); set (p, param::loopModify.id, 28.0f); }, true },
        { "19-loop-env", [] (PluginProcessor& p) { set (p, param::mix.id, 100.0f); set (p, param::loopMode.id, 0.0f); }, true, true },
    };

    for (const auto& r : renders)
    {
        PluginProcessor processor;
        set (processor, param::loopLength.id, 60.0f);
        r.configure (processor);
        processor.prepareToPlay (sampleRate, 64);
        auto audio = render (processor, join (phrase (3.0), silence (r.loop ? 0.0 : 2.0)));
        if (r.loop)
        {
            set (processor, param::loopOn.id, 1.0f);
            const auto more = render (processor, r.liveOverLoop ? phrase (2.5, 0.3f) : silence (2.5));
            audio.left.insert (audio.left.end(), more.left.begin(), more.left.end());
            audio.right.insert (audio.right.end(), more.right.begin(), more.right.end());
        }
        writeWav (folder.getChildFile (juce::String (r.name) + ".wav"), audio);
    }
}

// Slip at short Time, for listening to the level wobble as the two taps cross (a 440 Hz
// sustained tone, and the standard phrase), at +7 and +12 semitones forward (Modify 79% and
// 98%, inside those steps). Hidden; writes to TL_RENDER_DIR.
TEST_CASE ("Render listening WAVs of Slip at short Time", "[.render-slip]")
{
    const auto* directory = std::getenv ("TL_RENDER_DIR");
    REQUIRE (directory != nullptr);
    const juce::File folder { juce::String::fromUTF8 (directory) };
    REQUIRE (folder.createDirectory().wasOk());

    std::vector<float> tone (static_cast<std::size_t> (4.0 * sampleRate));
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.4f * static_cast<float> (std::sin (2.0 * 3.14159265358979323846 * 440.0 * static_cast<double> (i) / sampleRate));

    struct Source
    {
        const char* name;
        std::vector<float> input;
    };
    const std::vector<Source> sources { { "tone", tone }, { "phrase", join (phrase (3.0), silence (2.0)) } };
    for (const auto& source : sources)
        for (const auto& [shift, modify] : { std::pair { "plus7", 79.0f }, std::pair { "plus12", 98.0f } })
        {
            PluginProcessor processor;
            set (processor, param::mix.id, 100.0f);
            set (processor, param::wetMode.id, 2.0f);
            set (processor, param::wetTime.id, 35.0f);
            set (processor, param::wetModify.id, modify);
            processor.prepareToPlay (sampleRate, 64);
            writeWav (folder.getChildFile (juce::String ("slip-short-") + source.name + "-" + shift + ".wav"), render (processor, source.input));
        }
}

// ---- 6. Defaults: a fresh instance, as a host loads it, is audible in every mode -----

TEST_CASE ("A fresh default instance is audible through the wet, as a host loads it", "[behaviour][defaults]")
{
    struct Layout
    {
        double rate;
        int block;
    };
    for (const auto& layout : { Layout { 44100.0, 512 }, Layout { 48000.0, 64 }, Layout { 96000.0, 1024 }, Layout { 48000.0, 37 } })
        for (const auto mode : { 0.0f, 1.0f, 2.0f })
            for (const auto routing : { 0.0f, 1.0f })   // Input and Both
            {
                CAPTURE (layout.rate, layout.block, mode, routing);

                // As Logic does: a fresh instance, state saved and loaded, then prepareToPlay.
                PluginProcessor fresh;
                juce::MemoryBlock state;
                fresh.getStateInformation (state);
                PluginProcessor processor;
                processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
                set (processor, param::mix.id, 100.0f);
                set (processor, param::wetMode.id, mode);
                set (processor, param::routing.id, routing);
                processor.prepareToPlay (layout.rate, layout.block);

                // A sustained chord of five unrelated tones, loop off: the wet alone must be clearly
                // audible. (One pure tone can sit in a dip of the reverb's response; a chord can't.)
                std::vector<float> tone (static_cast<std::size_t> (2.0 * layout.rate));
                for (std::size_t i = 0; i < tone.size(); ++i)
                    for (const auto hz : { 200.0f, 313.0f, 487.0f, 731.0f, 1130.0f })
                        tone[i] += 0.06f * std::sin (static_cast<float> (i) * hz * 2.0f * juce::MathConstants<float>::pi / static_cast<float> (layout.rate));
                const auto output = render (processor, tone, layout.block);
                const auto half = tone.size() / 2;
                const auto gain = db (power (output.left, half, tone.size()) / power (tone, half, tone.size()));
                CAPTURE (gain);
                CHECK (gain > -6.0);
                CHECK (gain < 6.0);
            }
}

TEST_CASE ("A fresh default instance has the documented defaults", "[behaviour][defaults]")
{
    PluginProcessor processor;
    const auto value = [&] (const char* id) {
        auto& p = find (processor, id);
        return p.convertFrom0to1 (p.getValue());
    };
    CHECK (value (param::mix.id) == Catch::Approx (50.0f));
    CHECK (value (param::wetMode.id) == Catch::Approx (0.0f));    // Reverb
    CHECK (value (param::routing.id) == Catch::Approx (0.0f));    // Input: the wet hears the live signal
    CHECK (value (param::loopOn.id) == Catch::Approx (0.0f));
    CHECK (value (param::wetFreeze.id) == Catch::Approx (0.0f));
    CHECK (value (param::clock.id) == Catch::Approx (10.0f));     // 64 kHz
    CHECK (value (param::loopMode.id) == Catch::Approx (1.0f));   // Tape (switch order Env, Tape, Stretch)
    CHECK (value (params::outputGain.id) == Catch::Approx (0.0f));
    CHECK (value (params::inputTrim.id) == Catch::Approx (0.0f).margin (1.0e-4));
    CHECK (value (param::wetOn.id) == Catch::Approx (1.0f));
    CHECK (value (param::tone.id) == Catch::Approx (100.0f));          // open
    CHECK (value (param::levelBalance.id) == Catch::Approx (50.0f));   // even
    CHECK (value (param::directLoop.id) == Catch::Approx (0.0f));      // none: a routed loop is 100% wet
    CHECK (value (param::trails.id) == Catch::Approx (0.0f));
    CHECK (value (param::dryKill.id) == Catch::Approx (0.0f));
    CHECK (value (param::loopHalf.id) == Catch::Approx (0.0f));        // full
}

TEST_CASE ("Routing only applies while the loop plays: with the loop off the wet hears the input", "[behaviour][routing]")
{
    // Pedal p. 8 and p. 40: the routing toggle only has an effect when both channels are on.
    const auto input = phrase (2.0);
    const auto renderWith = [&] (float routing) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::routing.id, routing);
        processor.prepareToPlay (sampleRate, 64);
        return render (processor, input).left;
    };
    const auto inputRouting = renderWith (0.0f);
    CHECK (power (inputRouting) > 1.0e-4);
    CHECK (differenceDb (inputRouting, renderWith (1.0f)) < -100.0);   // Both
    CHECK (differenceDb (inputRouting, renderWith (2.0f)) < -100.0);   // Loop
}

TEST_CASE ("The bypassed looper captures the wet channel, so reverb is baked into the loop", "[behaviour][loop][routing]")
{
    // Pedal p. 41: while always-listening, the looper records the Wet Channel whatever the
    // routing. A short note through a long reverb, then Loop on over silence: the loop must
    // hold the tail, which the dry note alone does not have.
    const auto loopPower = [] (float mix) {
        PluginProcessor processor;
        set (processor, param::mix.id, mix);
        set (processor, param::wetTime.id, 90.0f);
        set (processor, param::wetModify.id, 100.0f);
        set (processor, param::loopLength.id, 50.0f);
        processor.prepareToPlay (sampleRate, 64);
        auto note = phrase (0.3);
        render (processor, join (note, silence (1.2)));   // the note is long gone; only the tail rings
        set (processor, param::loopOn.id, 1.0f);
        return power (render (processor, silence (1.0)).left, 12000, 48000);
    };
    // Mix 0 is dry only at the output, but the capture still has the reverb in it, so the
    // loop (heard at the output only through the effect side) is judged at Mix 100.
    CHECK (db (loopPower (100.0f)) > -50.0);
}

TEST_CASE ("A loop routed into the wet is heard only through it (100% wet)", "[behaviour][loop][routing]")
{
    // Pedal p. 41: loops routed through the Wet Channel replace their dry version. With the
    // wet frozen while empty it takes no input, so a routed loop is silent and an Input-routed
    // loop is heard directly.
    const auto loopPower = [] (float routing) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::wetFreeze.id, 1.0f);
        set (processor, param::routing.id, routing);
        set (processor, param::loopLength.id, 50.0f);
        processor.prepareToPlay (sampleRate, 64);
        render (processor, phrase (2.0));
        set (processor, param::loopOn.id, 1.0f);
        return power (render (processor, silence (1.0)).left, 12000, 48000);
    };
    CHECK (db (loopPower (0.0f)) > -40.0);    // Input: the clean loop is heard
    CHECK (loopPower (1.0f) < 1.0e-9);        // Both: only through the (frozen, empty) wet
    CHECK (loopPower (2.0f) < 1.0e-9);        // Loop: the same
}

// ---- Loop and Freeze together --------------------------------------------------------

TEST_CASE ("The loop plays with Freeze on, in every wet mode, as it does with Freeze off", "[behaviour][loop][freeze]")
{
    // Input routing, where the clean loop is heard directly. Routed loops are 100% wet, so
    // with Freeze they are heard only through the frozen wet (tested above).
    const int routing = 0;
    for (int mode = 0; mode < 3; ++mode)
            for (int freezeBeforeLoop = 0; freezeBeforeLoop < 2; ++freezeBeforeLoop)
            {
                CAPTURE (mode, routing, freezeBeforeLoop);
                auto loopPower = [&] (bool freeze)
                {
                    PluginProcessor processor;
                    set (processor, param::mix.id, 100.0f);
                    set (processor, param::wetMode.id, static_cast<float> (mode));
                    set (processor, param::routing.id, static_cast<float> (routing));
                    set (processor, param::loopLength.id, 50.0f);
                    processor.prepareToPlay (sampleRate, 64);
                    std::vector<float> tone (static_cast<std::size_t> (2.0 * sampleRate));
                    for (std::size_t i = 0; i < tone.size(); ++i)
                        tone[i] = 0.5f * std::sin (static_cast<float> (i) * 0.07f);
                    if (freeze && freezeBeforeLoop == 0)
                        set (processor, param::wetFreeze.id, 1.0f);
                    render (processor, tone);
                    if (freeze && freezeBeforeLoop == 1)
                        set (processor, param::wetFreeze.id, 1.0f);
                    set (processor, param::loopOn.id, 1.0f);
                    const auto output = render (processor, silence (1.0));
                    return power (output.left, 12000, 48000);
                };
                const auto free = loopPower (false);
                const auto frozen = loopPower (true);
                CAPTURE (db (free), db (frozen));
                // Frozen, the wet takes no new input, so the loop loses the reverb or echo it
                // would otherwise feed, but the loop itself must still play at full level.
                CHECK (db (frozen / power (std::vector<float> (static_cast<std::size_t> (48000), 0.5f))) > -9.0);
                // Unfrozen, the capture also holds the wet's echo of the tone (pedal p. 41), so
                // the free loop can be a little louder than the frozen one.
                CHECK (db (frozen / free) > -7.0);
            }
}

#if TIMELOOPER_TUNING
TEST_CASE ("Every reverb in the slot is heard, with every type", "[behaviour][reverb-heard]")
{
    for (int algorithm = 0; algorithm < static_cast<int> (timelooper::ReverbSlot::count); ++algorithm)
        for (int type = 0; type < static_cast<int> (timelooper::reverbtype::count); ++type)
        {
            const auto out = standardScenario ([&] (PluginProcessor& p) {
                                 set (p, param::tuneReverb.id, static_cast<float> (algorithm));
                                 set (p, param::tuneReverbType.id, static_cast<float> (type));
                             }).left;
            const auto pedal = standardScenario ([] (PluginProcessor&) {}).left;
            INFO (timelooper::ReverbSlot::names[static_cast<std::size_t> (algorithm)] << " " << timelooper::reverbtype::names[static_cast<std::size_t> (type)]
                                                                                     << ": power " << power (out) << " (8-line Pedal " << power (pedal) << ")");
            CHECK (power (out) > 0.1 * power (pedal));
        }
}
#endif
