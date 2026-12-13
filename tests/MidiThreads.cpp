// Which thread a CC changes parameters on. It must be the audio thread, inside processBlock,
// so a VST3 host hears about it through that process call. Changed on the message thread,
// JUCE's VST3 wrapper calls the host's IComponentHandler from it, and on Linux with no
// editor open that is a thread inside the plug-in, not the host's: Bitwig hung its audio
// thread and killed the plug-in after one turn of a UC4 encoder (2026-12-12).

#include <PluginProcessor.h>
#include <capsules/time-looper/MidiMap.h>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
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

struct Threads final : juce::AudioProcessorParameter::Listener
{
    std::thread::id audioThread, messageThread;
    std::atomic<int> onAudio { 0 }, onMessage { 0 }, elsewhere { 0 };

    void parameterValueChanged (int, float) override
    {
        const auto me = std::this_thread::get_id();
        ++(me == audioThread ? onAudio : me == messageThread ? onMessage : elsewhere);
    }
    void parameterGestureChanged (int, bool) override {}
};

// The host's audio thread plays `blocks` blocks, each with the CCs `midiFor (block)` gives,
// while this (message) thread runs its loop, the plugin's 10 ms timer included.
template <typename MidiFor>
void play (PluginProcessor& processor, Threads& threads, int blocks, MidiFor&& midiFor)
{
    threads.messageThread = std::this_thread::get_id();
    std::atomic<bool> done { false };
    std::thread audio ([&] {
        threads.audioThread = std::this_thread::get_id();
        juce::AudioBuffer<float> buffer (2, 256);
        for (int b = 0; b < blocks; ++b)
        {
            auto midi = midiFor (b);
            buffer.clear();
            processor.processBlock (buffer, midi);
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        done = true;
    });
    while (!done)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    audio.join();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
}
}

TEST_CASE ("MIDI threads: a CC moves its parameter on the audio thread, never the message thread", "[midi][thread]")
{
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 256);
    Threads threads;
    auto& time = parameter (processor, "wet_time");
    time.addListener (&threads);
    const auto cc = timelooper::midimap::find ("wet_time")->cc;

    play (processor, threads, 300, [&] (int b) {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (16, cc, (b * 3) % 128), 0);
        return midi;
    });
    time.removeListener (&threads);

    INFO ("audio " << threads.onAudio.load() << ", message " << threads.onMessage.load() << ", elsewhere " << threads.elsewhere.load());
    CHECK (threads.onAudio > 100);
    CHECK (threads.onMessage == 0);
    CHECK (threads.elsewhere == 0);
}

TEST_CASE ("MIDI threads: a learned CC also moves its parameter on the audio thread", "[midi][thread]")
{
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 256);
    processor.midiLearn ("mix");
    {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (3, 70, 1), 0);
        processor.processBlock (buffer, midi);
        processor.applyMidi();
    }
    REQUIRE (processor.midiState()["mappings"]["mix"].size() == 1);

    Threads threads;
    auto& mix = parameter (processor, "mix");
    mix.addListener (&threads);
    play (processor, threads, 200, [&] (int b) {
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::controllerEvent (3, 70, (b * 5) % 128), 0);
        return midi;
    });
    mix.removeListener (&threads);
    CHECK (threads.onAudio > 50);
    CHECK (threads.onMessage == 0);
}

#if TIMELOOPER_TUNING
TEST_CASE ("MIDI threads: Reset Knobs resets on the audio thread, whoever presses it", "[midi][thread]")
{
    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 256);
    Threads threads;
    auto& size = parameter (processor, "reverb_size");
    auto& reset = parameter (processor, "reverb_reset");
    size.setValueNotifyingHost (0.9f);
    size.addListener (&threads);
    const auto cc = timelooper::midimap::find ("reverb_reset")->cc;

    // Pressed by MIDI (block 10) and by the host or the panel (from this thread, after
    // block 50).
    std::atomic<bool> hostPressed { false };
    play (processor, threads, 120, [&] (int b) {
        juce::MidiBuffer midi;
        if (b == 10)
            midi.addEvent (juce::MidiMessage::controllerEvent (16, cc, 127), 0);
        if (b == 11)
            midi.addEvent (juce::MidiMessage::controllerEvent (16, cc, 0), 0);
        if (b == 50)
        {
            size.setValueNotifyingHost (0.9f);   // counted below as one move off the audio thread
            juce::MessageManager::callAsync ([&] {
                reset.setValueNotifyingHost (1.0f);
                hostPressed = true;
            });
        }
        return midi;
    });
    size.removeListener (&threads);

    CHECK (hostPressed);
    CHECK (size.getValue() == 0.5f);
    CHECK (reset.getValue() == 0.0f);
    // Two resets on the audio thread, plus the one test move made from the audio thread too.
    CHECK (threads.onAudio == 3);
    CHECK (threads.onMessage == 0);
}
#endif
