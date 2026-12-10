// Reverb presets (listening build, issue #34): saved as files, loaded whole or onto the
// current reverb, stored by name so they survive reverbs and types being added.

#include "capsules/time-looper/Parameters.h"
#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>

#if TIMELOOPER_TUNING
namespace
{
namespace param = timelooper::param;

float get (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->getParameterID() == id)
            return r->convertFrom0to1 (r->getValue());
    FAIL ("missing parameter " << id);
    return 0.0f;
}

void set (PluginProcessor& processor, const char* id, float value)
{
    for (auto* p : processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p); r != nullptr && r->getParameterID() == id)
            r->setValueNotifyingHost (r->convertTo0to1 (value));
}

// A scratch presets folder, removed afterwards.
struct Folder
{
    juce::File path = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("tl-reverb-presets", "");
    ~Folder() { path.deleteRecursively(); }
};

bool ok (const juce::var& result) { return static_cast<bool> (result["ok"]); }
}

TEST_CASE ("A reverb preset saves the reverb, type and knobs, and loads them back", "[presets]")
{
    Folder folder;
    PluginProcessor processor;
    processor.setReverbPresetFolder (folder.path, false);
    set (processor, param::tuneReverb.id, 1.0f);       // 4-line
    set (processor, param::tuneReverbType.id, 6.0f);   // Shimmer
    set (processor, param::tuneReverbSize.id, 70.0f);
    set (processor, param::tuneReverbDiffusion.id, 20.0f);
    REQUIRE (ok (processor.reverbPresetSave ("Shimmer WIP")));
    REQUIRE (folder.path.getChildFile ("Shimmer WIP.json").existsAsFile());

    // The file says what it holds, by name.
    const auto file = juce::JSON::parse (folder.path.getChildFile ("Shimmer WIP.json"));
    CHECK (file["reverb"].toString() == "4-line");
    CHECK (file["type"].toString() == "Shimmer");
    CHECK (static_cast<double> (file["knobs"]["size"]) == 70.0);

    set (processor, param::tuneReverb.id, 0.0f);
    set (processor, param::tuneReverbType.id, 1.0f);
    set (processor, param::tuneReverbSize.id, 10.0f);
    set (processor, param::tuneReverbDiffusion.id, 90.0f);
    REQUIRE (ok (processor.reverbPresetLoad ("Shimmer WIP", true)));
    CHECK (get (processor, param::tuneReverb.id) == 1.0f);
    CHECK (get (processor, param::tuneReverbType.id) == 6.0f);
    CHECK (std::abs (get (processor, param::tuneReverbSize.id) - 70.0f) < 0.05f);
    CHECK (std::abs (get (processor, param::tuneReverbDiffusion.id) - 20.0f) < 0.05f);

    const auto list = processor.reverbPresetList();
    REQUIRE (list.size() == 1);
    CHECK (list[0]["name"].toString() == "Shimmer WIP");
    CHECK (list[0]["reverb"].toString() == "4-line");
}

TEST_CASE ("Loading a preset onto the current reverb keeps the reverb", "[presets]")
{
    Folder folder;
    PluginProcessor processor;
    processor.setReverbPresetFolder (folder.path, false);
    set (processor, param::tuneReverb.id, 1.0f);
    set (processor, param::tuneReverbType.id, 4.0f);   // Plate
    set (processor, param::tuneReverbDecay.id, 80.0f);
    REQUIRE (ok (processor.reverbPresetSave ("Plate")));

    set (processor, param::tuneReverb.id, 0.0f);       // now on the 8-line
    set (processor, param::tuneReverbType.id, 3.0f);
    set (processor, param::tuneReverbDecay.id, 50.0f);
    REQUIRE (ok (processor.reverbPresetLoad ("Plate", false)));
    CHECK (get (processor, param::tuneReverb.id) == 0.0f);   // still the 8-line
    CHECK (get (processor, param::tuneReverbType.id) == 4.0f);
    CHECK (std::abs (get (processor, param::tuneReverbDecay.id) - 80.0f) < 0.05f);
}

TEST_CASE ("A preset from a build with other reverbs or fewer knobs still loads", "[presets]")
{
    Folder folder;
    PluginProcessor processor;
    processor.setReverbPresetFolder (folder.path, false);
    REQUIRE (folder.path.createDirectory());
    // A reverb this build doesn't have, an older file with only two knobs, an unknown extra.
    folder.path.getChildFile ("Future.json").replaceWithText (R"({ "format": 1, "name": "Future", "reverb": "Freeverb", "type": "Hall",
        "knobs": { "size": 30, "decay": 65, "shine": 12 } })");
    set (processor, param::tuneReverb.id, 1.0f);
    set (processor, param::tuneReverbDiffusion.id, 90.0f);
    const auto result = processor.reverbPresetLoad ("Future", true);
    CHECK (ok (result));
    CHECK (result["message"].toString().contains ("Freeverb"));      // says it kept the reverb
    CHECK (get (processor, param::tuneReverb.id) == 1.0f);
    CHECK (get (processor, param::tuneReverbType.id) == 3.0f);
    CHECK (std::abs (get (processor, param::tuneReverbSize.id) - 30.0f) < 0.05f);
    CHECK (std::abs (get (processor, param::tuneReverbDiffusion.id) - 50.0f) < 0.05f);   // missing: the type's own
}

TEST_CASE ("Preset names: empty refused, odd characters made safe, delete removes it", "[presets]")
{
    Folder folder;
    PluginProcessor processor;
    processor.setReverbPresetFolder (folder.path, false);
    CHECK_FALSE (ok (processor.reverbPresetSave ("   ")));
    REQUIRE (ok (processor.reverbPresetSave ("Hall: v2 / final?")));
    const auto list = processor.reverbPresetList();
    REQUIRE (list.size() == 1);
    CHECK (list[0]["name"].toString() == "Hall: v2 / final?");   // the name as typed
    CHECK (ok (processor.reverbPresetLoad ("Hall: v2 / final?", true)));
    CHECK (ok (processor.reverbPresetDelete ("Hall: v2 / final?")));
    CHECK (processor.reverbPresetList().size() == 0);
    CHECK_FALSE (ok (processor.reverbPresetLoad ("Hall: v2 / final?", true)));
}
#endif
