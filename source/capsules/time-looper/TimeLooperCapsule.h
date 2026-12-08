#pragma once

#include "Looper.h"
#include "WetDelay.h"
#include "WetReverb.h"
#include <array>

namespace timelooper
{
// The Clock step table: the pedal's 11 internal sample rates, octaves and fifths
// from 2 to 64 kHz (MIDI manual p. 8). Measured demos suggest the real rates are
// these scaled by about 0.977 (top step nearer 62.5 kHz); that is one constant.
inline constexpr std::array<double, 11> clockStepsKHz { 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0 };
inline constexpr double clockScale = 62.5 / 64.0;

inline double clockStepHz (int step) noexcept
{
    const auto index = static_cast<std::size_t> (std::clamp (step, 0, static_cast<int> (clockStepsKHz.size()) - 1));
    return clockStepsKHz[index] * 1000.0 * clockScale;
}

enum class WetMode { reverb = 0, delay = 1 };
enum class Routing { input = 0, loop = 1, both = 2 };

struct Settings
{
    WetMode wetMode = WetMode::reverb;
    float wetTime = 0.5f;
    float wetModify = 0.5f;
    bool wetFreeze = false;
    Routing routing = Routing::input;
    bool loopOn = false;
    float loopLength = 0.5f;
    int loopSpeed = 5;
};

// Everything that runs inside the tick domain. tick() runs once per Clock tick and
// never allocates: all buffers are sized in ticks and allocated in the constructors,
// so they do not depend on the host sample rate.
class Capsule
{
public:
    static constexpr float modeFadeStep = 1.0f / 256.0f;

    void reset() noexcept
    {
        looper.reset();
        delay.reset();
        reverb.reset();
        active = requested;
        modeGain = 1.0f;
    }

    void set (const Settings& settings) noexcept
    {
        requested = settings.wetMode;
        routing = settings.routing;
        looper.set (settings.loopOn, settings.loopLength, settings.loopSpeed);
        delay.set (settings.wetTime, settings.wetModify, settings.wetFreeze);
        reverb.set (settings.wetTime, settings.wetModify, settings.wetFreeze);
    }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        float loopLeft = 0.0f, loopRight = 0.0f;
        looper.tick (inLeft, inRight, loopLeft, loopRight);

        float wetInLeft = inLeft, wetInRight = inRight;
        if (routing == Routing::loop)
        {
            wetInLeft = loopLeft;
            wetInRight = loopRight;
        }
        else if (routing == Routing::both)
        {
            wetInLeft += loopLeft;
            wetInRight += loopRight;
        }

        // Switching Reverb/Delay fades the wet out, swaps, and fades back in.
        if (requested != active)
        {
            modeGain -= modeFadeStep;
            if (modeGain <= 0.0f)
            {
                modeGain = 0.0f;
                active = requested;
            }
        }
        else if (modeGain < 1.0f)
        {
            modeGain = std::min (1.0f, modeGain + modeFadeStep);
        }

        float wetLeft = 0.0f, wetRight = 0.0f;
        if (active == WetMode::delay)
            delay.tick (wetInLeft, wetInRight, wetLeft, wetRight);
        else
            reverb.tick (wetInLeft, wetInRight, wetLeft, wetRight);

        outLeft = modeGain * wetLeft + loopLeft;
        outRight = modeGain * wetRight + loopRight;
    }

private:
    Looper looper;
    WetDelay delay;
    WetReverb reverb;
    WetMode requested = WetMode::reverb;
    WetMode active = WetMode::reverb;
    Routing routing = Routing::input;
    float modeGain = 1.0f;
};
}
