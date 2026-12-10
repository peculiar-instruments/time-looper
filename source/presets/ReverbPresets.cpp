#include "ReverbPresets.h"
#include "../capsules/time-looper/Parameters.h"

namespace
{
#if TIMELOOPER_TUNING
constexpr int formatVersion = 1;

namespace param = timelooper::param;

// The knobs, by the key each has in a preset file. (Older files may also have modDepth and
// modRate, from before those knobs were removed: ignored.)
struct Knob
{
    const char* key;
    const params::FloatParameter& parameter;
};
const std::array<Knob, 5> knobs { {
    { "size", param::tuneReverbSize },
    { "decay", param::tuneReverbDecay },
    { "preDelay", param::tuneReverbPreDelay },
    { "damping", param::tuneReverbDamping },
    { "diffusion", param::tuneReverbDiffusion },
} };

juce::String label (const params::SteppedParameter& p, float value)
{
    const auto index = juce::jlimit (0, p.count - 1, juce::roundToInt (value));
    return p.labels[static_cast<std::size_t> (index)];
}

// The step a name is at, or -1 if this build has no such step.
int indexOf (const params::SteppedParameter& p, const juce::String& name)
{
    for (int i = 0; i < p.count; ++i)
        if (name.equalsIgnoreCase (p.labels[static_cast<std::size_t> (i)]))
            return i;
    return -1;
}
#endif

juce::var read (const juce::File& file)
{
    return file.existsAsFile() ? juce::JSON::parse (file) : juce::var();
}
}

ReverbPresets::ReverbPresets (juce::File folder, bool useTrash) : directory (std::move (folder)), trash (useTrash) {}

juce::File ReverbPresets::defaultFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    base = base.getChildFile ("Application Support");
#endif
    return base.getChildFile ("Peculiar Instruments").getChildFile ("Time Looper").getChildFile ("Reverb Presets");
}

juce::File ReverbPresets::fileFor (const juce::String& name) const
{
    return directory.getChildFile (juce::File::createLegalFileName (name.trim()) + ".json");
}

juce::var ReverbPresets::list() const
{
    juce::Array<juce::var> presets;
    for (const auto& file : directory.findChildFiles (juce::File::findFiles, false, "*.json"))
    {
        const auto preset = read (file);
        if (! preset.isObject())
            continue;
        auto* entry = new juce::DynamicObject();
        const auto name = preset["name"].toString();
        entry->setProperty ("name", name.isNotEmpty() ? name : file.getFileNameWithoutExtension());
        entry->setProperty ("reverb", preset["reverb"]);
        entry->setProperty ("type", preset["type"]);
        presets.add (juce::var (entry));
    }
    std::sort (presets.begin(), presets.end(), [] (const juce::var& a, const juce::var& b) {
        return a["name"].toString().compareNatural (b["name"].toString()) < 0;
    });
    return presets;
}

ReverbPresets::Result ReverbPresets::save (const juce::String& name, const Access& access) const
{
#if TIMELOOPER_TUNING
    const auto trimmed = name.trim();
    if (trimmed.isEmpty())
        return { false, "Give the preset a name first" };
    if (! directory.createDirectory())
        return { false, "Can't make the presets folder: " + directory.getFullPathName() };

    auto* preset = new juce::DynamicObject();
    preset->setProperty ("format", formatVersion);
    preset->setProperty ("name", trimmed);
    preset->setProperty ("reverb", label (param::tuneReverb, access.get (param::tuneReverb.id)));
    preset->setProperty ("type", label (param::tuneReverbType, access.get (param::tuneReverbType.id)));
    auto* values = new juce::DynamicObject();
    for (const auto& knob : knobs)
        values->setProperty (knob.key, std::round (access.get (knob.parameter.id) * 10.0f) / 10.0f);
    preset->setProperty ("knobs", juce::var (values));
    preset->setProperty ("saved", juce::Time::getCurrentTime().toISO8601 (true));

    const auto file = fileFor (trimmed);
    const auto existed = file.existsAsFile();
    if (! file.replaceWithText (juce::JSON::toString (juce::var (preset))))
        return { false, "Can't write " + file.getFullPathName() };
    return { true, (existed ? "Updated \"" : "Saved \"") + trimmed + "\"" };
#else
    juce::ignoreUnused (name, access);
    return { false, "Reverb presets are in the listening build only" };
#endif
}

ReverbPresets::Result ReverbPresets::load (const juce::String& name, bool withReverb, const Access& access) const
{
#if TIMELOOPER_TUNING
    const auto preset = read (fileFor (name));
    if (! preset.isObject())
        return { false, "No preset called \"" + name.trim() + "\"" };

    juce::String note;
    if (withReverb)
    {
        const auto reverb = preset["reverb"].toString();
        const auto index = indexOf (param::tuneReverb, reverb);
        if (index >= 0)
            access.set (param::tuneReverb.id, static_cast<float> (index));
        else if (reverb.isNotEmpty())
            note = " (no \"" + reverb + "\" reverb in this build: kept " + label (param::tuneReverb, access.get (param::tuneReverb.id)) + ")";
    }

    const auto type = preset["type"].toString();
    const auto typeIndex = indexOf (param::tuneReverbType, type);
    if (typeIndex >= 0)
        access.set (param::tuneReverbType.id, static_cast<float> (typeIndex));
    else if (type.isNotEmpty())
        note += " (no \"" + type + "\" type in this build: kept " + label (param::tuneReverbType, access.get (param::tuneReverbType.id)) + ")";

    // A knob the file doesn't have (an older preset) goes to the middle: the type's own.
    const auto values = preset["knobs"];
    for (const auto& knob : knobs)
    {
        const auto saved = values[knob.key];
        const auto value = saved.isDouble() || saved.isInt() ? static_cast<float> (static_cast<double> (saved)) : knob.parameter.defaultValue;
        access.set (knob.parameter.id, juce::jlimit (knob.parameter.minimum, knob.parameter.maximum, value));
    }

    const auto shownName = preset["name"].toString().isNotEmpty() ? preset["name"].toString() : name.trim();
    return { true, "Loaded \"" + shownName + "\"" + (withReverb ? juce::String() : juce::String (" onto the current reverb")) + note };
#else
    juce::ignoreUnused (name, withReverb, access);
    return { false, "Reverb presets are in the listening build only" };
#endif
}

ReverbPresets::Result ReverbPresets::remove (const juce::String& name) const
{
    const auto file = fileFor (name);
    if (! file.existsAsFile())
        return { false, "No preset called \"" + name.trim() + "\"" };
    // To the Trash where there is one, so a slip can be undone.
    if (! (trash ? file.moveToTrash() || file.deleteFile() : file.deleteFile()))
        return { false, "Can't delete " + file.getFullPathName() };
    return { true, "Deleted \"" + name.trim() + "\"" };
}
