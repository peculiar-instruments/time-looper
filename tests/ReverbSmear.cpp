// Reverb Modify (Smear), pedal p. 24: "leave at min for multi-tap delay, crank to max for
// reverb". The tail must go from separate echoes to a smooth wash, evenly across the knob.

#include "capsules/time-looper/reverbs/EightLineReverb.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
// How much an impulse's tail jumps around from one 1 ms window to the next (dB), against
// the local median, from 100 to 800 ms at the top Clock step. Separate echoes are spiky;
// a wash is smooth.
double roughness (float modify, float time)
{
    timelooper::EightLineReverb reverb;
    reverb.set (time, modify, false);
    reverb.reset();
    std::vector<float> out;
    float l = 0.0f, r = 0.0f;
    for (int t = 0; t < 62500; ++t)
    {
        const auto in = t == 0 ? 1.0f : 0.0f;
        reverb.tick (in, in, l, r);
        out.push_back (l);
    }
    constexpr int window = 62;
    std::vector<double> envelope;
    for (int i = 6250; i + window < 50000; i += window)
    {
        double sum = 0.0;
        for (int k = 0; k < window; ++k)
            sum += static_cast<double> (out[static_cast<std::size_t> (i + k)]) * out[static_cast<std::size_t> (i + k)];
        envelope.push_back (10.0 * std::log10 (sum / window + 1.0e-12));
    }
    double total = 0.0;
    int count = 0;
    for (std::size_t i = 8; i + 8 < envelope.size(); ++i)
    {
        std::vector<double> around (envelope.begin() + static_cast<std::ptrdiff_t> (i - 8), envelope.begin() + static_cast<std::ptrdiff_t> (i + 9));
        std::nth_element (around.begin(), around.begin() + 8, around.end());
        const auto d = envelope[i] - around[8];
        total += d * d;
        ++count;
    }
    return std::sqrt (total / count);
}
}

TEST_CASE ("Reverb Smear goes from separate echoes at min to a smooth wash at max, at every Time", "[reverb][smear]")
{
    for (const auto time : { 0.2f, 0.5f, 0.8f })
    {
        std::vector<double> values;
        for (const auto modify : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
            values.push_back (roughness (modify, time));
        CAPTURE (time, values);
        CHECK (values.front() > 6.0);                  // distinct echoes
        CHECK (values.back() < 3.0);                   // a wash
        CHECK (values.front() > 4.0 * values.back());
        for (std::size_t i = 1; i < values.size(); ++i)
            CHECK (values[i] <= values[i - 1] + 0.5);   // smoother all the way up
        CHECK (values[1] > 1.5 * values.back());        // the change is spread, not all at the bottom
    }
}
