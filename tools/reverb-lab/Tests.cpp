#include "Reverb.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <vector>

using namespace reverb_lab;

namespace
{
void expect (bool success, const char* message)
{
    if (!success)
    {
        std::cerr << message << '\n';
        std::exit (1);
    }
}

std::vector<Stereo> dynamicRender (int rate, std::size_t block)
{
    const auto count = static_cast<std::size_t> (rate);
    const std::array events { count / 5, count / 3, count / 2, count * 3 / 4, count };
    const std::array settings {
        Settings { .smear = 0.0f, .mix = 1.0f },
        Settings { .smear = 0.98f, .modulation = 0.8f, .freeze = 1.0f, .mix = 1.0f },
        Settings { .smear = 0.4f, .modulation = 1.0f, .spread = 0.0f, .freeze = 1.0f, .mix = 1.0f },
        Settings { .time = 0.25f, .smear = 1.0f, .damping = 0.7f, .mix = 1.0f },
        Settings { .time = 20.0f, .smear = 0.4f, .feedback = 0.8f, .mix = 1.0f }
    };

    std::vector<Stereo> samples (count);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (i % 71 == 0)
            samples[i] = { 0.7f, -0.25f };
        if (i % 997 == 0)
            samples[i].right = std::numeric_limits<float>::infinity();
    }

    Reverb reverb;
    reverb.prepare (rate, settings.front());
    std::size_t next = 0;
    for (std::size_t j = 0; j < events.size(); ++j)
    {
        reverb.setSettings (settings[j]);
        while (next < events[j])
        {
            const auto length = std::min (block, events[j] - next);
            reverb.process (samples.data() + next, samples.data() + next, length);
            next += length;
        }
    }
    return samples;
}

double energy (const std::vector<Stereo>& signal)
{
    return std::accumulate (signal.begin(), signal.end(), 0.0, [] (double sum, Stereo sample) {
        return sum + static_cast<double> (sample.left) * sample.left + static_cast<double> (sample.right) * sample.right;
    });
}
}

int main()
{
    for (const int rate : { 44100, 48000, 96000 })
    {
        Reverb reverb;
        reverb.prepare (rate, Settings { .mix = 0.0f });
        const std::array dry { Stereo { 0.23f, -0.17f }, Stereo { -1.0f, 1.0f }, Stereo {} };
        std::array<Stereo, dry.size()> wet {};
        reverb.process (dry.data(), wet.data(), dry.size());
        for (std::size_t i = 0; i < dry.size(); ++i)
            expect (wet[i].left == dry[i].left && wet[i].right == dry[i].right, "dry path changed stereo samples");

        reverb.prepare (rate, Settings { .smear = 0.0f, .modulation = 0.0f, .mix = 1.0f });
        std::vector<Stereo> impulse (reverb.firstWetSample() + 1);
        impulse.front().left = 0.5f;
        reverb.process (impulse.data(), impulse.data(), impulse.size());
        expect (std::all_of (impulse.begin(), impulse.end() - 1, [] (Stereo x) {
            return x.left == 0.0f && x.right == 0.0f;
        }), "wet response came early");
        expect (std::abs (impulse.back().left) > 0.01f, "first wet arrival missing on mono input");

        reverb.prepare (rate, Settings { .modulation = 1.0f, .mix = 1.0f });
        std::fill (impulse.begin(), impulse.end(), Stereo {});
        impulse.front() = { 0.5f, 0.5f };
        reverb.process (impulse.data(), impulse.data(), impulse.size() - 1);
        expect (energy (impulse) == 0.0, "modulated tap wrapped into new input before first wet arrival");

        const auto reference = dynamicRender (rate, 1);
        for (const auto block : { 37u, 64u, 256u, 512u, 2048u })
        {
            const auto samples = dynamicRender (rate, block);
            for (std::size_t i = 0; i < samples.size(); ++i)
            {
                const auto [left, right] = samples[i];
                expect (std::isfinite (left) && std::isfinite (right), "non-finite output");
                expect (std::abs (left) <= 1.0f && std::abs (right) <= 1.0f, "output exceeded headroom");
                expect (left == reference[i].left && right == reference[i].right, "automation depends on partition");
            }
        }
    }

    constexpr int rate = 48000;
    Reverb reference, injected;
    const Settings initial { .modulation = 0.0f, .mix = 1.0f };
    reference.prepare (rate, initial);
    injected.prepare (rate, initial);
    std::vector<Stereo> signal (rate);
    std::vector<Stereo> a (rate), b (rate);
    for (std::size_t i = 0; i < signal.size(); i += 4500)
        signal[i] = { 0.3f, 0.3f };
    reference.process (signal.data(), a.data(), signal.size());
    injected.process (signal.data(), b.data(), signal.size());
    auto frozen = initial;
    frozen.freeze = 1.0f;
    reference.setSettings (frozen);
    injected.setSettings (frozen);
    std::fill (signal.begin(), signal.end(), Stereo {});
    reference.process (signal.data(), a.data(), signal.size());
    injected.process (signal.data(), b.data(), signal.size());
    const auto earlyEnergy = energy (a);
    expect (earlyEnergy > 0.00001, "freeze did not retain a tail");

    std::vector<Stereo> extra (rate, { 1.0f, -1.0f });
    double first = 0.0, last = 0.0, peak = 0.0;
    for (int second = 0; second < 60; ++second)
    {
        frozen.smear = second % 2 == 0 ? 0.1f : 1.0f;
        reference.setSettings (frozen);
        injected.setSettings (frozen);
        reference.process (signal.data(), a.data(), a.size());
        injected.process (extra.data(), b.data(), b.size());
        for (std::size_t i = 0; i < a.size(); ++i)
        {
            expect (a[i].left == b[i].left && a[i].right == b[i].right, "settled freeze admitted new input");
            expect (std::isfinite (a[i].left) && std::isfinite (a[i].right)
                    && std::abs (a[i].left) <= 1.0f && std::abs (a[i].right) <= 1.0f, "unsafe dynamic freeze");
            peak = std::max ({ peak, std::abs (static_cast<double> (a[i].left)), std::abs (static_cast<double> (a[i].right)) });
        }
        if (second == 0)
            first = energy (a);
        if (second == 59)
            last = energy (a);
    }
    expect (last > first * 0.01 && last < first * 8.0, "frozen output energy left the 60-second test envelope");
    std::cout << "60-second dynamic freeze peak " << peak << ", energy ratio " << last / first << '\n';

    reference.setSettings (Settings { .time = 0.25f, .mix = 1.0f });
    for (int second = 0; second < 4; ++second)
        reference.process (signal.data(), a.data(), a.size());
    expect (energy (a) < 1.0e-10, "released freeze did not decay");
}
