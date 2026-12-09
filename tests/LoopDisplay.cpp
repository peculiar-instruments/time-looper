// The loop window's feed (display.js "loopSnapshot"): the loop's peaks, playhead and layers.

#include "capsules/time-looper/TimeLooperCapsule.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

namespace
{
namespace param = timelooper::param;
using timelooper::Looper;
constexpr double sampleRate = 48000.0;

void set (PluginProcessor& processor, const char* id, float value)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
        {
            ranged->setValueNotifyingHost (ranged->convertTo0to1 (value));
            return;
        }
    FAIL ("missing parameter " << id);
}

void render (PluginProcessor& processor, double seconds, float level, int blockSize = 64)
{
    juce::AudioBuffer<float> audio (2, blockSize);
    juce::MidiBuffer midi;
    const auto blocks = static_cast<int> (seconds * sampleRate) / blockSize;
    for (int b = 0, n = 0; b < blocks; ++b)
    {
        for (int i = 0; i < blockSize; ++i, ++n)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, level * static_cast<float> (std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * n / sampleRate)));
        processor.processBlock (audio, midi);
    }
}

std::vector<float> peaks (const PluginProcessor& processor)
{
    std::vector<float> out;
    for (const auto& p : processor.loopDisplay().peaks)
        out.push_back (p.load());
    return out;
}

float position (const PluginProcessor& processor) { return processor.loopDisplay().position.load(); }
}

TEST_CASE ("The loop window shows what the loop would catch while it listens", "[display]")
{
    PluginProcessor processor;
    set (processor, param::wetOn.id, 0.0f);   // the buffer holds the input alone
    processor.prepareToPlay (sampleRate, 64);

    render (processor, 1.5, 0.5f);   // more than a whole buffer at 64 kHz
    for (const auto p : peaks (processor))
        CHECK (p == Catch::Approx (0.5f).margin (0.02));
    CHECK (position (processor) == 1.0f);
    CHECK (processor.loopDisplay().layers.load() == 0);

    // Silence scrolls in and the picture empties.
    render (processor, 1.5, 0.0f);
    for (const auto p : peaks (processor))
        CHECK (p == 0.0f);
}

TEST_CASE ("While the loop plays, the playhead moves through it and Tape's window is marked", "[display]")
{
    PluginProcessor processor;
    set (processor, param::wetOn.id, 0.0f);
    set (processor, param::loopLength.id, 50.0f);   // a Tape window shorter than the buffer
    processor.prepareToPlay (sampleRate, 64);
    render (processor, 1.5, 0.5f);
    set (processor, param::loopOn.id, 1.0f);

    render (processor, 0.05, 0.0f);
    const auto first = position (processor);
    render (processor, 0.05, 0.0f);
    const auto second = position (processor);
    CHECK (first > 0.0f);
    CHECK (first < 1.0f);
    CHECK (std::abs (second - first) > 1.0e-6f);
    const auto windowStart = processor.loopDisplay().windowStart.load();
    CHECK (windowStart > 0.5f);   // Length 50% is about a quarter of the buffer
    CHECK (windowStart < 1.0f);
    CHECK (first >= windowStart - 0.001f);
    CHECK (processor.loopDisplay().layers.load() == 1);
    // The caught loop is still drawn while it plays.
    for (const auto p : peaks (processor))
        CHECK (p == Catch::Approx (0.5f).margin (0.02));
}

TEST_CASE ("Each overdubbed pass adds a layer; No Dub stays at one", "[display]")
{
    for (const auto noDub : { false, true })
    {
        CAPTURE (noDub);
        PluginProcessor processor;
        set (processor, param::wetOn.id, 0.0f);
        set (processor, param::loopNoDub.id, noDub ? 1.0f : 0.0f);
        processor.prepareToPlay (sampleRate, 64);
        render (processor, 1.5, 0.2f);
        set (processor, param::loopOn.id, 1.0f);
        set (processor, param::loopOverdub.id, 1.0f);
        render (processor, 2.5, 0.2f);   // a few passes of a loop under a second long
        const auto layers = processor.loopDisplay().layers.load();
        if (noDub)
            CHECK (layers == 1);
        else
            CHECK (layers >= 3);
    }
}

TEST_CASE ("While listening with Half Loop on, the window shows only the last half-buffer", "[display][half]")
{
    // Tone, then half a buffer of silence: the full view still holds the tone on its left
    // half; the half view is all silence, which is what engaging the loop would catch.
    const auto loudBins = [] (bool half) {
        Looper looper;
        looper.setHalf (half);
        looper.set (false, timelooper::LoopMode::tape, 0.69f);
        float l = 0.0f, r = 0.0f;
        for (int t = 0; t < Looper::bufferTicks; ++t)
            looper.tick (0.25f, 0.25f, 0.0f, 0.0f, l, r);
        for (int t = 0; t < Looper::bufferTicks / 2; ++t)
            looper.tick (0.0f, 0.0f, 0.0f, 0.0f, l, r);
        looper.scanDisplay (2 * Looper::bufferTicks);
        int loud = 0;
        for (const auto& p : looper.display().peaks)
            loud += p.load() > 0.1f ? 1 : 0;
        return loud;
    };
    CHECK (loudBins (false) == Looper::displayBins / 2);
    CHECK (loudBins (true) == 0);
}

TEST_CASE ("A small scan budget still covers the whole buffer, a piece at a time", "[display]")
{
    Looper looper;
    looper.set (false, timelooper::LoopMode::tape, 0.69f);
    float l = 0.0f, r = 0.0f;
    for (int t = 0; t < Looper::bufferTicks; ++t)
        looper.tick (0.25f, 0.25f, 0.0f, 0.0f, l, r);
    for (int call = 0; call < Looper::bufferTicks / 17 + Looper::displayBins; ++call)
        looper.scanDisplay (17);
    for (const auto& p : looper.display().peaks)
        CHECK (p.load() == Catch::Approx (0.25f));
}
