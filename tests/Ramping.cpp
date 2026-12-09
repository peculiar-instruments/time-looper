// Ramping (pedal pp. 46-47): a bounce on Clock and Mix, run by the engine on host samples.

#include "capsules/time-looper/TimeLooperCapsule.h"
#include "engine/Ramp.h"
#include "params/Params.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

namespace
{
namespace param = timelooper::param;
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

std::vector<float> render (PluginProcessor& processor, const std::vector<float>& input, int blockSize)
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

std::vector<float> tone (double seconds, double hz)
{
    std::vector<float> signal (static_cast<std::size_t> (seconds * sampleRate));
    for (std::size_t i = 0; i < signal.size(); ++i)
        signal[i] = 0.3f * static_cast<float> (std::sin (2.0 * juce::MathConstants<double>::pi * hz * static_cast<double> (i) / sampleRate));
    return signal;
}

double rms (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    auto sum = 0.0;
    for (auto i = from; i < std::min (to, x.size()); ++i)
        sum += static_cast<double> (x[i]) * x[i];
    return std::sqrt (sum / static_cast<double> (std::max<std::size_t> (to - from, 1)));
}
}

TEST_CASE ("The ramp's shapes start at the knob and stay in range; triangle and sine peak mid-cycle", "[ramp]")
{
    engine::Ramp ramp;
    const auto cycleAt = [&] (float shape) {
        ramp.prepare (1000.0);
        const auto speed = 0.0f;   // slowest: 0.05 Hz, so 20000 samples a cycle
        const auto samples = static_cast<int> (1000.0 / engine::Ramp::hzFor (speed));
        std::vector<float> values;
        for (int i = 0; i < samples; ++i)
        {
            values.push_back (ramp.value (shape));
            ramp.advance (1, speed);
        }
        return values;
    };
    for (const auto shape : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 0.4f, 0.9f })
    {
        CAPTURE (shape);
        const auto values = cycleAt (shape);
        CHECK (values.front() == 0.0f);
        for (const auto v : values)
        {
            CHECK (v >= 0.0f);
            CHECK (v <= 1.0f);
        }
    }
    const auto triangle = cycleAt (0.0f);
    CHECK (triangle[triangle.size() / 2] == Catch::Approx (1.0f).margin (0.001));
    CHECK (triangle[triangle.size() / 4] == Catch::Approx (0.5f).margin (0.001));
    const auto sine = cycleAt (0.5f);
    CHECK (sine[sine.size() / 2] == Catch::Approx (1.0f).margin (0.001));
    CHECK (sine[sine.size() / 4] == Catch::Approx (0.5f).margin (0.001));
    const auto square = cycleAt (0.25f);
    CHECK (square[square.size() / 4] == 0.0f);
    CHECK (square[3 * square.size() / 4] == 1.0f);
}

TEST_CASE ("Ramp Speed runs from 20 s a cycle to 10 Hz", "[ramp]")
{
    CHECK (engine::Ramp::hzFor (0.0f) == Catch::Approx (0.05));
    CHECK (engine::Ramp::hzFor (1.0f) == Catch::Approx (10.0));
    CHECK (engine::Ramp::hzFor (0.5f) == Catch::Approx (std::sqrt (0.05 * 10.0)));
}

TEST_CASE ("Sweep picks which end of the range the knob is", "[ramp]")
{
    using timelooper::Capsule;
    // Off (the pedal's default): from the knob up to the top.
    CHECK (Capsule::bounce (9.0f, 0.0f, 10.0f, 0.0f, false) == 9.0f);
    CHECK (Capsule::bounce (9.0f, 0.0f, 10.0f, 1.0f, false) == 10.0f);
    // Sweep Top: from the knob down to the bottom.
    CHECK (Capsule::bounce (9.0f, 0.0f, 10.0f, 1.0f, true) == 0.0f);
}

TEST_CASE ("Ramp Mix bounces the mix: the dry comes and goes", "[ramp][mix]")
{
    PluginProcessor processor;
    set (processor, param::mix.id, 0.0f);          // dry only at the knob
    set (processor, param::wetOn.id, 0.0f);        // and no wet at all, so the far end is silent
    set (processor, param::rampMix.id, 1.0f);
    set (processor, param::rampSpeed.id, 0.0f);    // 20 s a cycle
    processor.prepareToPlay (sampleRate, 64);
    const auto out = render (processor, tone (12.0, 330.0), 64);
    const auto second = static_cast<std::size_t> (sampleRate);
    CHECK (rms (out, 0, second / 2) > 0.2);                // at the knob: dry
    CHECK (rms (out, 98 * second / 10, 102 * second / 10) < 0.02);   // halfway through the cycle: Mix at 100%
}

TEST_CASE ("A ramped render is the same whatever the host block size", "[ramp][blocks]")
{
    const auto run = [] (int blockSize) {
        PluginProcessor processor;
        set (processor, param::mix.id, 60.0f);
        set (processor, param::wetMode.id, 1.0f);
        set (processor, param::rampClock.id, 1.0f);
        set (processor, param::rampMix.id, 1.0f);
        set (processor, param::rampSweepTop.id, 1.0f);
        set (processor, param::rampSpeed.id, 90.0f);
        set (processor, param::rampShape.id, 50.0f);
        set (processor, param::smooth.id, 1.0f);
        processor.prepareToPlay (sampleRate, blockSize);
        return render (processor, tone (1.0, 330.0), blockSize);
    };
    const auto a = run (64), b = run (100), c = run (17);
    auto worst = 0.0f;
    for (std::size_t i = 0; i < a.size(); ++i)
        worst = std::max ({ worst, std::abs (a[i] - b[i]), std::abs (a[i] - c[i]) });
    CHECK (worst < 1.0e-5f);
}

TEST_CASE ("Ramp Clock moves the Clock: a delay's echoes change pitch", "[ramp][clock]")
{
    const auto run = [] (bool rampOn) {
        PluginProcessor processor;
        set (processor, param::mix.id, 100.0f);
        set (processor, param::wetMode.id, 1.0f);
        set (processor, param::wetModify.id, 70.0f);
        set (processor, param::rampClock.id, rampOn ? 1.0f : 0.0f);
        set (processor, param::rampSweepTop.id, 1.0f);   // from 64 kHz down
        set (processor, param::rampSpeed.id, 60.0f);
        processor.prepareToPlay (sampleRate, 64);
        return render (processor, tone (3.0, 330.0), 64);
    };
    const auto still = run (false), moving = run (true);
    auto difference = 0.0, total = 0.0;
    for (std::size_t i = 0; i < still.size(); ++i)
    {
        difference += static_cast<double> (moving[i] - still[i]) * (moving[i] - still[i]);
        total += static_cast<double> (still[i]) * still[i];
    }
    CHECK (difference > 0.1 * total);
}
