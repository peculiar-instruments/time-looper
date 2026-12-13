// Parameter values reach the page a frame at a time (WebParameterSync.h): a burst of changes
// never calls into the WebView from a parameter callback, each frame sends a control at
// most once with its latest value, and nothing more is sent until the page has handled the
// last frame. Headless: the page is a stand-in that counts what it is sent.

#include <PluginProcessor.h>
#include <WebParameterSync.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <map>
#include <thread>

namespace
{
juce::RangedAudioParameter& parameter (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw std::logic_error ("unreachable");
}

// What the stand-in page has been sent: per control, how many times and the last value.
struct Page
{
    std::map<std::string, int> count;
    std::map<std::string, float> last;
    int frames = 0;
    int total() const
    {
        int n = 0;
        for (const auto& [id, c] : count)
            n += c;
        return n;
    }
};

void linkAll (WebParameterSync& sync, PluginProcessor& processor, Page& page)
{
    for (auto* p : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        const auto id = ranged->getParameterID().toStdString();
        sync.add (*ranged, [&page, id] (float v) {
            ++page.count[id];
            page.last[id] = v;
        });
    }
}
}

TEST_CASE ("UI sync: a burst of 1000 changes sends nothing until the frame, then each control once", "[ui][sync]")
{
    PluginProcessor processor;
    Page page;
    WebParameterSync sync ([&] { ++page.frames; });
    linkAll (sync, processor, page);

    auto& time = parameter (processor, "wet_time");
    auto& mix = parameter (processor, "mix");
    for (int i = 0; i < 1000; ++i)
    {
        time.setValueNotifyingHost (static_cast<float> (i % 128) / 127.0f);
        mix.setValueNotifyingHost (static_cast<float> ((i * 7) % 128) / 127.0f);
    }
    CHECK (page.total() == 0);   // never from the parameter callback

    CHECK (sync.sendFrame() == 2);
    CHECK (page.count["wet_time"] == 1);
    CHECK (page.count["mix"] == 1);
    CHECK (page.last["wet_time"] == Catch::Approx (time.convertFrom0to1 (static_cast<float> (999 % 128) / 127.0f)));
    CHECK (page.last["mix"] == Catch::Approx (mix.convertFrom0to1 (static_cast<float> ((999 * 7) % 128) / 127.0f)));
    CHECK (page.frames == 1);

    // Nothing changed: nothing sent, no frame.
    sync.frameHandled();
    CHECK (sync.sendFrame() == 0);
    CHECK (page.frames == 1);
}

TEST_CASE ("UI sync: the next frame waits until the page has handled the last, or a second has passed", "[ui][sync]")
{
    PluginProcessor processor;
    Page page;
    WebParameterSync sync ([&] { ++page.frames; });
    linkAll (sync, processor, page);
    auto& time = parameter (processor, "wet_time");

    time.setValueNotifyingHost (0.1f);
    REQUIRE (sync.sendFrame() == 1);
    REQUIRE (sync.waitingForPage());

    for (int i = 0; i < 500; ++i)
        time.setValueNotifyingHost (static_cast<float> (i % 100) / 100.0f);
    CHECK (sync.sendFrame() == 0);   // the page hasn't handled the last frame
    CHECK (sync.sendFrame() == 0);
    sync.frameHandled();   // sends now if a frame's time has passed, else at the next tick
    sync.sendFrame();
    CHECK (page.count["wet_time"] == 2);
    CHECK (page.last["wet_time"] == Catch::Approx (time.convertFrom0to1 (0.99f)));
    REQUIRE (sync.waitingForPage());

    // A page that never answers (hidden, reloading) still gets the next frame after a second.
    time.setValueNotifyingHost (0.3f);
    CHECK (sync.sendFrame() == 0);
    juce::Thread::sleep (static_cast<int> (WebParameterSync::resendAfterMs) + 50);
    CHECK (sync.sendFrame() == 1);
}

TEST_CASE ("UI sync: when the page answers late, the waiting frame goes with the answer", "[ui][sync]")
{
    PluginProcessor processor;
    Page page;
    WebParameterSync sync ([&] { ++page.frames; });
    linkAll (sync, processor, page);
    auto& time = parameter (processor, "wet_time");

    time.setValueNotifyingHost (0.1f);
    REQUIRE (sync.sendFrame() == 1);
    time.setValueNotifyingHost (0.2f);
    juce::Thread::sleep (static_cast<int> (WebParameterSync::frameMs) + 10);
    sync.frameHandled();   // no tick needed
    CHECK (page.count["wet_time"] == 2);
    CHECK (page.frames == 2);
}

TEST_CASE ("UI sync: changes from another thread are noted on the message thread and coalesce too", "[ui][sync]")
{
    PluginProcessor processor;
    Page page;
    WebParameterSync sync ([&] { ++page.frames; });
    linkAll (sync, processor, page);
    auto& time = parameter (processor, "wet_time");

    std::thread other ([&] {
        for (int i = 0; i <= 1000; ++i)
            time.setValueNotifyingHost (static_cast<float> (i) / 1000.0f);
    });
    other.join();
    CHECK (page.total() == 0);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    CHECK (page.total() == 0);   // still only noted
    CHECK (sync.sendFrame() == 1);
    CHECK (page.last["wet_time"] == Catch::Approx (time.convertFrom0to1 (1.0f)));
}

TEST_CASE ("UI sync: a move made on the page is not sent back to it", "[ui][sync]")
{
    PluginProcessor processor;
    Page page;
    WebParameterSync sync;
    linkAll (sync, processor, page);
    std::size_t index = 0;
    for (auto* p : processor.getParameters())
    {
        if (dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID() == "wet_time")
            break;
        ++index;
    }
    auto& time = parameter (processor, "wet_time");

    sync.beginGesture (index);
    sync.setFromPage (index, time.convertFrom0to1 (0.25f));
    sync.setFromPage (index, time.convertFrom0to1 (0.5f));
    sync.endGesture (index);
    CHECK (time.getValue() == Catch::Approx (0.5f));
    CHECK (sync.sendFrame() == 0);

    // A change from elsewhere afterwards is sent.
    time.setValueNotifyingHost (0.75f);
    CHECK (sync.sendFrame() == 1);
}

TEST_CASE ("UI sync: clicking the selected Loop Mode, then MIDI moving it away and back, leaves the page on the final value", "[ui][sync][midi]")
{
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 64);
    Page page;
    WebParameterSync sync;
    linkAll (sync, processor, page);
    std::size_t index = 0;
    for (auto* p : processor.getParameters())
    {
        if (dynamic_cast<juce::RangedAudioParameter*> (p)->getParameterID() == "loop_mode")
            break;
        ++index;
    }
    auto& mode = parameter (processor, "loop_mode");
    const auto selected = mode.convertFrom0to1 (mode.getValue());

    const auto cc = [&] (int value) {   // CC23, the pedal's Loop Mode switch: 0-1 / 2 / >2
        juce::AudioBuffer<float> audio (2, 64);
        audio.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (1, 23, value), 0);
        processor.processBlock (audio, midi);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    };

    sync.setFromPage (index, selected);   // a click on the position already selected
    sync.sendFrame();
    const auto away = mode.getValue() < 0.5f ? 127 : 0;
    cc (away);
    CHECK (sync.sendFrame() == 1);
    REQUIRE_FALSE (juce::approximatelyEqual (page.last["loop_mode"], selected));
    cc (mode.convertTo0to1 (selected) < 0.25f ? 0 : mode.convertTo0to1 (selected) < 0.75f ? 2 : 127);
    REQUIRE (mode.convertFrom0to1 (mode.getValue()) == Catch::Approx (selected));
    sync.sendFrame();
    CHECK (page.last["loop_mode"] == Catch::Approx (selected));
}

TEST_CASE ("UI sync: a MIDI flood moving every mapped control sends each at most once a frame", "[ui][sync][midi]")
{
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 64);
    Page page;
    WebParameterSync sync ([&] { ++page.frames; });
    linkAll (sync, processor, page);
    const auto controls = processor.getParameters().size();

    juce::AudioBuffer<float> audio (2, 64);
    for (int frame = 0; frame < 10; ++frame)
    {
        // 1000 CCs per frame across the whole map's range of CC numbers, on two channels.
        juce::MidiBuffer midi;
        for (int i = 0; i < 1000; ++i)
            midi.addEvent (juce::MidiMessage::controllerEvent (i % 2 == 0 ? 1 : 16, 14 + i % 104, (i + frame) % 128), i % 64);
        audio.clear();
        processor.processBlock (audio, midi);
        processor.applyMidi();
        const auto before = page.total();
        const auto sent = sync.sendFrame();
        CAPTURE (frame);
        CHECK (sent <= controls);
        CHECK (page.total() - before == sent);
        sync.frameHandled();
    }
    for (const auto& [id, n] : page.count)
    {
        INFO (id);
        CHECK (n <= 10);
    }
}
