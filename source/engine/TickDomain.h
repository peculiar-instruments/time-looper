#pragma once

#include "TickClock.h"
#include <algorithm>

namespace engine
{
// Runs a capsule inside the tick domain and mixes it back with the dry signal.
//
// Sound enters and leaves the tick domain by sample-and-hold with no filters: the
// input sample is held for every tick that falls in it, and the output holds the
// last tick's value. That missing filter is the aliased crunch at low Clock.
// The dry signal never enters the tick domain, so it is never delayed (latency 0).
class TickDomain
{
public:
    void prepare (double hostSampleRate, float mix, float dryLevel = 1.0f) noexcept
    {
        dryNow = dryLevel;
        clock.prepare (hostSampleRate);
        heldLeft = heldRight = 0.0f;
        mixStep = static_cast<float> (1.0 / (0.020 * (hostSampleRate > 0.0 ? hostSampleRate : 48000.0)));
        mixNow = mix;
        mixGains (mixNow, dryGain, wetGain);
    }

    void setTickRate (double ticksPerSecond) noexcept { clock.setTickRate (ticksPerSecond); }

    // Mix law: the dry stays at unity up to noon while the effect rises to full,
    // then the dry fades out. Both are at unity at 50%. A choice to confirm by ear.
    static void mixGains (float mix, float& dry, float& wet) noexcept
    {
        dry = std::clamp (2.0f * (1.0f - mix), 0.0f, 1.0f);
        wet = std::clamp (2.0f * mix, 0.0f, 1.0f);
    }

    // Capsule needs: void tick (float inL, float inR, float& outL, float& outR) noexcept
    template <typename Capsule>
    void process (Capsule& capsule, const float* inLeft, const float* inRight,
                  float* outLeft, float* outRight, int samples, float mixTarget, float dryTarget = 1.0f) noexcept
    {
        for (int i = 0; i < samples; ++i)
        {
            const auto left = inLeft[i];
            const auto right = inRight[i];

            for (auto due = clock.advance(); due > 0; --due)
                capsule.tick (left, right, heldLeft, heldRight);

            if (mixNow < mixTarget || mixNow > mixTarget)
            {
                mixNow = mixNow < mixTarget ? std::min (mixTarget, mixNow + mixStep) : std::max (mixTarget, mixNow - mixStep);
                mixGains (mixNow, dryGain, wetGain);
            }

            // Dry Kill takes the clean signal out over the same 20 ms as a Mix move.
            if (dryNow < dryTarget || dryNow > dryTarget)
                dryNow = dryNow < dryTarget ? std::min (dryTarget, dryNow + mixStep) : std::max (dryTarget, dryNow - mixStep);

            outLeft[i] = dryNow * dryGain * left + wetGain * heldLeft;
            outRight[i] = dryNow * dryGain * right + wetGain * heldRight;
        }
    }

private:
    TickClock clock;
    float heldLeft = 0.0f;
    float heldRight = 0.0f;
    float mixNow = 0.0f;
    float mixStep = 0.0f;
    float dryGain = 1.0f;
    float dryNow = 1.0f;
    float wetGain = 0.0f;
};
}
