#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "TimeLooperUI.h"

namespace
{
std::optional<juce::WebBrowserComponent::Resource> loadResource (const juce::String& path)
{
    const auto name = path == "/" ? juce::String ("index.html") : path.fromFirstOccurrenceOf ("/", false, false);
    for (int i = 0; i < TimeLooperUI::namedResourceListSize; ++i)
    {
        if (name != TimeLooperUI::originalFilenames[i])
            continue;

        int size = 0;
        const auto* data = reinterpret_cast<const std::byte*> (
            TimeLooperUI::getNamedResource (TimeLooperUI::namedResourceList[i], size));
        const auto* mime = name.endsWith (".html") ? "text/html"
                        : name.endsWith (".css") ? "text/css"
                                                 : "text/javascript";
        return juce::WebBrowserComponent::Resource { { data, data + size }, mime };
    }

    return std::nullopt;
}
}

PluginEditor::PluginEditor (PluginProcessor& owner)
    : AudioProcessorEditor (owner)
{
    auto options = juce::WebBrowserComponent::Options{}
                       .withNativeIntegrationEnabled()
                       .withKeepPageLoadedWhenBrowserIsHidden()
                       .withResourceProvider (loadResource);

    std::vector<juce::RangedAudioParameter*> controls;
    for (auto* parameter : owner.getParameters())
    {
        if (auto* sliderParameter = dynamic_cast<juce::AudioParameterFloat*> (parameter))
        {
            controls.push_back (sliderParameter);
            auto& relay = relays.emplace_back (std::make_unique<juce::WebSliderRelay> (sliderParameter->getParameterID()));
            auto metadata = std::make_unique<juce::DynamicObject>();
            metadata->setProperty ("id", sliderParameter->getParameterID());
            metadata->setProperty ("defaultNormalised", static_cast<double> (parameter->getDefaultValue()));
            options = options.withOptionsFrom (*relay)
                          .withInitialisationData ("rotaryParameters", juce::var (metadata.release()));
        }
    }

    browser = std::make_unique<juce::WebBrowserComponent> (options);
    addAndMakeVisible (*browser);

    for (std::size_t i = 0; i < controls.size(); ++i)
        attachments.push_back (std::make_unique<juce::WebSliderParameterAttachment> (*controls[i], *relays[i], nullptr));

    setSize (360, 280);
    browser->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
}

void PluginEditor::resized()
{
    browser->setBounds (getLocalBounds());
}
