// All test files are included in the executable via the Glob in CMakeLists.txt

#include "juce_gui_basics/juce_gui_basics.h"
#include <catch2/catch_session.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

// A host runs a message loop; this executable only does inside the tests that call
// runDispatchLoopUntil. Without one, JUCE's timer thread re-posts its callback every 300 ms
// for as long as a timer (a PluginProcessor's, the APVTS's) is alive, the queue fills, and
// juce_Messaging_linux.cpp asserts on every post past 128. Drain it as a host would, at most
// every 100 ms, between assertions and sections.
class DrainMessageQueue final : public Catch::EventListenerBase
{
public:
    explicit DrainMessageQueue (const Catch::IConfig* config) : EventListenerBase (config)
    {
        m_preferences.shouldReportAllAssertions = true;   // passes too, or a long test never drains
    }

    void testCaseStarting (const Catch::TestCaseInfo&) override { drain(); }
    void sectionEnded (const Catch::SectionStats&) override { drain(); }
    void assertionEnded (const Catch::AssertionStats&) override { drain(); }
    void testCaseEnded (const Catch::TestCaseStats&) override { drain(); }

private:
    juce::uint32 last = 0;

    void drain()
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (now - last < 100 || ! juce::MessageManager::existsAndIsCurrentThread())
            return;
        last = now;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (1);   // one message per pass; 1 ms empties the queue
    }
};
CATCH_REGISTER_LISTENER (DrainMessageQueue)

#if JUCE_LINUX
extern "C" int juce_gtkWebkitMain (int argc, const char* const* argv);
#endif

int main (int argc, char* argv[])
{
#if JUCE_LINUX
    // The editor tests open a WebView, whose WebKitGTK child JUCE starts by running this
    // executable again with this flag (EditorBurst.cpp).
    if (argc >= 2 && juce::String (argv[1]) == "--juce-gtkwebkitfork-child")
        return juce_gtkWebkitMain (argc, argv);
#endif

    // This lets us use JUCE's MessageManager without leaking.
    // PluginProcessor might need this if you use the APVTS for example.
    // You'll also need it for tests that rely on juce::Graphics, juce::Timer, etc.
    // It's nicer DX when placed here vs. manually in Catch2 SECTIONs
    juce::ScopedJuceInitialiser_GUI gui;

    const int result = Catch::Session().run (argc, argv);

    return result;
}
#include <catch2/catch_test_macros.hpp>
