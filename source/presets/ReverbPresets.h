#pragma once

#include <functional>
#include <juce_core/juce_core.h>

// Reverb presets for the listening build (issue #34): the reverb, its type and the seven
// voicing knobs, saved as small JSON files in a folder on this computer. The plugin reads
// and writes them itself, so every host (Logic, Ableton, AU or VST3) shares the same ones,
// and a file can be sent to someone else or committed to the repo.
//
// Everything is stored by name ("8-line", "Hall"), never by position, so presets keep
// working when reverbs or types are added or reordered. A preset can be loaded whole, or
// onto the current reverb (type and knobs only) to hear the same voicing on another one.
//
// Message thread only (file access).
class ReverbPresets
{
public:
    // How presets read and set the plugin's parameters, in their own units (knobs 0..100,
    // pickers by step index). The plugin sets them as host gestures, so undo and automation
    // see a preset load.
    struct Access
    {
        std::function<float (const char* id)> get;
        std::function<void (const char* id, float value)> set;
    };

    struct Result
    {
        bool ok = false;
        juce::String message;
    };

    // Delete moves a preset to the Trash (useTrash), so a slip can be undone; tests turn
    // that off.
    explicit ReverbPresets (juce::File folder = defaultFolder(), bool useTrash = true);

    // ~/Library/Application Support/Peculiar Instruments/Time Looper/Reverb Presets on a Mac,
    // the same under AppData on Windows.
    static juce::File defaultFolder();
    const juce::File& folder() const noexcept { return directory; }

    // [{ name, reverb, type }], sorted by name.
    juce::var list() const;
    Result save (const juce::String& name, const Access& access) const;
    Result load (const juce::String& name, bool withReverb, const Access& access) const;
    Result remove (const juce::String& name) const;

    // The file a preset of this name lives in.
    juce::File fileFor (const juce::String& name) const;

private:
    juce::File directory;
    bool trash = true;
};
