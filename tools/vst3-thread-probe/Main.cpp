// Loads the built Time Looper VST3 as a host would, with no editor open, sends a sweep of
// CC14 (Time) on channel 16 into process() from an audio thread, and reports which threads
// the plug-in used to tell the host about the changes. A VST3 plug-in may call the host's
// IComponentHandler (beginEdit / performEdit / endEdit) only from the host's UI thread;
// changes made while processing go back through process() instead. Anything else is a
// call from a thread the host does not own, which a host may not survive (Bitwig hung its
// audio thread, 2026-12-12).
//
// Usage: Vst3ThreadProbe <path to Time Looper.vst3> [seconds]
// Exit code 0: every change reached the host on the audio thread or the host's UI thread.
// Exit code 1: some arrived on another thread. 2: could not load the plug-in.

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <cstdio>
#include <thread>

namespace
{
enum Where { audio, hostUi, other, whereCount };
const char* names[] = { "the audio thread (through process)", "the host's UI thread", "ANOTHER thread" };

struct Counter final : juce::AudioProcessorParameter::Listener
{
    std::thread::id hostUiThread, audioThread;
    std::atomic<int> values[whereCount] {}, gestures[whereCount] {};

    Where where() const
    {
        const auto me = std::this_thread::get_id();
        return me == audioThread ? audio : me == hostUiThread ? hostUi : other;
    }
    void parameterValueChanged (int, float) override { ++values[where()]; }
    void parameterGestureChanged (int, bool) override { ++gestures[where()]; }
};
}

int main (int argc, char* argv[])
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: %s <path to .vst3> [seconds]\n", argv[0]);
        return 2;
    }
    const auto seconds = argc > 2 ? juce::String (argv[2]).getIntValue() : 4;
    juce::ScopedJuceInitialiser_GUI juce;

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> types;
    format.findAllTypesForFile (types, juce::String (argv[1]));
    if (types.isEmpty())
    {
        std::fprintf (stderr, "no VST3 plug-in found in %s\n", argv[1]);
        return 2;
    }
    constexpr double rate = 48000.0;
    constexpr int block = 256;
    juce::String error;
    auto plugin = format.createInstanceFromDescription (*types[0], rate, block, error);
    if (plugin == nullptr)
    {
        std::fprintf (stderr, "could not load: %s\n", error.toRawUTF8());
        return 2;
    }
    plugin->enableAllBuses();
    plugin->prepareToPlay (rate, block);

    Counter counter;
    counter.hostUiThread = std::this_thread::get_id();
    juce::AudioProcessorParameter* time = nullptr;
    for (auto* p : plugin->getParameters())
        if (p->getName (32) == "Time")
            time = p;
    if (time == nullptr)
    {
        std::fprintf (stderr, "no Time parameter\n");
        return 2;
    }
    time->addListener (&counter);

    std::atomic<bool> started { false };
    std::thread audioThread ([&] {
        counter.audioThread = std::this_thread::get_id();
        started = true;
        juce::AudioBuffer<float> buffer (std::max (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
        const auto blocks = static_cast<int> (seconds * rate / block);
        for (int b = 0; b < blocks; ++b)
        {
            juce::MidiBuffer midi;
            const auto phase = b % 128;
            midi.addEvent (juce::MidiMessage::controllerEvent (16, 14, phase < 64 ? phase * 2 : 255 - phase * 2), 0);
            buffer.clear();
            plugin->processBlock (buffer, midi);
            std::this_thread::sleep_for (std::chrono::microseconds (static_cast<int> (1.0e6 * block / rate)));
        }
    });
    while (!started)
        std::this_thread::yield();

    // The host's UI thread: runs its own message loop, as a host does.
    juce::MessageManager::getInstance()->runDispatchLoopUntil (seconds * 1000 + 300);
    audioThread.join();
    time->removeListener (&counter);
    plugin->releaseResources();

    std::printf ("Time changes the host heard, by the thread they arrived on:\n");
    for (int w = 0; w < whereCount; ++w)
        std::printf ("  %-36s %6d value changes, %5d gesture begin/end\n", names[w], counter.values[w].load(), counter.gestures[w].load());
    const auto bad = counter.values[other] + counter.gestures[other];
    std::printf (bad > 0 ? "FAIL: the plug-in called the host from a thread the host does not own\n"
                         : "OK: no calls from a foreign thread\n");
    plugin.reset();
    return bad > 0 ? 1 : 0;
}
