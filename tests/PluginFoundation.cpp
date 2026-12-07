#include "dsp/OutputGain.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <bit>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>

namespace
{
using Catch::Approx;

constexpr std::array sampleRates { 44100.0, 48000.0, 96000.0 };
constexpr std::array blockSizes { 1, 37, 64, 512, 2048 };

bool isFinite (float value)
{
    // Inspect the exponent so the check still works with the template's Release fast-math flags.
    return (std::bit_cast<std::uint32_t> (value) & 0x7f800000u) != 0x7f800000u;
}

std::vector<float> renderGain (double sampleRate, int blockSize, float startDb, float targetDb)
{
    dsp::OutputGain gain;
    gain.prepare (sampleRate, startDb);

    std::vector<float> left (2400, 0.75f);
    std::vector<float> right (left.size(), -0.5f);
    const auto total = static_cast<int> (left.size());
    for (int i = 0; i < total; i += blockSize)
    {
        const auto count = std::min (blockSize, total - i);
        gain.process (left.data() + i, right.data() + i, left.data() + i, right.data() + i, count, targetDb);
    }

    for (std::size_t i = 0; i < left.size(); ++i)
    {
        REQUIRE (isFinite (left[i]));
        REQUIRE (isFinite (right[i]));
        REQUIRE (left[i] == Approx (right[i] * -1.5f));
    }
    return left;
}

juce::RangedAudioParameter& getOutputGainParameter (PluginProcessor& processor)
{
    REQUIRE (processor.getParameters().size() == 1);
    auto* gain = dynamic_cast<juce::RangedAudioParameter*> (processor.getParameters()[0]);
    REQUIRE (gain != nullptr);
    REQUIRE (gain->getParameterID() == params::outputGain.id);
    return *gain;
}
}

TEST_CASE ("Output gain is finite and sample-based at supported rates and block sizes", "[gain]")
{
    for (const auto rate : sampleRates)
    {
        const auto rampSamples = static_cast<std::size_t> (std::lround (rate * 0.020));
        const auto target = 0.75f * 0.5f;
        const auto halfGainDb = 20.0f * std::log10 (0.5f);
        const auto reference = renderGain (rate, 1, params::outputGain.defaultValue, halfGainDb);

        for (const auto blockSize : blockSizes)
        {
            CAPTURE (rate, blockSize);
            const auto unity = renderGain (rate, blockSize, params::outputGain.defaultValue, params::outputGain.defaultValue);
            REQUIRE (unity == std::vector<float> (unity.size(), 0.75f));

            const auto minimum = renderGain (rate, blockSize, params::outputGain.minimum, params::outputGain.minimum);
            REQUIRE (minimum.back() == Approx (0.75f * std::pow (10.0f, params::outputGain.minimum / 20.0f)));

            const auto maximum = renderGain (rate, blockSize, params::outputGain.maximum, params::outputGain.maximum);
            REQUIRE (maximum.back() == 0.75f);

            const auto ramp = renderGain (rate, blockSize, params::outputGain.defaultValue, halfGainDb);
            REQUIRE (ramp == reference);
            REQUIRE (ramp.front() < 0.75f);
            REQUIRE (ramp[rampSamples / 2 - 1] == Approx (0.5625f).margin (0.00005f));
            REQUIRE (ramp[rampSamples - 2] > target);
            REQUIRE (ramp[rampSamples - 1] == Approx (target));
            REQUIRE (ramp.back() == Approx (target));
        }
    }
}

TEST_CASE ("The processor passes stereo through and duplicates mono", "[buses]")
{
    PluginProcessor processor;
    juce::MidiBuffer midi;
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();

    SECTION ("stereo input")
    {
        REQUIRE (processor.getMainBusNumInputChannels() == 2);
    }

    SECTION ("mono input")
    {
        REQUIRE (processor.setBusesLayout ({ { mono }, { stereo } }));
    }

    REQUIRE_FALSE (processor.isBusesLayoutSupported ({ { stereo }, { mono } }));
    processor.prepareToPlay (48000.0, 37);
    juce::AudioBuffer<float> audio (2, 37);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        audio.setSample (0, i, 0.25f);
        audio.setSample (1, i, -0.5f);
    }

    processor.processBlock (audio, midi);
    const auto expectedRight = processor.getMainBusNumInputChannels() == 1 ? 0.25f : -0.5f;
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        CHECK (audio.getSample (0, i) == Approx (0.25f));
        CHECK (audio.getSample (1, i) == Approx (expectedRight));
    }
}

TEST_CASE ("Automatable output gain roundtrips in versioned processor state", "[state]")
{
    PluginProcessor original;
    auto& parameter = getOutputGainParameter (original);
    CHECK (parameter.isAutomatable());
    CHECK (parameter.convertFrom0to1 (parameter.getDefaultValue()) == Approx (params::outputGain.defaultValue));

    const auto halfGainDb = 20.0f * std::log10 (0.5f);
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (halfGainDb));

    juce::MemoryBlock state;
    original.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("schemaVersion") == 1);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    auto& restoredParameter = getOutputGainParameter (restored);
    CHECK (restoredParameter.getValue() == Approx (parameter.getValue()));

    restored.prepareToPlay (48000.0, 1);
    juce::AudioBuffer<float> audio (2, 1);
    juce::MidiBuffer midi;
    audio.setSample (0, 0, 0.5f);
    audio.setSample (1, 0, -0.5f);
    restored.processBlock (audio, midi);
    CHECK (audio.getSample (0, 0) == Approx (0.25f));
    CHECK (audio.getSample (1, 0) == Approx (-0.25f));

    xml->setAttribute ("schemaVersion", 99);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    restoredParameter.setValueNotifyingHost (restoredParameter.getDefaultValue());
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restoredParameter.getValue() == Approx (restoredParameter.getDefaultValue()));
}
