#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "TimeLooperUI.h"
#include "capsules/time-looper/Parameters.h"
#include "capsules/time-looper/ReverbSlot.h"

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
        const auto* mime = name.endsWith (".html")  ? "text/html"
                        : name.endsWith (".css")   ? "text/css"
                        : name.endsWith (".png")   ? "image/png"
                        : name.endsWith (".woff2") ? "font/woff2"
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
                       .withResourceProvider (loadResource)
                       // The input meter polls the loudest input sample since it last asked.
                       .withNativeFunction ("inputLevel",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (static_cast<double> (owner.takeInputPeak()));
                                            })
                       .withInitialisationData ("inputMeter", true)
                       // The loop window polls the loop's peaks, playhead and layers (display.js).
                       .withNativeFunction ("loopSnapshot",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                const auto& shown = owner.loopDisplay();
                                                juce::Array<juce::var> peaks;
                                                peaks.ensureStorageAllocated (static_cast<int> (shown.peaks.size()));
                                                for (const auto& peak : shown.peaks)
                                                    peaks.add (static_cast<double> (peak.load (std::memory_order_relaxed)));
                                                auto* frame = new juce::DynamicObject();
                                                frame->setProperty ("peaks", peaks);
                                                frame->setProperty ("position", static_cast<double> (shown.position.load (std::memory_order_relaxed)));
                                                frame->setProperty ("windowStart", static_cast<double> (shown.windowStart.load (std::memory_order_relaxed)));
                                                frame->setProperty ("layers", shown.layers.load (std::memory_order_relaxed));
                                                completion (juce::var (frame));
                                            })
                       .withInitialisationData ("loopDisplay", true)
                       // MIDI learn (midi.js): arm, cancel, forget, and what is mapped where.
                       .withNativeFunction ("midiLearn",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                if (!args.isEmpty())
                                                    owner.midiLearn (args[0].toString());
                                                completion ({});
                                            })
                       .withNativeFunction ("midiCancelLearn",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                owner.midiCancelLearn();
                                                completion ({});
                                            })
                       .withNativeFunction ("midiForget",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                if (!args.isEmpty())
                                                    owner.midiForget (args[0].toString());
                                                completion ({});
                                            })
                       .withNativeFunction ("midiForgetAll",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                owner.midiForgetAll();
                                                completion ({});
                                            })
                       .withNativeFunction ("midiState",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.midiState());
                                            })
                       // Reverb presets (listening build): list, save, load (whole or onto the
                       // current reverb) and delete, as files on this computer.
                       .withNativeFunction ("reverbPresetList",
                                            [&owner] (const juce::Array<juce::var>&, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.reverbPresetList());
                                            })
                       .withNativeFunction ("reverbPresetSave",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.reverbPresetSave (args.isEmpty() ? juce::String() : args[0].toString()));
                                            })
                       .withNativeFunction ("reverbPresetLoad",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.reverbPresetLoad (args.isEmpty() ? juce::String() : args[0].toString(),
                                                                                    args.size() < 2 || static_cast<bool> (args[1])));
                                            })
                       .withNativeFunction ("reverbPresetDelete",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (owner.reverbPresetDelete (args.isEmpty() ? juce::String() : args[0].toString()));
                                            })
                       // The UI asks what knobs currently set, in real units, for their readouts:
                       // { id: text } for a list of ids, in one round trip (ui/describe.js).
                       .withNativeFunction ("describeParameters",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                auto* texts = new juce::DynamicObject();
                                                if (const auto* ids = args.isEmpty() ? nullptr : args[0].getArray())
                                                    for (const auto& id : *ids)
                                                        texts->setProperty (id.toString(), owner.describeParameter (id.toString()));
                                                completion (juce::var (texts));
                                            })
                       // ...and where to put a knob for a value typed in those units.
                       .withNativeFunction ("positionForText",
                                            [&owner] (const juce::Array<juce::var>& args, juce::WebBrowserComponent::NativeFunctionCompletion completion) {
                                                completion (args.size() < 2 ? juce::var() : owner.positionForText (args[0].toString(), args[1].toString()));
                                            })
                       // The page has handled the last frame of parameter values (WebParameterSync).
                       .withEventListener ("timeLooperFrameHandled",
                                           [this] (const juce::var&) {
                                               if (sync != nullptr)
                                                   sync->frameHandled();
                                           });

    std::vector<juce::RangedAudioParameter*> controls;
    std::vector<juce::RangedAudioParameter*> toggles;
    for (auto* parameter : owner.getParameters())
    {
        if (auto* sliderParameter = dynamic_cast<juce::AudioParameterFloat*> (parameter))
        {
            controls.push_back (sliderParameter);
            auto& relay = relays.emplace_back (std::make_unique<juce::WebSliderRelay> (sliderParameter->getParameterID()));
            auto metadata = std::make_unique<juce::DynamicObject>();
            metadata->setProperty ("id", sliderParameter->getParameterID());
            metadata->setProperty ("defaultNormalised", static_cast<double> (parameter->getDefaultValue()));

            // Stepped knobs (e.g. Clock) show the name of each step. Clock also takes values
            // between its steps, which the knob allows only while Smooth is on.
            const auto& range = sliderParameter->getNormalisableRange();
            const auto smoothable = sliderParameter->getParameterID() == timelooper::param::clock.id;
            const auto interval = smoothable ? 1.0f : range.interval;
            if (interval > 0.0f)
            {
                juce::Array<juce::var> labels;
                const auto steps = juce::roundToInt ((range.end - range.start) / interval);
                for (int i = 0; i <= steps; ++i)
                    labels.add (static_cast<juce::AudioProcessorParameter*> (sliderParameter)->getText (range.convertTo0to1 (range.start + static_cast<float> (i) * interval), 32));
                metadata->setProperty ("valueLabels", labels);
            }
            if (smoothable)
                metadata->setProperty ("smoothWith", timelooper::param::smooth.id);

            options = options.withOptionsFrom (*relay)
                          .withInitialisationData ("rotaryParameters", juce::var (metadata.release()));
        }
        else if (auto* boolParameter = dynamic_cast<juce::AudioParameterBool*> (parameter))
        {
            toggles.push_back (boolParameter);
            auto& relay = toggleRelays.emplace_back (std::make_unique<juce::WebToggleButtonRelay> (boolParameter->getParameterID()));
            options = options.withOptionsFrom (*relay)
                          .withInitialisationData ("toggleParameters", boolParameter->getParameterID());
        }
    }

#if JUCE_WINDOWS
    // The default backend (IE) can't serve the UI. WebView2's default data folder is next to the
    // host exe, which is usually not writable, so it gets its own under %LOCALAPPDATA%.
    const auto webViewData = juce::File::getSpecialLocation (juce::File::windowsLocalAppData)
                                 .getChildFile ("Peculiar Instruments\\Time Looper\\WebView2");
    webViewData.createDirectory();
    options = options.withBackend (juce::WebBrowserComponent::Options::Backend::webview2)
                  .withWinWebView2Options (juce::WebBrowserComponent::Options::WinWebView2{}
                                               .withUserDataFolder (webViewData));
#endif

    browser = std::make_unique<juce::WebBrowserComponent> (options);
    addAndMakeVisible (*browser);

    sync = std::make_unique<WebParameterSync> ([this] {
        browser->emitEventIfBrowserIsVisible ("timeLooperFrame", juce::var());
    });
    for (std::size_t i = 0; i < controls.size(); ++i)
        sync->addSlider (*controls[i], *relays[i]);
    for (std::size_t i = 0; i < toggles.size(); ++i)
        sync->addToggle (*toggles[i], *toggleRelays[i]);
    sync->start();

    // The page is drawn at 1000 x 860 (900 in the listening build) and scales to
    // the window, so the window resizes at a fixed aspect ratio.
    // The listening build adds the Reverb panel (issue #34): a taller page (style.css).
#if TIMELOOPER_TUNING
    const auto width = 1000, height = 900;
#else
    const auto width = 1000, height = 860;
#endif
    setResizable (true, true);
    setResizeLimits (width * 3 / 4, height * 3 / 4, width * 2, height * 2);
    getConstrainer()->setFixedAspectRatio (static_cast<double> (width) / height);
    setSize (width, height);
    browser->goToURL (juce::WebBrowserComponent::getResourceProviderRoot());
}

void PluginEditor::resized()
{
    browser->setBounds (getLocalBounds());
}
