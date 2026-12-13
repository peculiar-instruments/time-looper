#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_extra/juce_gui_extra.h>

// Keeps the page's controls in step with the parameters without flooding the WebView.
//
// On Linux the page runs in a WebKitGTK child process, and every value sent to it is a
// blocking write() to a pipe, made on the message thread. JUCE's web attachments send one
// event per parameter change, there and then, so a burst of MIDI CCs or automation could
// fill the pipe faster than the child drains it, leaving the message thread stuck in
// write(); Bitwig reports its plug-in host as not responding and kills it.
//
// Here a parameter change only notes the control's latest value. A 30 Hz timer sends what
// changed since the last frame, at most one event per control, then marks the frame and
// waits for the page to say it has handled it (frameHandled) before sending another, so at
// most one frame of updates is ever in flight. If the page never answers (it is hidden or
// reloading), the next frame goes after a second anyway.
class WebParameterSync : private juce::Timer
{
public:
    static constexpr int framesPerSecond = 30;
    static constexpr juce::uint32 resendAfterMs = 1000;
    static constexpr juce::uint32 frameMs = 1000 / framesPerSecond;

    // Sends a control's value (denormalised, as the relays take it) to the page.
    using Send = std::function<void (float)>;

    // markFrame: tells the page a frame of updates has been sent; empty = never wait.
    explicit WebParameterSync (std::function<void()> markFrameIn = {}) : markFrame (std::move (markFrameIn)) {}
    ~WebParameterSync() override { stopTimer(); }

    void start() { startTimerHz (framesPerSecond); }

    // Links a parameter to a control on the page. Message thread.
    std::size_t add (juce::RangedAudioParameter& parameter, Send send)
    {
        auto& entry = *entries.emplace_back (std::make_unique<Entry>());
        entry.parameter = &parameter;
        entry.send = std::move (send);
        entry.latest = parameter.convertFrom0to1 (parameter.getValue());
        // ParameterAttachment calls back on the message thread (straight away when the change
        // is made there, otherwise asynchronously). All it does here is note the value.
        entry.attachment = std::make_unique<juce::ParameterAttachment> (parameter, [&entry] (float value) {
            entry.latest = value;
            if (entry.fromPage.has_value() && juce::approximatelyEqual (*entry.fromPage, value))
            {
                entry.fromPage.reset();   // the page already shows it
                return;
            }
            entry.dirty = true;
        });
        return entries.size() - 1;
    }

    void addSlider (juce::RangedAudioParameter& parameter, juce::WebSliderRelay& relay)
    {
        links.push_back (std::make_unique<SliderLink> (*this, add (parameter, [&relay] (float v) { relay.setValue (v); }), parameter, relay));
    }

    void addToggle (juce::RangedAudioParameter& parameter, juce::WebToggleButtonRelay& relay)
    {
        links.push_back (std::make_unique<ToggleLink> (*this, add (parameter, [&relay] (float v) { relay.setToggleState (v >= 0.5f); }), parameter, relay));
    }

    // The page moved a control: these change the parameter, with gestures.
    void beginGesture (std::size_t index) { entries[index]->attachment->beginGesture(); }
    void endGesture (std::size_t index) { entries[index]->attachment->endGesture(); }
    // fromPage is noted only for a real change: setting the value a control already has calls
    // nothing back, so a note left behind would later swallow a MIDI move back to that value.
    void setFromPage (std::size_t index, float value)
    {
        notePageValue (*entries[index], value);
        entries[index]->attachment->setValueAsPartOfGesture (value);
    }
    void setFromPageAsGesture (std::size_t index, float value)
    {
        notePageValue (*entries[index], value);
        entries[index]->attachment->setValueAsCompleteGesture (value);
    }

    // The page has handled the last frame. If a frame's time has already passed, the next
    // goes now rather than at the next tick, so the page sees 30 frames a second even when
    // its answer takes longer than a tick to come back.
    void frameHandled()
    {
        awaitingPage = false;
        if (juce::Time::getMillisecondCounter() - frameSentAt >= frameMs)
            sendFrame();
    }

    // Sends one frame: every control that changed since the last, with its latest value.
    // Returns how many were sent. Called by the timer; public for tests.
    int sendFrame()
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (awaitingPage && now - frameSentAt < resendAfterMs)
            return 0;
        int sent = 0;
        for (auto& entry : entries)
        {
            if (!entry->dirty)
                continue;
            entry->dirty = false;
            entry->send (entry->latest);
            ++sent;
        }
        if (sent > 0 && markFrame)
        {
            awaitingPage = true;
            frameSentAt = now;
            markFrame();
        }
        return sent;
    }

    bool waitingForPage() const noexcept { return awaitingPage; }

private:
    struct Entry
    {
        juce::RangedAudioParameter* parameter = nullptr;
        Send send;
        std::unique_ptr<juce::ParameterAttachment> attachment;
        float latest = 0.0f;
        bool dirty = false;
        std::optional<float> fromPage;
    };

    static void notePageValue (Entry& entry, float value)
    {
        if (!juce::approximatelyEqual (entry.parameter->convertFrom0to1 (entry.parameter->getValue()), value))
            entry.fromPage = value;
    }

    struct Link
    {
        virtual ~Link() = default;
    };

    // The relays' listeners, as JUCE's WebSliderParameterAttachment and
    // WebToggleButtonParameterAttachment have them, except that values go out by frame.
    struct SliderLink final : Link, private juce::WebSliderRelay::Listener
    {
        SliderLink (WebParameterSync& o, std::size_t i, juce::RangedAudioParameter& p, juce::WebSliderRelay& r)
            : owner (o), index (i), parameter (p), relay (r)
        {
            sendInitialUpdate();
            relay.addListener (this);
        }
        ~SliderLink() override { relay.removeListener (this); }

        void sendInitialUpdate()
        {
            const auto& range = parameter.getNormalisableRange();
            juce::DynamicObject::Ptr object { new juce::DynamicObject };
            object->setProperty (juce::detail::WebSliderRelayEvents::Event::eventTypeKey, "propertiesChanged");
            object->setProperty ("start", range.start);
            object->setProperty ("end", range.end);
            object->setProperty ("skew", range.skew);
            object->setProperty ("name", parameter.getName (100));
            object->setProperty ("label", parameter.getLabel());
            object->setProperty ("numSteps", range.interval > 0 ? static_cast<int> ((range.end - range.start) / range.interval) + 1
                                                                : juce::AudioProcessor::getDefaultNumParameterSteps());
            object->setProperty ("interval", range.interval);
            object->setProperty ("parameterIndex", parameter.getParameterIndex());
            relay.emitEvent (object.get());
            relay.setValue (parameter.convertFrom0to1 (parameter.getValue()));
        }

        void sliderValueChanged (juce::WebSliderRelay* r) override { owner.setFromPage (index, r->getValue()); }
        void sliderDragStarted (juce::WebSliderRelay*) override { owner.beginGesture (index); }
        void sliderDragEnded (juce::WebSliderRelay*) override { owner.endGesture (index); }
        void initialUpdateRequested (juce::WebSliderRelay*) override { sendInitialUpdate(); }

        WebParameterSync& owner;
        std::size_t index;
        juce::RangedAudioParameter& parameter;
        juce::WebSliderRelay& relay;
    };

    struct ToggleLink final : Link, private juce::WebToggleButtonRelay::Listener
    {
        ToggleLink (WebParameterSync& o, std::size_t i, juce::RangedAudioParameter& p, juce::WebToggleButtonRelay& r)
            : owner (o), index (i), parameter (p), relay (r)
        {
            sendInitialUpdate();
            relay.addListener (this);
        }
        ~ToggleLink() override { relay.removeListener (this); }

        void sendInitialUpdate()
        {
            juce::DynamicObject::Ptr object { new juce::DynamicObject };
            object->setProperty (juce::detail::WebSliderRelayEvents::Event::eventTypeKey, "propertiesChanged");
            object->setProperty ("name", parameter.getName (100));
            object->setProperty ("parameterIndex", parameter.getParameterIndex());
            relay.emitEvent (object.get());
            relay.setToggleState (parameter.getValue() >= 0.5f);
        }

        void toggleStateChanged (bool on) override { owner.setFromPageAsGesture (index, on ? 1.0f : 0.0f); }
        void initialUpdateRequested() override { sendInitialUpdate(); }

        WebParameterSync& owner;
        std::size_t index;
        juce::RangedAudioParameter& parameter;
        juce::WebToggleButtonRelay& relay;
    };

    void timerCallback() override { sendFrame(); }

    std::function<void()> markFrame;
    std::vector<std::unique_ptr<Entry>> entries;
    std::vector<std::unique_ptr<Link>> links;
    bool awaitingPage = false;
    juce::uint32 frameSentAt = 0;
};
