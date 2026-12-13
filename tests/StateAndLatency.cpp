#include "helpers/test_helpers.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

// docs/DIRECTION.md: zero added latency, and every setting survives save and reload.

TEST_CASE ("Plugin adds no latency", "[latency]")
{
    PluginProcessor plugin;
    plugin.prepareToPlay (48000.0, 64);
    CHECK (plugin.getLatencySamples() == 0);
    plugin.releaseResources();
}

TEST_CASE ("Every parameter survives save and reload", "[state]")
{
    PluginProcessor original;

    // Move every parameter away from its default, to a value that differs per parameter
    const auto& params = original.getParameters();
    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        // On/off switches only take 0 or 1 (a host can't set 0.8 on one), the rest take 0.8 or 0.2
        const auto isSwitch = dynamic_cast<juce::AudioParameterBool*> (p) != nullptr;
        const auto flipped = p->getDefaultValue() < 0.5f;
        p->setValueNotifyingHost (isSwitch ? (flipped ? 1.0f : 0.0f) : (flipped ? 0.8f : 0.2f));
    }

    juce::MemoryBlock state;
    original.getStateInformation (state);

    PluginProcessor restored;
    restored.setStateInformation (state.getData(), static_cast<int> (state.getSize()));

    const auto& restoredParams = restored.getParameters();
    REQUIRE (restoredParams.size() == params.size());

    for (int i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        INFO ("parameter " << p->getName (64).toStdString());
        CHECK_FALSE (p->getValue() == Catch::Approx (p->getDefaultValue()).margin (1e-4));
        CHECK (restoredParams[i]->getValue() == Catch::Approx (p->getValue()).margin (1e-4));
    }
}

// Projects saved before v1.0.0 used prototype IDs (proto_wet_time, proto_tune_rv_size, ...):
// they load with their values and MIDI mappings.
TEST_CASE ("A project saved with the prototype parameter IDs still loads", "[state]")
{
    PluginProcessor saved;
    const auto setTo = [&saved] (const char* id, float normalised) {
        for (auto* p : saved.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (normalised);
    };
    setTo ("wet_time", 0.2f);
    setTo ("loop_on", 1.0f);
    setTo ("fade_floor", 0.3f);
    setTo ("reverb_algo", 1.0f);
    setTo ("reverb_size", 0.8f);
    saved.midiLearn ("wet_time");
    juce::MidiBuffer teach;
    teach.addEvent (juce::MidiMessage::controllerEvent (3, 40, 10), 0);
    juce::AudioBuffer<float> audio (2, 64);
    saved.processBlock (audio, teach);
    saved.applyMidi();

    juce::MemoryBlock block;
    saved.getStateInformation (block);
    auto xml = juce::AudioProcessor::getXmlFromBinary (block.getData(), static_cast<int> (block.getSize()));
    REQUIRE (xml != nullptr);
    // Back to the prototype IDs, as an old project holds them.
    auto old = xml->toString()
                   .replace ("\"reverb_algo\"", "\"proto_tune_reverb\"")
                   .replace ("\"reverb_", "\"proto_tune_rv_")
                   .replace ("\"fade_floor\"", "\"proto_tune_fade_floor\"");
    for (const auto* id : { "wet_time", "loop_on", "mix", "clock" })
        old = old.replace ("\"" + juce::String (id) + "\"", "\"proto_" + juce::String (id) + "\"");
    REQUIRE (old.contains ("\"proto_wet_time\""));
    REQUIRE (old.contains ("\"proto_tune_rv_size\""));
    juce::MemoryBlock oldBlock;
    juce::AudioProcessor::copyXmlToBinary (*juce::parseXML (old), oldBlock);

    PluginProcessor loaded;
    loaded.setStateInformation (oldBlock.getData(), static_cast<int> (oldBlock.getSize()));
    const auto value = [&loaded] (const char* id) {
        for (auto* p : loaded.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
                return ranged->getValue();
        return -1.0f;
    };
    CHECK (value ("wet_time") == Catch::Approx (0.2f).margin (0.01f));
    CHECK (value ("loop_on") == 1.0f);
    CHECK (value ("fade_floor") == Catch::Approx (0.3f).margin (0.02f));
    CHECK (value ("reverb_algo") == 1.0f);
    CHECK (value ("reverb_size") == Catch::Approx (0.8f).margin (0.01f));
    CHECK (loaded.midiState()["mappings"]["wet_time"].size() == 1);
}
