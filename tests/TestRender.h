// Small helpers shared by the v1 checks (BlockSizes.cpp, DelayFeedback.cpp, ClockV1.cpp,
// LoopModes.cpp, DelayTimeFreeze.cpp):
// find and set a parameter by ID, render mono-in-both-channels input through the plugin.
#pragma once

#include "capsules/time-looper/TimeLooperCapsule.h"
#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <functional>

namespace testrender
{
constexpr double sampleRate = 48000.0;

inline juce::RangedAudioParameter& find (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("missing parameter " << id);
    throw std::logic_error ("unreachable");
}

inline void set (PluginProcessor& processor, const char* id, float value)
{
    auto& p = find (processor, id);
    p.setValueNotifyingHost (p.convertTo0to1 (value));
}

struct Stereo
{
    std::vector<float> left, right;
};

// Renders `input` in blocks whose sizes come from `blockAt` (the n-th block's size).
inline Stereo render (PluginProcessor& processor, const std::vector<float>& input, const std::function<int (int)>& blockAt)
{
    Stereo out { std::vector<float> (input.size()), std::vector<float> (input.size()) };
    juce::AudioBuffer<float> audio (2, 4096);
    juce::MidiBuffer midi;
    const auto total = static_cast<int> (input.size());
    int n = 0;
    for (int start = 0; start < total;)
    {
        const auto count = std::min (std::min (blockAt (n++), 4096), total - start);
        audio.setSize (2, count, false, false, true);
        for (int i = 0; i < count; ++i)
            for (int c = 0; c < 2; ++c)
                audio.setSample (c, i, input[static_cast<std::size_t> (start + i)]);
        processor.processBlock (audio, midi);
        for (int i = 0; i < count; ++i)
        {
            out.left[static_cast<std::size_t> (start + i)] = audio.getSample (0, i);
            out.right[static_cast<std::size_t> (start + i)] = audio.getSample (1, i);
        }
        start += count;
    }
    return out;
}

inline Stereo render (PluginProcessor& processor, const std::vector<float>& input, int blockSize = 64)
{
    return render (processor, input, [blockSize] (int) { return blockSize; });
}

inline std::vector<float> silence (double seconds)
{
    return std::vector<float> (static_cast<std::size_t> (seconds * sampleRate), 0.0f);
}

// A 10 ms Hann-windowed 1 kHz burst at `at` seconds, peak 0.5, in `seconds` of silence.
inline std::vector<float> burst (double seconds, double at)
{
    auto x = silence (seconds);
    const auto start = static_cast<std::size_t> (at * sampleRate);
    const auto length = static_cast<std::size_t> (0.01 * sampleRate);
    for (std::size_t i = 0; i < length; ++i)
    {
        const auto t = static_cast<double> (i) / sampleRate;
        const auto window = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * static_cast<double> (i) / static_cast<double> (length));
        x[start + i] = static_cast<float> (0.5 * window * std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * t));
    }
    return x;
}

// Four plucked notes over 2 s with a few harmonics, peak 0.5.
inline std::vector<float> phrase (double seconds)
{
    auto signal = silence (seconds);
    const std::array<double, 4> notes { 220.0, 277.18, 329.63, 440.0 };
    for (std::size_t n = 0; n < notes.size(); ++n)
        for (auto i = static_cast<std::size_t> (static_cast<double> (n) * 0.5 * sampleRate); i < signal.size(); ++i)
        {
            const auto t = static_cast<double> (i) / sampleRate - static_cast<double> (n) * 0.5;
            if (t > 1.2)
                break;
            auto v = 0.0;
            for (int h = 1; h <= 3; ++h)
                v += std::sin (2.0 * juce::MathConstants<double>::pi * notes[n] * h * t) / h;
            signal[i] += static_cast<float> (0.25 * std::exp (-3.0 * t) * std::min (1.0, t * 400.0) * v);
        }
    return signal;
}

inline double power (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    to = std::min (to, x.size());
    auto sum = 0.0;
    for (auto i = from; i < to; ++i)
        sum += static_cast<double> (x[i]) * x[i];
    return sum / static_cast<double> (std::max<std::size_t> (to - from, 1));
}

inline double db (double powerRatio) { return 10.0 * std::log10 (powerRatio + 1.0e-30); }

inline std::vector<float> sine (double seconds, double hz, float amplitude = 0.5f)
{
    auto x = silence (seconds);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = amplitude * static_cast<float> (std::sin (2.0 * juce::MathConstants<double>::pi * hz * static_cast<double> (i) / sampleRate));
    return x;
}

// Frequency from rising zero crossings (with a little hysteresis), over [from, to).
inline double frequencyOf (const std::vector<float>& x, std::size_t from, std::size_t to)
{
    to = std::min (to, x.size());
    auto top = 0.0f;
    for (auto i = from; i < to; ++i)
        top = std::max (top, std::abs (x[i]));
    const auto h = 0.05f * top;
    std::size_t first = 0, last = 0;
    int crossings = 0;
    bool below = false;
    for (auto i = from + 1; i < to; ++i)
    {
        if (x[i] < -h)
            below = true;
        else if (below && x[i] >= 0.0f && x[i - 1] < 0.0f)
        {
            below = false;
            if (crossings++ == 0)
                first = i;
            last = i;
        }
    }
    return crossings > 1 ? (crossings - 1) * sampleRate / static_cast<double> (last - first) : 0.0;
}

// Power at one frequency (Goertzel), normalised so a full-scale sine reads 0.5.
inline double toneAt (const std::vector<float>& x, std::size_t from, std::size_t to, double hz)
{
    to = std::min (to, x.size());
    const auto w = 2.0 * juce::MathConstants<double>::pi * hz / sampleRate;
    auto re = 0.0, im = 0.0;
    for (auto i = from; i < to; ++i)
    {
        re += x[i] * std::cos (w * static_cast<double> (i));
        im += x[i] * std::sin (w * static_cast<double> (i));
    }
    const auto n = static_cast<double> (to - from);
    return 2.0 * (re * re + im * im) / (n * n);
}

// Sample indices where the absolute signal first rises past `threshold`, at least `gap`
// samples apart.
inline std::vector<std::size_t> onsets (const std::vector<float>& x, float threshold, std::size_t gap)
{
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < x.size(); ++i)
        if (std::abs (x[i]) > threshold && (found.empty() || i - found.back() > gap))
            found.push_back (i);
    return found;
}

inline Stereo append (Stereo a, const Stereo& b)
{
    a.left.insert (a.left.end(), b.left.begin(), b.left.end());
    a.right.insert (a.right.end(), b.right.begin(), b.right.end());
    return a;
}
}
