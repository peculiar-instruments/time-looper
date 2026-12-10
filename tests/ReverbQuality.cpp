// What makes the reverb sound expensive rather than metallic (pedal p. 24: "a dense cluster
// of echoes that can be smudged and softened into a beautiful haze"), measured on the tank
// itself at the top Clock step (about 62.5 k ticks a second):
// - the highs die away sooner than the body, as in a real room;
// - a long smeared tail has no notes standing out of it (no ringing);
// - Freeze holds the tail at a steady level for a minute.
// (At min Modify the echoes stay crisp, with no shimmer: ReverbSmear.cpp.)

#include "capsules/time-looper/reverbs/EightLineReverb.h"
#include <juce_dsp/juce_dsp.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace
{
constexpr double ticksPerSecond = 62500.0;
constexpr int fftOrder = 12;
constexpr int fftSize = 1 << fftOrder;

int ticks (double seconds) { return static_cast<int> (seconds * ticksPerSecond); }

// Left output of a fresh reverb fed `burst` seconds of white noise, then silence.
std::vector<float> noiseResponse (float time, float modify, double burst, double total, bool freezeAfterBurst = false)
{
    timelooper::EightLineReverb reverb;
    reverb.set (time, modify, false);
    reverb.reset();
    std::mt19937 random (7);
    std::uniform_real_distribution<float> noise (-0.25f, 0.25f);
    std::vector<float> out;
    out.reserve (static_cast<std::size_t> (ticks (total)));
    float l = 0.0f, r = 0.0f;
    for (int t = 0; t < ticks (total); ++t)
    {
        const auto feeding = t < ticks (burst);
        if (freezeAfterBurst && t == ticks (burst))
            reverb.set (time, modify, true);
        const auto in = feeding ? noise (random) : 0.0f;
        reverb.tick (in, in, l, r);
        out.push_back (l);
    }
    return out;
}

// Averaged power spectrum (Welch, Hann, half overlap) of out[from, to) in ticks.
std::vector<double> spectrum (const std::vector<float>& out, int from, int to)
{
    juce::dsp::FFT fft (fftOrder);
    std::vector<double> sum (fftSize / 2, 0.0);
    std::vector<float> frame (2 * fftSize);
    int frames = 0;
    for (int start = from; start + fftSize <= to; start += fftSize / 2)
    {
        for (int i = 0; i < fftSize; ++i)
        {
            const auto window = 0.5 - 0.5 * std::cos (6.283185307179586 * i / fftSize);
            frame[static_cast<std::size_t> (i)] = static_cast<float> (window) * out[static_cast<std::size_t> (start + i)];
        }
        std::fill (frame.begin() + fftSize, frame.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (frame.data());
        for (std::size_t k = 0; k < sum.size(); ++k)
            sum[k] += static_cast<double> (frame[k]) * frame[k];
        ++frames;
    }
    for (auto& s : sum)
        s /= std::max (1, frames);
    return sum;
}

std::size_t bin (double hz) { return static_cast<std::size_t> (hz / ticksPerSecond * fftSize); }

double bandDb (const std::vector<double>& power, double lowHz, double highHz)
{
    double total = 1.0e-30;
    for (auto k = bin (lowHz); k < bin (highHz); ++k)
        total += power[k];
    return 10.0 * std::log10 (total);
}

double rmsDb (const std::vector<float>& out, int from, int to)
{
    double sum = 1.0e-30;
    for (int i = from; i < to; ++i)
        sum += static_cast<double> (out[static_cast<std::size_t> (i)]) * out[static_cast<std::size_t> (i)];
    return 10.0 * std::log10 (sum / (to - from));
}
}

TEST_CASE ("Reverb: the highs die away sooner than the body", "[reverb][quality]")
{
    for (const auto time : { 0.4f, 0.7f, 1.0f })
        for (const auto modify : { 0.5f, 1.0f })
        {
            const auto out = noiseResponse (time, modify, 0.3, 2.0);
            const auto early = spectrum (out, ticks (0.35), ticks (0.55));
            const auto late = spectrum (out, ticks (0.75), ticks (0.95));
            const auto bodyDrop = bandDb (early, 200.0, 1500.0) - bandDb (late, 200.0, 1500.0);
            const auto brightDrop = bandDb (early, 6000.0, 12000.0) - bandDb (late, 6000.0, 12000.0);
            CAPTURE (time, modify, bodyDrop, brightDrop);
            CHECK (bodyDrop > 0.0);
            CHECK (brightDrop > 1.5 * bodyDrop);
        }
}

// Long Times only: a short tail is too short to average well, and a small room has few
// enough modes that some stand out in any reverb.
TEST_CASE ("Reverb: a long smeared tail has no notes ringing out of it", "[reverb][quality]")
{
    for (const auto time : { 0.7f, 0.8f, 0.9f, 1.0f })
    {
        // Within the decay (from a fifth of the RT60 to most of it), where a ringing mode
        // would stand out; long after, only the last mode is left in any reverb.
        const auto rt60 = timelooper::EightLineReverb::decayTicksFor (time);
        const auto from = ticks (0.5) + static_cast<int> (0.2 * rt60);
        const auto to = std::max (from + 4 * fftSize, ticks (0.5) + static_cast<int> (0.8 * rt60));
        const auto out = noiseResponse (time, 1.0f, 0.5, (to + 1) / ticksPerSecond);
        const auto power = spectrum (out, from, to);
        // Each bin against the median of the 64 bins around it, 150 Hz to 6 kHz: a ringing
        // mode stands well clear; a smooth tail only has noise-sized bumps.
        double worst = 0.0, worstHz = 0.0;
        for (auto k = bin (150.0); k < bin (6000.0); ++k)
        {
            std::vector<double> around (power.begin() + static_cast<std::ptrdiff_t> (k - 32), power.begin() + static_cast<std::ptrdiff_t> (k + 32));
            std::nth_element (around.begin(), around.begin() + 32, around.end());
            const auto standing = 10.0 * std::log10 (power[k] / around[32]);
            if (standing > worst)
            {
                worst = standing;
                worstHz = static_cast<double> (k) * ticksPerSecond / fftSize;
            }
        }
        CAPTURE (time, worst, worstHz);
        CHECK (worst < 7.0);   // the old four-line tank: 9.1 dB at Time 0.8
    }
}

TEST_CASE ("Reverb: Freeze holds the tail at a steady level for a minute", "[reverb][quality][freeze]")
{
    for (const auto modify : { 0.0f, 0.5f, 1.0f })
    {
        const auto out = noiseResponse (0.7f, modify, 1.0, 62.0, true);
        const auto start = rmsDb (out, ticks (2.0), ticks (4.0));
        const auto end = rmsDb (out, ticks (60.0), ticks (62.0));
        float peak = 0.0f;
        for (const auto x : out)
            peak = std::max (peak, std::abs (x));
        CAPTURE (modify, start, end, peak);
        CHECK (start > -40.0);
        CHECK (std::abs (end - start) < 1.5);
        CHECK (peak < 1.0f);
    }
}
