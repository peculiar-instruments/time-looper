#include "capsules/time-looper/TimeLooperCapsule.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <bit>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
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
    for (const auto mode : { 0.0f, 1.0f })
        for (const auto step : { 0.0f, 5.0f, 10.0f })
            for (const auto loop : { 0.0f, 1.0f })
            {
                CAPTURE (mode, step, loop);
                PluginProcessor processor;
                set (processor, timelooper::param::wetMode.id, mode);
                set (processor, timelooper::param::clock.id, step);
                set (processor, timelooper::param::loopOn.id, loop);
                set (processor, timelooper::param::mix.id, 50.0f);   // dry at unity
                processor.prepareToPlay (48000.0, 64);
                CHECK (processor.getLatencySamples() == 0);

                std::vector<float> input (256, 0.0f);
                input[0] = 1.0f;
                const auto output = render (processor, input);
                CHECK (output[0] == Catch::Approx (1.0f).margin (1.0e-6));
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
                REQUIRE (std::abs (sample) < 8.0f);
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

    const std::vector<float> steady (9600, 0.5f);
    render (processor, steady);
    set (processor, timelooper::param::routing.id, 1.0f);    // wet now fed by the (silent) loop
    auto output = render (processor, steady);

    auto largestStep = 0.0f;
    for (std::size_t i = 1; i < output.size(); ++i)
        largestStep = std::max (largestStep, std::abs (output[i] - output[i - 1]));
    CHECK (output.front() > 0.4f);
    CHECK (std::abs (output.back()) < 1.0e-6f);
    CHECK (largestStep < 0.01f);
}

TEST_CASE ("Reverb leaves headroom on full-scale noise", "[prototype][reverb]")
{
    for (const auto time : { 0.0f, 50.0f, 100.0f })
        for (const auto modify : { 0.0f, 50.0f, 100.0f })
        {
            CAPTURE (time, modify);
            PluginProcessor processor;
            set (processor, timelooper::param::mix.id, 100.0f);
            set (processor, timelooper::param::wetTime.id, time);
            set (processor, timelooper::param::wetModify.id, modify);
            processor.prepareToPlay (48000.0, 64);

            std::vector<float> noise (48000 * 4);
            std::mt19937 random (11);
            std::uniform_real_distribution<float> unit (-1.0f, 1.0f);
            for (auto& sample : noise)
                sample = unit (random);
            const auto output = render (processor, noise);
            auto peakOut = 0.0f;
            for (const auto sample : output)
                peakOut = std::max (peakOut, std::abs (sample));
            CHECK (peakOut < 1.0f);

            double inPower = 0.0, outPower = 0.0;
            for (auto i = output.size() / 2; i < output.size(); ++i)
            {
                inPower += static_cast<double> (noise[i]) * noise[i];
                outPower += static_cast<double> (output[i]) * output[i];
            }
            const auto gainDb = 10.0 * std::log10 (outPower / inPower);
            CAPTURE (gainDb);
            CHECK (gainDb <= -3.0);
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
