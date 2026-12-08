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
    set (processor, params::wetMode.id, 1.0f);
    set (processor, params::wetTime.id, 50.0f);
    set (processor, params::wetModify.id, 0.0f);
    set (processor, params::mix.id, 100.0f);
    set (processor, params::clock.id, static_cast<float> (clockStep));
    processor.prepareToPlay (sampleRate, 64);

    std::vector<float> input (static_cast<std::size_t> (sampleRate), 0.0f);
    // A short pulse, not a single-sample impulse: below the host rate the input is
    // sampled-and-held once per tick, so a one-sample click can fall between ticks.
    std::fill (input.begin(), input.begin() + 8, 1.0f);
    return firstPeakAfter (render (processor, input), 8, 0.25f);
}
}

TEST_CASE ("Zero added latency in every mode", "[prototype][latency]")
{
    PluginProcessor processor;
    for (const auto mode : { 0.0f, 1.0f })
    {
        set (processor, params::wetMode.id, mode);
        processor.prepareToPlay (48000.0, 64);
        CHECK (processor.getLatencySamples() == 0);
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
    set (processor, params::wetMode.id, 1.0f);    // delay
    set (processor, params::wetTime.id, 0.0f);    // shortest
    set (processor, params::wetModify.id, 0.0f);  // no feedback: the wet dies out at once
    set (processor, params::mix.id, 100.0f);
    set (processor, params::loopLength.id, 30.0f);
    processor.prepareToPlay (48000.0, 64);

    std::vector<float> tone (24000);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = 0.5f * std::sin (static_cast<float> (i) * 0.13f);
    render (processor, tone);

    const std::vector<float> silence (48000, 0.0f);
    set (processor, params::loopOn.id, 1.0f);
    const auto looped = render (processor, silence);
    auto peak = 0.0f;
    for (auto i = looped.size() / 2; i < looped.size(); ++i)
        peak = std::max (peak, std::abs (looped[i]));
    CHECK (peak > 0.3f);

    set (processor, params::loopOn.id, 0.0f);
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
