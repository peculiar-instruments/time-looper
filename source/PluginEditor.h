#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "WebParameterSync.h"

class PluginProcessor;

class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor (PluginProcessor&);
    void resized() override;

private:
    std::vector<std::unique_ptr<juce::WebSliderRelay>> relays;
    std::vector<std::unique_ptr<juce::WebToggleButtonRelay>> toggleRelays;
    std::unique_ptr<juce::WebBrowserComponent> browser;
    // Parameter values to the page, a frame at a time (WebParameterSync.h). Declared after
    // the browser and relays, so it goes first.
    std::unique_ptr<WebParameterSync> sync;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};
