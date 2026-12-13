#include "capsules/time-looper/TimeLooperCapsule.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <bit>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <random>

namespace
{
bool isFinite (float value)
{
    // Inspect the exponent so the check still works with fast-math flags.
    return (std::bit_cast<std::uint32_t> (value) & 0x7f800000u) != 0x7f800000u;
}

juce::RangedAudioParameter& parameter (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}

void set (PluginProcessor& processor, const char* id, float value)
{
    auto& p = parameter (processor, id);
    p.setValueNotifyingHost (p.convertTo0to1 (value));
}

// Renders `input` (mono, copied to both sides) through the processor in blocks.
std::vector<float> render (PluginProcessor& processor, const std::vector<float>& input, int blockSize = 64)
{
    std::vector<float> output (input.size());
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
            output[static_cast<std::size_t> (start + i)] = audio.getSample (0, i);
    }
    return output;
}

std::size_t firstPeakAfter (const std::vector<float>& signal, std::size_t from, float threshold)
{
    for (auto i = from; i < signal.size(); ++i)
        if (std::abs (signal[i]) > threshold)
            return i;
    return signal.size();
}

// Delay mode, fully wet, no feedback: returns the host sample where the echo of an impulse lands.
std::size_t echoPosition (int clockStep, double sampleRate)
{
    PluginProcessor processor;
    set (processor, timelooper::param::wetMode.id, 1.0f);
    set (processor, timelooper::param::wetTime.id, 50.0f);
    set (processor, timelooper::param::wetModify.id, 0.0f);
    set (processor, timelooper::param::mix.id, 100.0f);
    set (processor, timelooper::param::clock.id, static_cast<float> (clockStep));
    processor.prepareToPlay (sampleRate, 64);

    std::vector<float> input (static_cast<std::size_t> (sampleRate), 0.0f);
    // A short pulse, not a single-sample impulse: below the host rate the input is
    // sampled-and-held once per tick, so a one-sample click can fall between ticks.
    std::fill (input.begin(), input.begin() + 8, 1.0f);
    return firstPeakAfter (render (processor, input), 8, 0.25f);
}
}

TEST_CASE ("Zero added latency: an impulse comes out on sample 0", "[prototype][latency]")
{
    for (const auto mode : { 0.0f, 1.0f, 2.0f })
        for (const auto step : { 0.0f, 5.0f, 10.0f })
            for (const auto loop : { 0.0f, 1.0f })
                for (const auto loopMode : { 0.0f, 1.0f, 2.0f })
            {
                CAPTURE (mode, step, loop, loopMode);
                PluginProcessor processor;
                set (processor, timelooper::param::wetMode.id, mode);
                set (processor, timelooper::param::loopMode.id, loopMode);
                set (processor, timelooper::param::clock.id, step);
                set (processor, timelooper::param::loopOn.id, loop);
                set (processor, timelooper::param::mix.id, 50.0f);   // dry at unity
                processor.prepareToPlay (48000.0, 64);
                CHECK (processor.getLatencySamples() == 0);

                // Half scale: below the output safety clip's knee, so the dry passes untouched.
                std::vector<float> input (256, 0.0f);
                input[0] = 0.5f;
                const auto output = render (processor, input);
                CHECK (output[0] == Catch::Approx (0.5f).margin (1.0e-6));
            }
}

TEST_CASE ("Every parameter survives save and reload", "[prototype][state]")
{
    PluginProcessor original;
    std::vector<std::pair<juce::String, float>> expected;
    for (auto* p : original.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        REQUIRE (ranged != nullptr);
        // A value that is not the default and lands on a step for stepped parameters.
        const auto value = ranged->getDefaultValue() > 0.5f ? 0.0f : 1.0f;
        ranged->setValueNotifyingHost (value);
        expected.emplace_back (ranged->getParameterID(), ranged->getValue());
        CHECK (ranged->getValue() != Catch::Approx (ranged->getDefaultValue()));
    }

    juce::MemoryBlock state;
    original.getStateInformation (state);
    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    for (const auto& [id, value] : expected)
    {
        CAPTURE (id);
        CHECK (parameter (restored, id.toRawUTF8()).getValue() == Catch::Approx (value));
    }
}

TEST_CASE ("Delay time is counted in Clock ticks", "[prototype][clock]")
{
    // 50% Time = 64 + 0.25 * (48000 - 64) ticks.
    const auto ticks = 64.0 + 0.25 * (48000.0 - 64.0);
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        CAPTURE (rate);
        const auto top = echoPosition (10, rate);
        CHECK (static_cast<double> (top) == Catch::Approx (ticks * rate / timelooper::clockStepHz (10)).margin (4.0));

        // Two Clock steps down is an octave: everything takes twice as long.
        const auto octaveDown = echoPosition (8, rate);
        CHECK (static_cast<double> (octaveDown) == Catch::Approx (2.0 * static_cast<double> (top)).margin (8.0));
    }
}

TEST_CASE ("The loop replays what just happened", "[prototype][loop]")
{
    PluginProcessor processor;
    set (processor, timelooper::param::wetMode.id, 1.0f);    // delay
    set (processor, timelooper::param::wetTime.id, 0.0f);    // shortest
    set (processor, timelooper::param::wetModify.id, 0.0f);  // no feedback: the wet dies out at once
    set (processor, timelooper::param::mix.id, 100.0f);
    set (processor, timelooper::param::loopLength.id, 30.0f);
    processor.prepareToPlay (48000.0, 64);

    std::vector<float> tone (24000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.5f * std::sin (static_cast<float> (i) * 0.13f);
    render (processor, tone);

    const std::vector<float> silence (48000, 0.0f);
    set (processor, timelooper::param::loopOn.id, 1.0f);
    const auto looped = render (processor, silence);
    auto peak = 0.0f;
    for (auto i = looped.size() / 2; i < looped.size(); ++i)
        peak = std::max (peak, std::abs (looped[i]));
    CHECK (peak > 0.3f);

    set (processor, timelooper::param::loopOn.id, 0.0f);
    const auto stopped = render (processor, silence);
    for (auto i = stopped.size() / 2; i < stopped.size(); ++i)
        REQUIRE (std::abs (stopped[i]) < 1.0e-6f);
}

TEST_CASE ("Output stays finite and bounded under random settings", "[prototype][stress]")
{
    PluginProcessor processor;
    std::mt19937 random (1234);
    std::uniform_real_distribution<float> unit (0.0f, 1.0f);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
    processor.prepareToPlay (44100.0, 64);

    juce::AudioBuffer<float> audio (2, 64);
    juce::MidiBuffer midi;
    for (int block = 0; block < 44100 * 10 / 64; ++block)
    {
        if (block % 200 == 0)
            for (auto* p : processor.getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() != params::outputGain.id)
                    ranged->setValueNotifyingHost (unit (random));

        for (int i = 0; i < 64; ++i)
        {
            audio.setSample (0, i, noise (random));
            audio.setSample (1, i, noise (random));
        }
        processor.processBlock (audio, midi);
        for (int channel = 0; channel < 2; ++channel)
            for (int i = 0; i < 64; ++i)
            {
                const auto sample = audio.getSample (channel, i);
                REQUIRE (isFinite (sample));
                REQUIRE (std::abs (sample) <= 1.0f);   // never over 0 dBFS (spec rules 8 and 12)
            }
    }
}

TEST_CASE ("Switching wet mode never brings back an old tail", "[prototype][mode]")
{
    PluginProcessor processor;
    set (processor, timelooper::param::mix.id, 100.0f);
    set (processor, timelooper::param::wetTime.id, 80.0f);
    processor.prepareToPlay (48000.0, 64);

    // Build up a reverb tail and freeze it.
    std::vector<float> noise (24000);
    std::mt19937 random (7);
    std::uniform_real_distribution<float> unit (-0.5f, 0.5f);
    for (auto& sample : noise)
        sample = unit (random);
    render (processor, noise);
    set (processor, timelooper::param::wetFreeze.id, 1.0f);
    render (processor, std::vector<float> (4800, 0.0f));

    // Switch to Delay, then unfreeze and come back to Reverb with silence in.
    const std::vector<float> silence (24000, 0.0f);
    set (processor, timelooper::param::wetMode.id, 1.0f);
    render (processor, silence);
    set (processor, timelooper::param::wetFreeze.id, 0.0f);
    set (processor, timelooper::param::wetMode.id, 0.0f);
    const auto back = render (processor, silence);
    for (const auto sample : back)
        REQUIRE (std::abs (sample) < 1.0e-6f);
}

TEST_CASE ("Flicking wet mode straight back still never brings back an old tail", "[prototype][mode]")
{
    // Back before the old tail is cleared: the switch waits for the chunked clear rather
    // than finishing it in one tick (a CPU spike in one audio callback).
    for (const auto awaySamples : { 480, 960, 2400 })
    {
        CAPTURE (awaySamples);
        PluginProcessor processor;
        set (processor, timelooper::param::mix.id, 100.0f);
        set (processor, timelooper::param::wetTime.id, 80.0f);
        processor.prepareToPlay (48000.0, 64);
        std::vector<float> noise (24000);
        std::mt19937 random (7);
        std::uniform_real_distribution<float> unit (-0.5f, 0.5f);
        for (auto& sample : noise)
            sample = unit (random);
        render (processor, noise);
        set (processor, timelooper::param::wetFreeze.id, 1.0f);
        render (processor, std::vector<float> (4800, 0.0f));

        set (processor, timelooper::param::wetMode.id, 1.0f);   // Delay, then straight back
        render (processor, std::vector<float> (static_cast<std::size_t> (awaySamples), 0.0f));
        set (processor, timelooper::param::wetFreeze.id, 0.0f);
        set (processor, timelooper::param::wetMode.id, 0.0f);
        render (processor, std::vector<float> (4800, 0.0f));   // the fade out of the frozen reverb
        const auto back = render (processor, std::vector<float> (24000, 0.0f));
        auto peak = 0.0f;
        for (const auto sample : back)
            peak = std::max (peak, std::abs (sample));
        CHECK (peak < 1.0e-6f);
    }
}

TEST_CASE ("A project saved with Loop on loops again after reload", "[prototype][loop][state]")
{
    PluginProcessor original;
    set (original, timelooper::param::loopOn.id, 1.0f);
    juce::MemoryBlock state;
    original.getStateInformation (state);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    set (restored, timelooper::param::mix.id, 100.0f);
    set (restored, timelooper::param::wetMode.id, 1.0f);     // delay
    set (restored, timelooper::param::wetTime.id, 0.0f);
    set (restored, timelooper::param::wetModify.id, 0.0f);   // wet dies at once
    set (restored, timelooper::param::loopLength.id, 30.0f);
    restored.prepareToPlay (48000.0, 64);

    std::vector<float> tone (48000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.5f * std::sin (static_cast<float> (i) * 0.13f);
    render (restored, tone);

    const auto after = render (restored, std::vector<float> (24000, 0.0f));
    auto peak = 0.0f;
    for (const auto sample : after)
        peak = std::max (peak, std::abs (sample));
    CHECK (peak > 0.3f);
}

TEST_CASE ("Changing routing crossfades instead of clicking", "[prototype][routing]")
{
    PluginProcessor processor;
    set (processor, timelooper::param::mix.id, 100.0f);
    set (processor, timelooper::param::wetMode.id, 1.0f);    // delay, shortest, no feedback
    set (processor, timelooper::param::wetTime.id, 0.0f);
    set (processor, timelooper::param::wetModify.id, 0.0f);
    processor.prepareToPlay (48000.0, 64);

    // Routing only applies while the loop plays, so play a loop of silence first.
    render (processor, std::vector<float> (24000, 0.0f));
    set (processor, timelooper::param::loopOn.id, 1.0f);
    const std::vector<float> steady (9600, 0.5f);
    render (processor, steady);
    set (processor, timelooper::param::routing.id, 2.0f);    // Loop: wet now fed by the (silent) loop
    auto output = render (processor, steady);

    auto largestStep = 0.0f;
    for (std::size_t i = 1; i < output.size(); ++i)
        largestStep = std::max (largestStep, std::abs (output[i] - output[i - 1]));
    CHECK (output.front() > 0.4f);
    CHECK (std::abs (output.back()) < 1.0e-6f);
    CHECK (largestStep < 0.01f);
}

namespace
{
struct WetLevel
{
    double gainDb;
    float peak;
};

// Renders noise at 100% Mix and reports output level against input level (second half) and peak.
WetLevel measureWet (float wetMode, float time, float modify, float noiseAmplitude, bool gaussian)
{
    PluginProcessor processor;
    set (processor, timelooper::param::mix.id, 100.0f);
    set (processor, timelooper::param::wetMode.id, wetMode);
    set (processor, timelooper::param::wetTime.id, time);
    set (processor, timelooper::param::wetModify.id, modify);
    processor.prepareToPlay (48000.0, 64);

    std::vector<float> noise (48000 * 4);
    std::mt19937 random (11);
    std::uniform_real_distribution<float> uniform (-1.0f, 1.0f);
    std::normal_distribution<float> normal (0.0f, 1.0f);
    for (auto& sample : noise)
        sample = std::clamp (noiseAmplitude * (gaussian ? normal (random) : uniform (random)), -1.0f, 1.0f);
    const auto output = render (processor, noise);

    double inPower = 0.0, outPower = 0.0;
    auto peak = 0.0f;
    for (std::size_t i = 0; i < output.size(); ++i)
        peak = std::max (peak, std::abs (output[i]));
    for (auto i = output.size() / 2; i < output.size(); ++i)
    {
        inPower += static_cast<double> (noise[i]) * noise[i];
        outPower += static_cast<double> (output[i]) * output[i];
    }
    return { 10.0 * std::log10 (outPower / inPower), peak };
}
}

TEST_CASE ("100% wet is about as loud as the dry, and never over 0 dBFS", "[prototype][reverb][level]")
{
    for (const auto mode : { 0.0f, 1.0f, 2.0f })
        for (const auto time : { 0.0f, 50.0f, 100.0f })
            for (const auto modify : { 0.0f, 50.0f, 100.0f })
            {
                CAPTURE (mode, time, modify);

                // Musical level (about -18 dBFS RMS): matched loudness. Delay at max Modify
                // is infinite feedback and builds up by design, so it is only bounded.
                const auto musical = measureWet (mode, time, modify, 0.125f, true);
                CAPTURE (musical.gainDb);
                if (mode == 0.0f || modify <= 50.0f)
                {
                    CHECK (musical.gainDb >= -4.0);
                    CHECK (musical.gainDb <= 4.0);
                }

                // Full-scale noise: peaks stay under 0 dBFS.
                const auto loud = measureWet (mode, time, modify, 1.0f, false);
                CHECK (loud.peak <= 1.0f);
            }
}

TEST_CASE ("Unknown parameters in a saved state are skipped, not fatal", "[prototype][state]")
{
    PluginProcessor original;
    set (original, timelooper::param::wetTime.id, 25.0f);
    juce::MemoryBlock state;
    original.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    auto* extra = xml->createNewChildElement ("PARAM");
    extra->setAttribute ("id", "from_a_newer_build");
    extra->setAttribute ("value", "3");
    juce::AudioProcessor::copyXmlToBinary (*xml, state);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto& time = parameter (restored, timelooper::param::wetTime.id);
    CHECK (time.convertFrom0to1 (time.getValue()) == Catch::Approx (25.0f));
}

namespace
{
// A noise burst then silence, through the whole processor at 100% Mix.
std::vector<float> burstResponse (const std::function<void (PluginProcessor&)>& configure)
{
    PluginProcessor processor;
    set (processor, timelooper::param::mix.id, 100.0f);
    configure (processor);
    processor.prepareToPlay (48000.0, 64);

    std::vector<float> input (48000 * 3, 0.0f);
    std::mt19937 random (5);
    std::normal_distribution<float> normal (0.0f, 0.125f);
    for (std::size_t i = 0; i < 4000; ++i)
        input[i] = normal (random);
    return render (processor, input);
}

// How different two renders are, in dB relative to the first one's power (0 dB = unrelated or silent).
double differenceDb (const std::vector<float>& a, const std::vector<float>& b)
{
    double error = 0.0, power = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        error += static_cast<double> (a[i] - b[i]) * (a[i] - b[i]);
        power += static_cast<double> (a[i]) * a[i];
    }
    return 10.0 * std::log10 (error / power + 1.0e-12);
}
}

TEST_CASE ("Every wet knob audibly changes the wet sound, in every mode", "[prototype][knobs]")
{
    struct Knob
    {
        const char* id;
        float low;
        float high;
    };
    const std::array<Knob, 3> knobs {
        Knob { timelooper::param::wetTime.id, 10.0f, 90.0f },
        Knob { timelooper::param::wetModify.id, 10.0f, 90.0f },
        Knob { timelooper::param::clock.id, 4.0f, 10.0f },
    };

    for (const auto mode : { 0.0f, 1.0f, 2.0f })
        for (const auto& knob : knobs)
        {
            CAPTURE (mode, knob.id);
            const auto setup = [&] (float value) {
                return [=] (PluginProcessor& processor) {
                    set (processor, timelooper::param::wetMode.id, mode);
                    set (processor, knob.id, value);
                };
            };
            const auto low = burstResponse (setup (knob.low));
            const auto high = burstResponse (setup (knob.high));

            // Not silent, and clearly different (error within 6 dB of the signal itself).
            auto peak = 0.0f;
            for (const auto sample : low)
                peak = std::max (peak, std::abs (sample));
            CHECK (peak > 0.01f);
            CHECK (differenceDb (low, high) > -6.0);
        }
}

TEST_CASE ("Wet switches change the sound: mode, routing, freeze", "[prototype][knobs]")
{
    const auto reverb = burstResponse ([] (PluginProcessor& p) { set (p, timelooper::param::wetMode.id, 0.0f); });
    const auto delay = burstResponse ([] (PluginProcessor& p) { set (p, timelooper::param::wetMode.id, 1.0f); });
    CHECK (differenceDb (reverb, delay) > -6.0);
    const auto slip = burstResponse ([] (PluginProcessor& p) { set (p, timelooper::param::wetMode.id, 2.0f); });
    CHECK (differenceDb (reverb, slip) > -6.0);
    CHECK (differenceDb (delay, slip) > -6.0);

    // Routing "Loop" with the loop off: routing only applies while both channels are on, so
    // the wet still hears the burst, exactly as with Input.
    const auto fromLoop = burstResponse ([] (PluginProcessor& p) { set (p, timelooper::param::routing.id, 2.0f); });
    CHECK (differenceDb (reverb, fromLoop) < -100.0);
}
