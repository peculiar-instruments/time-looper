#pragma once

#include "Looper.h"
#include "Parameters.h"
#include "WetDelay.h"
#include "WetReverb.h"
#include "WetSlip.h"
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

enum class WetMode { reverb = 0, delay = 1, slip = 2 };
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
    LoopMode loopMode = LoopMode::tape;
    int stretch = 8;
    float envSensitivity = 0.5f;
};

// Everything that runs inside the tick domain. tick() runs once per Clock tick and
// never allocates: all buffers are sized in ticks and allocated in the constructors,
// so they do not depend on the host sample rate.
class Capsule
{
public:
    static constexpr float fadeStep = 1.0f / 256.0f;     // mode and routing crossfades
    static constexpr float smoothing = 1.0f / 512.0f;    // Time and Modify glide per tick

    // Reads this capsule's settings through `get`, which maps a parameter from
    // Parameters.h to its current value. Keeps the parameter table with the capsule.
    template <typename Get>
    static Settings read (Get&& get) noexcept
    {
        const auto index = [&] (const auto& p) { return static_cast<int> (std::lround (get (p))); };
        Settings settings;
        const auto mode = index (param::wetMode);
        settings.wetMode = mode == 1 ? WetMode::delay : mode == 2 ? WetMode::slip : WetMode::reverb;
        settings.wetTime = get (param::wetTime) / 100.0f;
        settings.wetModify = get (param::wetModify) / 100.0f;
        settings.wetFreeze = get (param::wetFreeze) > 0.5f;
        const auto route = index (param::routing);
        settings.routing = route == 1 ? Routing::loop : route == 2 ? Routing::both : Routing::input;
        settings.loopOn = get (param::loopOn) > 0.5f;
        settings.loopLength = get (param::loopLength) / 100.0f;
        settings.loopSpeed = index (param::loopSpeed);
        const auto loop = index (param::loopMode);
        settings.loopMode = loop == 1 ? LoopMode::stretch : loop == 2 ? LoopMode::env : LoopMode::tape;
        settings.stretch = index (param::stretch);
        settings.envSensitivity = get (param::envSensitivity) / 100.0f;
        return settings;
    }

    template <typename Get>
    static double tickRate (Get&& get) noexcept
    {
        return clockStepHz (static_cast<int> (std::lround (get (param::clock))));
    }

    template <typename Get>
    static float mix (Get&& get) noexcept
    {
        return std::clamp (get (param::mix) / 100.0f, 0.0f, 1.0f);
    }

    // Call after set(): starts from the current settings with no glides.
    void reset() noexcept
    {
        looper.reset();
        delay.reset();
        reverb.reset();
        slip.reset();
        active = requested;
        modeGain = 1.0f;
        time = settings.wetTime;
        modify = settings.wetModify;
        inputSend = target (settings.routing, true);
        loopSend = target (settings.routing, false);
        pushWet();
    }

    void set (const Settings& newSettings) noexcept
    {
        settings = newSettings;
        requested = settings.wetMode;
        looper.set (settings.loopOn, settings.loopLength, settings.loopSpeed, settings.loopMode, settings.stretch, settings.envSensitivity);
    }

    bool isLoopWaiting() const noexcept { return looper.isWaiting(); }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        // Time and Modify glide per tick instead of stepping once per host block.
        time += smoothing * (settings.wetTime - time);
        modify += smoothing * (settings.wetModify - modify);
        pushWet();

        float loopLeft = 0.0f, loopRight = 0.0f;
        looper.tick (inLeft, inRight, loopLeft, loopRight);

        // Routing crossfades its sends so switching never clicks into the effect.
        inputSend = approach (inputSend, target (settings.routing, true));
        loopSend = approach (loopSend, target (settings.routing, false));
        const auto wetInLeft = inputSend * inLeft + loopSend * loopLeft;
        const auto wetInRight = inputSend * inRight + loopSend * loopRight;

        // Switching wet mode fades the wet out, swaps, and fades back in.
        // The mode that stops is then cleared a chunk per tick, so its old tail
        // never comes back when you switch to it again.
        if (requested != active)
        {
            modeGain -= fadeStep;
            if (modeGain <= 0.0f)
            {
                modeGain = 0.0f;
                startClear (active);
                active = requested;
                // Rare: switched back before the clear finished. Finish it now.
                while (!clearStep (active)) {}
            }
        }
        else if (modeGain < 1.0f)
        {
            modeGain = std::min (1.0f, modeGain + fadeStep);
        }

        for (const auto mode : { WetMode::reverb, WetMode::delay, WetMode::slip })
            if (mode != active)
                clearStep (mode);

        float wetLeft = 0.0f, wetRight = 0.0f;
        switch (active)
        {
            case WetMode::delay: delay.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
            case WetMode::slip: slip.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
            case WetMode::reverb: reverb.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
        }

        // Soft clip: close to linear at musical levels, holds the wet under 0 dBFS.
        outLeft = modeGain * softClip (wetLeft) + loopLeft;
        outRight = modeGain * softClip (wetRight) + loopRight;
    }

private:
    static float target (Routing routing, bool input) noexcept
    {
        if (input)
            return routing == Routing::loop ? 0.0f : 1.0f;
        return routing == Routing::input ? 0.0f : 1.0f;
    }

    static float approach (float value, float goal) noexcept
    {
        return value < goal ? std::min (goal, value + fadeStep) : std::max (goal, value - fadeStep);
    }

    void pushWet() noexcept
    {
        delay.set (time, modify, settings.wetFreeze);
        reverb.set (time, modify, settings.wetFreeze);
        slip.set (time, modify, settings.wetFreeze);
    }

    void startClear (WetMode mode) noexcept
    {
        switch (mode)
        {
            case WetMode::delay: delay.startClear(); break;
            case WetMode::slip: slip.startClear(); break;
            case WetMode::reverb: reverb.startClear(); break;
        }
    }

    bool clearStep (WetMode mode) noexcept
    {
        switch (mode)
        {
            case WetMode::delay: return delay.clearStep();
            case WetMode::slip: return slip.clearStep();
            case WetMode::reverb: return reverb.clearStep();
        }
        return true;
    }

    Settings settings;
    Looper looper;
    WetDelay delay;
    WetReverb reverb;
    WetSlip slip;
    WetMode requested = WetMode::reverb;
    WetMode active = WetMode::reverb;
    float modeGain = 1.0f;
    float time = 0.5f;
    float modify = 0.5f;
    float inputSend = 1.0f;
    float loopSend = 0.0f;
};
}
