// The real editor, WebView and all, under a UC4-style MIDI flood: the message thread must
// keep running. On Linux the WebView is a WebKitGTK child process fed through a pipe, and
// a flood used to stall the message thread in write() until the host killed the plugin.
//
// Needs a display, so it is hidden from normal runs. Linux, in the build container:
//   xvfb-run -a ./Builds/<dir>/Tests "[.editor]"

#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace
{
using Clock = std::chrono::steady_clock;

long long nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds> (Clock::now().time_since_epoch()).count();
}

// Beats every 10 ms on the message thread, while that thread is free to run timers.
struct Heartbeat : juce::Timer
{
    std::atomic<long long> last { nowMs() };
    Heartbeat() { startTimer (10); }
    ~Heartbeat() override { stopTimer(); }
    void timerCallback() override { last = nowMs(); }
};
}

TEST_CASE ("Editor: a MIDI flood with the window open never stalls the message thread", "[.editor]")
{
    constexpr int floodSeconds = 8;
    constexpr long long stuckMs = 8000;   // treat as hung: report and stop, rather than hang the run

#if JUCE_LINUX
    // JUCE starts the WebView's child by running this executable again only when it is a
    // standalone app (Catch2Main.cpp answers); otherwise it loads it as a plug-in .so.
    const auto createInstance = juce::JUCEApplicationBase::createInstance;
    juce::JUCEApplicationBase::createInstance = [] () -> juce::JUCEApplicationBase* { return nullptr; };
    const juce::ScopeGuard restore { [&] { juce::JUCEApplicationBase::createInstance = createInstance; } };
#endif

    PluginProcessor processor;
    processor.prepareToPlay (48000.0, 64);
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditor());
    REQUIRE (editor != nullptr);
    editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
    editor->setVisible (true);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (4000);   // the page loads

    Heartbeat heartbeat;
    std::atomic<bool> running { true };
    std::atomic<long long> worstGap { 0 };

    std::thread watchdog ([&] {
        while (running)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (5));
            const auto gap = nowMs() - heartbeat.last.load();
            if (gap > worstGap)
                worstGap = gap;
            if (gap > stuckMs)
            {
                std::fprintf (stderr, "Editor burst: message thread stuck for %lld ms, giving up\n", gap);
                std::fflush (stderr);
                std::_Exit (3);
            }
        }
    });

    // The host's audio thread: a 64-sample block every millisecond, each carrying a sweep of
    // every knob on the default map, on channel 16 like the UC4 setup. 1000 blocks a second.
    std::thread audio ([&] {
        const int knobs[] = { 14, 15, 16, 17, 18, 19, 20, 24, 25, 26, 27, 28, 29, 85, 86, 88, 112, 113, 114, 115, 116 };
        juce::AudioBuffer<float> buffer (2, 64);
        int step = 0;
        const auto end = Clock::now() + std::chrono::seconds (floodSeconds);
        while (Clock::now() < end)
        {
            juce::MidiBuffer midi;
            int position = 0;
            for (const auto cc : knobs)
                midi.addEvent (juce::MidiMessage::controllerEvent (16, cc, (step + cc * 5) % 128), position++);
            buffer.clear();
            processor.processBlock (buffer, midi);
            ++step;
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
    });

    const auto end = Clock::now() + std::chrono::seconds (floodSeconds + 1);
    while (Clock::now() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    audio.join();
    running = false;
    watchdog.join();

    INFO ("worst message-thread gap: " << worstGap.load() << " ms");
    std::printf ("Editor burst: worst message-thread gap %lld ms over %d s of flood\n", worstGap.load(), floodSeconds);
    CHECK (worstGap.load() < 250);
    editor.reset();
}
