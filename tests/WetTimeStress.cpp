// Time swept fast through its whole range, from MIDI (CC14 into processBlock, applied on
// the message thread) and from the host (setValueNotifyingHost from another thread), in
// every wet mode and, in the listening build, every reverb: no processBlock call may take
// longer than its block lasts in real time. Bitwig reported "hung while processing audio"
// after a single Time move from the UC4 (2026-12-12); that turned out to be the MIDI path, not
// the DSP, so this is a CPU guard only. Hidden (slow): ./Tests "[.stress]".

#include <PluginProcessor.h>
#include <capsules/time-looper/MidiMap.h>
#include <capsules/time-looper/Parameters.h>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>

namespace
{
using Clock = std::chrono::steady_clock;

juce::RangedAudioParameter& parameter (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw std::logic_error ("unreachable");
}

struct Timing
{
    double worstRatio = 0.0;   // slowest block: processing time / the block's real time
    double worstMs = 0.0;
    int blocks = 0;
};

// Runs processBlock like a host's audio thread for `seconds` of audio, with noise in,
// calling `perBlock (block)` first. A watchdog stops the run if one call takes 2 s.
template <typename PerBlock>
Timing play (PluginProcessor& processor, double sampleRate, int blockSize, double seconds, PerBlock&& perBlock)
{
    std::atomic<long long> callStarted { 0 };   // ms since epoch, 0 = not inside processBlock
    std::atomic<bool> running { true };
    std::thread watchdog ([&] {
        while (running)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (20));
            const auto started = callStarted.load();
            const auto now = std::chrono::duration_cast<std::chrono::milliseconds> (Clock::now().time_since_epoch()).count();
            if (started != 0 && now - started > 2000)
            {
                std::fprintf (stderr, "Wet time stress: processBlock running for %lld ms, hung\n", now - started);
                std::fflush (stderr);
                std::_Exit (3);
            }
        }
    });

    juce::AudioBuffer<float> buffer (2, blockSize);
    std::minstd_rand noise (1);
    std::uniform_real_distribution<float> sample (-0.3f, 0.3f);
    Timing timing;
    const auto blockMs = 1000.0 * blockSize / sampleRate;
    const auto blocks = static_cast<int> (seconds * sampleRate / blockSize);
    for (int block = 0; block < blocks; ++block)
    {
        juce::MidiBuffer midi;
        perBlock (block, midi);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < blockSize; ++i)
                buffer.setSample (c, i, sample (noise));
        const auto start = Clock::now();
        callStarted = std::chrono::duration_cast<std::chrono::milliseconds> (start.time_since_epoch()).count();
        processor.processBlock (buffer, midi);
        callStarted = 0;
        const auto ms = std::chrono::duration<double, std::milli> (Clock::now() - start).count();
        timing.worstMs = std::max (timing.worstMs, ms);
        timing.worstRatio = std::max (timing.worstRatio, ms / blockMs);
        ++timing.blocks;
    }
    running = false;
    watchdog.join();
    return timing;
}

struct Setup
{
    std::string label;
    float wetMode;   // normalised
    float reverb;    // normalised, listening build only
};

std::vector<Setup> setups()
{
    std::vector<Setup> list { { "Reverb", 0.0f, 0.0f }, { "Delay", 0.5f, 0.0f }, { "Slip", 1.0f, 0.0f } };
#if TIMELOOPER_TUNING
    const auto algorithms = timelooper::param::tuneReverb.count;
    for (int a = 1; a < algorithms; ++a)
        list.push_back ({ std::string ("Reverb ") + timelooper::param::tuneReverb.labels[static_cast<std::size_t> (a)], 0.0f,
                          static_cast<float> (a) / static_cast<float> (algorithms - 1) });
#endif
    return list;
}

void apply (PluginProcessor& processor, const Setup& setup)
{
    parameter (processor, "wet_mode").setValueNotifyingHost (setup.wetMode);
#if TIMELOOPER_TUNING
    parameter (processor, "reverb_algo").setValueNotifyingHost (setup.reverb);
#else
    juce::ignoreUnused (setup.reverb);
#endif
}

void report (const char* how, const Setup& setup, double rate, int block, const Timing& t)
{
    std::printf ("Wet time stress, %s, %s, %.0f Hz / %d: worst block %.2f ms (%.2fx its real time) over %d blocks\n",
                 how, setup.label.c_str(), rate, block, t.worstMs, t.worstRatio, t.blocks);
}
}

TEST_CASE ("Wet time: a fast sweep from MIDI CC never stalls the audio thread", "[.stress][wet]")
{
    const auto cc = timelooper::midimap::find ("wet_time")->cc;
    for (const auto& setup : setups())
        for (const auto& [rate, block] : { std::pair { 48000.0, 128 }, std::pair { 44100.0, 512 } })
        {
            PluginProcessor processor;
            processor.prepareToPlay (rate, block);
            apply (processor, setup);
            // UC4 on channel 16: a full sweep up and down every 128 blocks, a CC every block;
            // the message thread applies them every 10 ms, as the plugin's timer does.
            auto lastApply = Clock::now();
            const auto timing = play (processor, rate, block, 3.0, [&] (int b, juce::MidiBuffer& midi) {
                const auto phase = b % 256;
                midi.addEvent (juce::MidiMessage::controllerEvent (16, cc, phase < 128 ? phase : 255 - phase), 0);
                if (Clock::now() - lastApply > std::chrono::milliseconds (10))
                {
                    processor.applyMidi();
                    lastApply = Clock::now();
                }
            });
            report ("MIDI", setup, rate, block, timing);
            INFO (setup.label << " at " << rate << " Hz, " << block << " samples");
            CHECK (timing.worstRatio < 1.0);
        }
}

TEST_CASE ("Wet time: a fast sweep from the host never stalls the audio thread", "[.stress][wet]")
{
    for (const auto& setup : setups())
    {
        constexpr double rate = 48000.0;
        constexpr int block = 256;
        PluginProcessor processor;
        processor.prepareToPlay (rate, block);
        apply (processor, setup);
        auto& time = parameter (processor, "wet_time");
        std::atomic<bool> sweeping { true };
        std::thread host ([&] {
            for (int i = 0; sweeping; ++i)
            {
                time.setValueNotifyingHost (static_cast<float> (i % 1001) / 1000.0f);
                std::this_thread::sleep_for (std::chrono::microseconds (200));
            }
        });
        const auto timing = play (processor, rate, block, 3.0, [] (int, juce::MidiBuffer&) {});
        sweeping = false;
        host.join();
        report ("host", setup, rate, block, timing);
        INFO (setup.label);
        CHECK (timing.worstRatio < 1.0);
    }
}
