#pragma once

#include <cmath>

namespace dsp
{
class OutputGain
{
public:
    static constexpr double smoothingSeconds = 0.020;

    void prepare (double sampleRate, float gainDb) noexcept
    {
        rampLength = static_cast<int> (std::lround (sampleRate * smoothingSeconds));
        targetDb = gainDb;
        current = target = toLinear (gainDb);
        remaining = 0;
    }

    void process (const float* inputLeft, const float* inputRight,
                  float* outputLeft, float* outputRight, int samples, float gainDb) noexcept
    {
        if (gainDb < targetDb || gainDb > targetDb)
        {
            targetDb = gainDb;
            target = toLinear (gainDb);
            remaining = rampLength;
            if (remaining > 0)
                step = (target - current) / static_cast<float> (remaining);
            else
                current = target;
        }

        for (int i = 0; i < samples; ++i)
        {
            if (remaining > 0)
            {
                --remaining;
                current = remaining == 0 ? target : current + step;
            }

            const auto left = inputLeft[i];
            const auto right = inputRight[i];
            outputLeft[i] = left * current;
            outputRight[i] = right * current;
        }
    }

private:
    static float toLinear (float db) noexcept
    {
        return std::pow (10.0f, db / 20.0f);
    }

    float current = 1.0f;
    float target = 1.0f;
    float targetDb = 0.0f;
    float step = 0.0f;
    int rampLength = 0;
    int remaining = 0;
};
}
