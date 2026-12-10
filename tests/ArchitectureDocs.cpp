#include "capsules/time-looper/Parameters.h"
#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>

// Keeps docs/ARCHITECTURE.md and docs/CONTROLS.md in step with the code.
//
// CONTROLS.md is generated from the plugin itself: every parameter, its range, default and
// what its readout says in real units across the knob. Regenerate it with
//   ./Builds/review/Tests "[.write-controls-doc]"
// (the listening build, so the listening-only controls are in it too).
namespace
{
namespace param = timelooper::param;

const auto docs = std::filesystem::path (__FILE__).parent_path().parent_path() / "docs";

std::string readFile (const std::filesystem::path& path)
{
    std::ifstream file (path, std::ios::binary);
    std::stringstream text;
    text << file.rdbuf();
    return text.str();
}

#if TIMELOOPER_TUNING
// The generator: only the listening build has every control to describe.
juce::RangedAudioParameter& find (PluginProcessor& p, const char* id)
{
    for (auto* parameter : p.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (parameter); ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw;
}

void setTo (PluginProcessor& p, const char* id, float value)
{
    auto& parameter = find (p, id);
    parameter.setValueNotifyingHost (parameter.convertTo0to1 (value));
}

// Knobs whose meaning follows a mode switch get a row per mode.
struct ModeRow
{
    const char* label;
    const char* switchId;
    float switchValue;
};

std::vector<ModeRow> modesFor (const juce::String& id)
{
    if (id == param::wetTime.id || id == param::wetModify.id)
        return { { "Reverb", param::wetMode.id, 0.0f }, { "Delay", param::wetMode.id, 1.0f }, { "Slip", param::wetMode.id, 2.0f } };
    if (id == param::loopLength.id || id == param::loopModify.id)
        return { { "Env", param::loopMode.id, 0.0f }, { "Tape", param::loopMode.id, 1.0f }, { "Stretch", param::loopMode.id, 2.0f } };
    return { { "", nullptr, 0.0f } };
}

// Knobs whose times follow Clock also get a row at the bottom step.
bool followsClock (const juce::String& id)
{
    return id == param::wetTime.id || id == param::loopLength.id || id == param::tone.id
           || (id.startsWith ("proto_tune_rv_") && id != "proto_tune_rv_diffusion");
}

const char* kind (juce::RangedAudioParameter& parameter)
{
    if (dynamic_cast<juce::AudioParameterBool*> (&parameter) != nullptr)
        return "Switch";
    for (const auto* stepped : param::stepped)
        if (parameter.getParameterID() == stepped->id)
            return "Steps";
    return "Knob";
}

// 60, 0.5, -14: no more decimals than the number needs.
juce::String plain (float value)
{
    const auto rounded = std::round (value * 10.0f) / 10.0f;
    return juce::String (rounded, std::abs (rounded - std::round (rounded)) < 0.01f ? 0 : 1);
}

std::string controlsDoc()
{
    PluginProcessor processor;
    std::ostringstream out;
    out << "# Controls reference\n\n"
        << "**Generated from the plugin. Don't edit by hand.** Regenerate after changing a parameter, a range or a readout:\n\n"
        << "```bash\n./Builds/review/Tests \"[.write-controls-doc]\"\n```\n\n"
        << "Where each control acts in the signal path, and what to listen for: [ARCHITECTURE.md](ARCHITECTURE.md).\n\n"
        << "Readouts are what the plugin shows under the knob, at the default settings (Clock at its top step) unless the row says otherwise. "
        << "\"Listening build\" controls are only in the `TIMELOOPER_TUNING` build.\n\n";

    out << "## Every parameter\n\n| Control | Id | Type | Range | Default | Build |\n|---|---|---|---|---|---|\n";
    for (auto* p : processor.getParameters())
    {
        auto& parameter = *dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = parameter.getParameterID();
        const auto type = juce::String (kind (parameter));
        juce::String range;
        if (type == "Switch")
            range = "Off, On";
        else if (type == "Steps")
        {
            juce::StringArray names;
            const auto& r = parameter.getNormalisableRange();
            for (auto v = r.start; v <= r.end + 0.5f; v += 1.0f)
                names.add (parameter.getText (r.convertTo0to1 (v), 32));
            range = names.joinIntoString (", ");
        }
        else
        {
            const auto& r = parameter.getNormalisableRange();
            range = plain (r.start) + " to " + plain (r.end) + " " + parameter.getLabel();
        }
        const auto defaultText = type == "Knob" ? plain (parameter.convertFrom0to1 (parameter.getDefaultValue())) + " " + parameter.getLabel()
                                                : parameter.getText (parameter.getDefaultValue(), 32);
        out << "| " << parameter.getName (64) << " | `" << id << "` | " << type << " | " << range << " | " << defaultText.trim() << " | "
            << (id.startsWith ("proto_tune_") ? "Listening build" : "All") << " |\n";
    }

    out << "\n## Readouts across each knob\n\nThe knob at 0, 25, 50, 75 and 100% of its travel.\n\n"
        << "| Control | Setting | 0% | 25% | 50% | 75% | 100% |\n|---|---|---|---|---|---|---|\n";
    for (auto* p : processor.getParameters())
    {
        auto& parameter = *dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = parameter.getParameterID();
        if (juce::String (kind (parameter)) != "Knob")
            continue;
        const auto before = parameter.getValue();
        // Knobs with no readout of their own show their plain value; skip those.
        if (processor.describeParameter (id).isEmpty())
            continue;
        for (const auto& mode : modesFor (id))
        {
            for (const auto bottomClock : { false, true })
            {
                if (bottomClock && !followsClock (id))
                    continue;
                if (mode.switchId != nullptr)
                    setTo (processor, mode.switchId, mode.switchValue);
                setTo (processor, param::clock.id, bottomClock ? 0.0f : 10.0f);
                juce::String setting = mode.label;
                if (bottomClock)
                    setting += juce::String (setting.isEmpty() ? "" : ", ") + "Clock 2 kHz";
                out << "| " << parameter.getName (64) << " | " << (setting.isEmpty() ? "" : setting) << " |";
                for (const auto at : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
                {
                    parameter.setValueNotifyingHost (at);
                    out << " " << processor.describeParameter (id) << " |";
                }
                out << "\n";
            }
        }
        parameter.setValueNotifyingHost (before);
        setTo (processor, param::wetMode.id, static_cast<float> (param::wetMode.defaultIndex));
        setTo (processor, param::loopMode.id, static_cast<float> (param::loopMode.defaultIndex));
        setTo (processor, param::clock.id, static_cast<float> (param::clock.defaultIndex));
    }
    return out.str();
}
#endif
}

TEST_CASE ("ARCHITECTURE.md mentions every parameter", "[docs]")
{
    const auto text = readFile (docs / "ARCHITECTURE.md");
    REQUIRE (! text.empty());
    PluginProcessor processor;
    for (auto* p : processor.getParameters())
    {
        const auto id = dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID().toStdString();
        CAPTURE (id);
        CHECK (text.find ("`" + id + "`") != std::string::npos);
    }
}

#if TIMELOOPER_TUNING
TEST_CASE ("CONTROLS.md matches the plugin", "[docs]")
{
    const auto expected = controlsDoc();
    const auto actual = readFile (docs / "CONTROLS.md");
    INFO ("docs/CONTROLS.md is out of date. Regenerate it: ./Builds/review/Tests \"[.write-controls-doc]\"");
    CHECK (actual == expected);
}

TEST_CASE ("Write docs/CONTROLS.md from the plugin", "[.write-controls-doc]")
{
    std::ofstream (docs / "CONTROLS.md", std::ios::binary) << controlsDoc();
    SUCCEED ("wrote " << (docs / "CONTROLS.md").string());
}
#endif
