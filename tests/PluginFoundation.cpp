#include "dsp/OutputGain.h"
#include "params/Params.h"
#include "capsules/time-looper/Parameters.h"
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

juce::RangedAudioParameter& getParameter (PluginProcessor& processor, const char* id)
{
    for (auto* parameter : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}

juce::RangedAudioParameter& getOutputGainParameter (PluginProcessor& processor)
{
    return getParameter (processor, params::outputGain.id);
}

// Mix fully dry: the effect contributes nothing, so these tests see the dry path only.
void setDryOnly (PluginProcessor& processor)
{
    auto& mix = getParameter (processor, timelooper::param::mix.id);
    mix.setValueNotifyingHost (mix.convertTo0to1 (0.0f));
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
    setDryOnly (processor);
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
    auto* savedGain = xml->getChildByAttribute ("id", "output_gain");
    REQUIRE (savedGain != nullptr);
    CHECK (savedGain->getStringAttribute ("id") == "output_gain");

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    setDryOnly (restored);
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

    savedGain->setAttribute ("id", "draft_output_gain");
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    restoredParameter.setValueNotifyingHost (restoredParameter.getDefaultValue());
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restoredParameter.getValue() == Approx (parameter.getValue()));

    xml->setAttribute ("schemaVersion", 99);
    juce::AudioProcessor::copyXmlToBinary (*xml, state);
    restoredParameter.setValueNotifyingHost (restoredParameter.getDefaultValue());
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (restoredParameter.getValue() == Approx (restoredParameter.getDefaultValue()));
}

TEST_CASE ("Bypass preserves dry audio and re-enable ramps to gain changed during bypass", "[buses][gain]")
{
    PluginProcessor processor;
    const auto stereo = juce::AudioChannelSet::stereo();
    bool mono = false;
    SECTION ("stereo input") {}
    SECTION ("mono input")
    {
        mono = true;
        REQUIRE (processor.setBusesLayout ({ { juce::AudioChannelSet::mono() }, { stereo } }));
    }

    auto& gain = getOutputGainParameter (processor);
    gain.setValueNotifyingHost (gain.convertTo0to1 (-20.0f));
    setDryOnly (processor);
    processor.prepareToPlay (48000.0, 960);
    juce::AudioBuffer<float> audio (2, 960);
    juce::MidiBuffer midi;
    const auto resetInput = [&] {
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            audio.setSample (0, i, 0.5f);
            audio.setSample (1, i, -0.25f);
        }
    };

    gain.setValueNotifyingHost (gain.convertTo0to1 (0.0f));
    resetInput();
    processor.processBlockBypassed (audio, midi);
    for (int i = 0; i < audio.getNumSamples(); ++i)
    {
        CHECK (audio.getSample (0, i) == Approx (0.5f));
        CHECK (audio.getSample (1, i) == Approx (mono ? 0.5f : -0.25f));
    }

    resetInput();
    processor.processBlock (audio, midi);
    CHECK (audio.getSample (0, 0) == Approx (0.5f * (0.1f + 0.9f / 960.0f)));
    CHECK (audio.getSample (0, 959) == Approx (0.5f));
    CHECK (audio.getSample (1, 959) == Approx (mono ? 0.5f : -0.25f));
}

TEST_CASE ("A gain ramp retargets from the last rendered sample", "[gain]")
{
    dsp::OutputGain gain;
    gain.prepare (48000.0, 0.0f);
    std::array<float, 960> input;
    std::array<float, 960> left {};
    std::array<float, 960> right {};
    input.fill (1.0f);

    gain.process (input.data(), input.data(), left.data(), right.data(), 480, -20.0f);
    const auto halfway = left[479];
    CHECK (halfway == Approx (0.55f).margin (0.00005f));

    gain.process (input.data(), input.data(), left.data(), right.data(), 960, 0.0f);
    CHECK (left[0] == Approx (halfway + (1.0f - halfway) / 960.0f));
    CHECK (left[958] < 1.0f);
    CHECK (left[959] == Approx (1.0f));
}

TEST_CASE ("Corrupt or non-finite state preserves the active gain", "[state]")
{
    PluginProcessor processor;
    auto& gain = getOutputGainParameter (processor);
    gain.setValueNotifyingHost (gain.convertTo0to1 (-20.0f));
    const auto before = gain.getValue();

    juce::MemoryBlock state;
    processor.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    auto* parameter = xml->getChildByAttribute ("id", params::outputGain.id);
    REQUIRE (parameter != nullptr);

    for (const auto* invalid : { "", "NaN", "inf", "-inf", "1e999", "-10dB", "-61", "1" })
    {
        CAPTURE (invalid);
        parameter->setAttribute ("value", invalid);
        juce::AudioProcessor::copyXmlToBinary (*xml, state);
        processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK (gain.getValue() == Approx (before));
    }

    const std::array<char, 12> corrupt {};
    processor.setStateInformation (corrupt.data(), static_cast<int> (corrupt.size()));
    processor.setStateInformation (nullptr, 12);
    CHECK (gain.getValue() == Approx (before));
}
