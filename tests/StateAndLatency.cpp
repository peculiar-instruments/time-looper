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
