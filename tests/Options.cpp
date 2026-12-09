// The pedal's hidden options and dip switches (manual pp. 14-17, 44-45): Wet on/off with
// Trails, Tone, Level Balance, Direct micro-loop, Dry Kill and Half Loop.

#include "capsules/time-looper/TimeLooperCapsule.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <string_view>

namespace
{
namespace param = timelooper::param;
constexpr double sampleRate = 48000.0;

juce::RangedAudioParameter& find (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}

void set (PluginProcessor& processor, const char* id, float value)
{
    auto& p = find (processor, id);
    p.setValueNotifyingHost (p.convertTo0to1 (value));
}

// Renders mono `input` (copied to both sides); returns the left output.
std::vector<float> render (PluginProcessor& processor, const std::vector<float>& input, int blockSize = 64)
{
    std::vector<float> output (input.size());
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    const auto total = static_cast<int> (input.size());
    for (int start = 0; start < total; start += blockSize)
    {
        const auto count = std::min (blockSize, total - start);
        audio.setSize (2, count, false, false, true);
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, input[static_cast<std::size_t> (start + i)]);
        processor.processBlock (audio, midi);
        for (int i = 0; i < count; ++i)
            output[static_cast<std::size_t> (start + i)] = audio.getSample (0, i);
    }
    return output;
}

std::vector<float> tone (double seconds, double hz, float level = 0.3f)
{
    std::vector<float> signal (static_cast<std::size_t> (seconds * sampleRate));
    for (std::size_t i = 0; i < signal.size(); ++i)
        signal[i] = level * static_cast<float> (std::sin (2.0 * juce::MathConstants<double>::pi * hz * static_cast<double> (i) / sampleRate));
    return signal;
}

std::vector<float> silence (double seconds)
{
    return std::vector<float> (static_cast<std::size_t> (seconds * sampleRate), 0.0f);
}

double rms (const std::vector<float>& x, double fromSeconds, double toSeconds)
{
    const auto from = static_cast<std::size_t> (fromSeconds * sampleRate);
    const auto to = std::min (x.size(), static_cast<std::size_t> (toSeconds * sampleRate));
    auto sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double> (x[i]) * x[i];
    return std::sqrt (sum / static_cast<double> (std::max<std::size_t> (to - from, 1)));
}

// Delay at full feedback (infinite repeats), fully wet: a held tail to switch off and on.
PluginProcessor& holdingDelay (PluginProcessor& processor)
{
    set (processor, param::wetMode.id, 1.0f);
    set (processor, param::wetTime.id, 30.0f);
    set (processor, param::wetModify.id, 100.0f);
    set (processor, param::mix.id, 100.0f);
    processor.prepareToPlay (sampleRate, 64);
    return processor;
}
}

TEST_CASE ("Wet off cuts the wet within a few ms, and switching it back on brings back no old tail", "[options][wet]")
{
    PluginProcessor processor;
    holdingDelay (processor);
    render (processor, tone (0.5, 330.0));
    render (processor, silence (0.5));
    set (processor, param::wetOn.id, 0.0f);
    const auto off = render (processor, silence (0.5));
    CHECK (rms (off, 0.02, 0.5) < 1.0e-6);

    set (processor, param::wetOn.id, 1.0f);
    const auto on = render (processor, silence (1.0));
    CHECK (rms (on, 0.0, 1.0) < 1.0e-6);   // the held repeats were cleared, not paused
}

TEST_CASE ("With Trails, switching the wet off lets the tail ring out but takes nothing new in", "[options][wet][trails]")
{
    PluginProcessor processor;
    holdingDelay (processor);
    set (processor, param::wetModify.id, 60.0f);   // repeats that die away
    set (processor, param::trails.id, 1.0f);
    render (processor, tone (0.5, 330.0));
    set (processor, param::wetOn.id, 0.0f);
    const auto tail = render (processor, silence (0.5));
    CHECK (rms (tail, 0.05, 0.5) > 1.0e-3);   // still ringing

    // Played into a switched-off wet: nothing comes out once the old tail has gone.
    render (processor, silence (4.0));
    const auto played = render (processor, tone (0.5, 330.0));
    CHECK (rms (played, 0.0, 0.5) < 1.0e-6);
}

TEST_CASE ("With the wet off, a loop routed into it is heard directly", "[options][wet][routing]")
{
    const auto run = [] (bool wetOn) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::routing.id, 2.0f);   // loop only into the wet
        set (processor, param::wetMode.id, 1.0f);
        set (processor, param::wetModify.id, 0.0f);
        processor.prepareToPlay (sampleRate, 64);
        render (processor, tone (1.5, 330.0));
        set (processor, param::wetOn.id, wetOn ? 1.0f : 0.0f);
        set (processor, param::loopOn.id, 1.0f);
        return render (processor, silence (1.0));
    };
    CHECK (rms (run (false), 0.1, 1.0) > 0.05);
}

TEST_CASE ("Tone darkens the wet: less treble, the same bass", "[options][tone]")
{
    const auto wetLevel = [] (float toneAmount, double hz) {
        PluginProcessor processor;
        set (processor, param::wetMode.id, 1.0f);    // delay: a clean copy of the input
        set (processor, param::wetModify.id, 0.0f);
        set (processor, param::mix.id, 100.0f);
        set (processor, param::tone.id, toneAmount);
        processor.prepareToPlay (sampleRate, 64);
        return rms (render (processor, tone (2.0, hz)), 1.0, 2.0);
    };
    CHECK (wetLevel (0.0f, 8000.0) < 0.1 * wetLevel (100.0f, 8000.0));
    CHECK (wetLevel (0.0f, 8000.0) < wetLevel (50.0f, 8000.0));
    CHECK (wetLevel (0.0f, 60.0) > 0.7 * wetLevel (100.0f, 60.0));
}

TEST_CASE ("Level Balance: wet only at 0%, loop only at 100%", "[options][balance]")
{
    // Loop on and wet off would hide the wet, so: the loop playing, and a held delay tail.
    const auto run = [] (float balance, bool loopOn) {
        PluginProcessor processor;
        holdingDelay (processor);
        set (processor, param::levelBalance.id, balance);
        render (processor, tone (1.5, 330.0));
        if (loopOn)
        {
            set (processor, param::wetOn.id, 0.0f);   // only the loop is left
            set (processor, param::loopOn.id, 1.0f);
        }
        return rms (render (processor, silence (1.0)), 0.2, 1.0);
    };
    CHECK (run (0.0f, true) < 1.0e-6);     // the loop is gone at 0%
    CHECK (run (50.0f, true) > 0.05);
    CHECK (run (100.0f, false) < 1.0e-6);  // the wet is gone at 100%
    CHECK (run (50.0f, false) > 0.05);
}

TEST_CASE ("Direct adds the clean loop beside a routed loop, and nothing before the loop plays", "[options][direct]")
{
    const auto run = [] (float direct) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::routing.id, 2.0f);
        set (processor, param::directLoop.id, direct);
        processor.prepareToPlay (sampleRate, 64);
        auto out = render (processor, tone (1.5, 330.0));
        set (processor, param::loopOn.id, 1.0f);
        const auto after = render (processor, silence (1.0));
        out.insert (out.end(), after.begin(), after.end());
        return out;
    };
    const auto none = run (0.0f);
    const auto unity = run (100.0f);
    const auto difference = [&] (double from, double to) {
        std::vector<float> d (none.size());
        for (std::size_t i = 0; i < d.size(); ++i)
            d[i] = unity[i] - none[i];
        return rms (d, from, to);
    };
    CHECK (difference (0.0, 1.5) < 1.0e-6);
    CHECK (difference (1.7, 2.5) > 0.05);
}

TEST_CASE ("Dry Kill removes the clean signal, also when bypassed", "[options][drykill]")
{
    PluginProcessor processor;
    set (processor, param::mix.id, 0.0f);   // dry only
    set (processor, param::dryKill.id, 1.0f);
    processor.prepareToPlay (sampleRate, 64);
    CHECK (rms (render (processor, tone (0.5, 330.0)), 0.05, 0.5) < 1.0e-6);

    juce::AudioBuffer<float> audio (2, 64);
    for (int i = 0; i < 64; ++i)
        for (int c = 0; c < 2; ++c)
            audio.setSample (c, i, 0.5f);
    juce::MidiBuffer midi;
    processor.processBlockBypassed (audio, midi);
    CHECK (audio.getMagnitude (0, 64) == 0.0f);
}

TEST_CASE ("Half Loop holds half as much: the longest loop is half as long", "[options][loop][half]")
{
    using timelooper::Looper;
    const auto ticksUntilPlaying = [] (bool half) {
        Looper looper;
        looper.setHalf (half);
        looper.set (true, timelooper::LoopMode::tape, 0.69f);
        looper.setLength (1.0f);
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < 2 * Looper::bufferTicks; ++t)
        {
            looper.tick (0.1f, 0.1f, 0.0f, 0.0f, l, r);
            if (looper.isPlaying())
                return t;
        }
        return -1;
    };
    CHECK (ticksUntilPlaying (false) == Looper::bufferTicks);
    CHECK (ticksUntilPlaying (true) == Looper::bufferTicks / 2);
    CHECK (Looper::lengthFor (0.5f, Looper::capacityFor (true)) < Looper::lengthFor (0.5f));
}

TEST_CASE ("Input Trim sets the level into everything, dry included, and the meter reads it", "[options][trim]")
{
    for (const auto mono : { false, true })
    {
        CAPTURE (mono);
        PluginProcessor processor;
        if (mono)
        {
            auto layout = processor.getBusesLayout();
            layout.getMainInputChannelSet() = juce::AudioChannelSet::mono();
            REQUIRE (processor.setBusesLayout (layout));
        }
        set (processor, param::mix.id, 0.0f);   // dry only
        set (processor, params::inputTrim.id, -6.0f);
        processor.prepareToPlay (sampleRate, 64);
        processor.takeInputPeak();

        const auto out = render (processor, tone (0.5, 330.0, 0.5f));
        const auto expected = 0.5 * std::pow (10.0, -6.0 / 20.0);
        CHECK (rms (out, 0.1, 0.5) == Catch::Approx (expected / std::sqrt (2.0)).epsilon (0.01));
        CHECK (processor.takeInputPeak() == Catch::Approx (expected).epsilon (0.01));
        CHECK (processor.takeInputPeak() == 0.0f);   // read and reset
    }
}

TEST_CASE ("Input Trim at its top never takes the output over 0 dBFS", "[options][trim][level]")
{
    PluginProcessor processor;
    set (processor, params::inputTrim.id, params::inputTrim.maximum);
    processor.prepareToPlay (sampleRate, 64);
    const auto out = render (processor, tone (1.0, 330.0, 0.9f));
    auto peak = 0.0f;
    for (const auto s : out)
        peak = std::max (peak, std::abs (s));
    CHECK (peak <= 1.0f);   // the safety clip can reach full scale in float, never pass it
}

TEST_CASE ("Smooth lets Clock sit between its steps, gliding evenly in pitch", "[options][clock][smooth]")
{
    const auto rate = [] (float position, bool smooth) {
        return timelooper::Capsule::tickRate ([&] (const auto& p) {
            const auto id = std::string_view (p.id);
            if (id == param::clock.id)
                return position;
            if (id == param::smooth.id)
                return smooth ? 1.0f : 0.0f;
            return 0.0f;
        });
    };
    // Off: the nearest step. On: every whole position is still exactly its step.
    CHECK (rate (8.4f, false) == Catch::Approx (timelooper::clockStepHz (8)).epsilon (1.0e-12));
    for (int step = 0; step <= 10; ++step)
        CHECK (rate (static_cast<float> (step), true) == Catch::Approx (timelooper::clockStepHz (step)));
    // Halfway between 32 and 48 kHz is their geometric mean, and the sweep never steps back.
    CHECK (rate (8.5f, true) == Catch::Approx (std::sqrt (32.0 * 48.0) * 1000.0 * timelooper::clockScale));
    auto last = 0.0;
    for (int i = 0; i <= 1000; ++i)
    {
        const auto now = rate (static_cast<float> (i) / 100.0f, true);
        CHECK (now >= last);
        last = now;
    }
}

TEST_CASE ("With Smooth off the host still sees whole Clock steps by name", "[options][clock][smooth]")
{
    PluginProcessor processor;
    auto& clock = find (processor, param::clock.id);
    CHECK (clock.getText (clock.convertTo0to1 (10.0f), 32) == "64 kHz");
    CHECK (clock.getText (clock.convertTo0to1 (8.5f), 32) == "39.2 kHz");
}
