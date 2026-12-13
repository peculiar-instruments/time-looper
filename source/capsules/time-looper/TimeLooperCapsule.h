#pragma once

#include "Looper.h"
#include "Parameters.h"
#include "WetDelay.h"
#include "ReverbSlot.h"
#include "reverbs/ReverbTypes.h"
#include "WetSlip.h"
#include <array>
#include <string_view>

namespace timelooper
{
// The Clock step table: the pedal's 11 internal sample rates, octaves and fifths
// from 2 to 64 kHz (MIDI manual p. 8). Measured demos suggest the real rates are
// these scaled by about 0.977 (top step nearer 62.5 kHz); that is one constant.
inline constexpr std::array<double, 11> clockStepsKHz { 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0 };
inline constexpr double clockScale = 62.5 / 64.0;

// MIDI CC ranges (MIDI manual p. 8): the highest CC value of each Clock step, 2k to 64k, and of
// each Ramp Shape (CC25: Triangle, Square, Sine, Random, Smooth Random).
inline constexpr std::array<int, 11> clockCcTops { 4, 15, 28, 40, 53, 69, 83, 95, 109, 121, 127 };
inline constexpr std::array<int, 5> rampShapeCcTops { 14, 54, 80, 126, 127 };

inline double clockStepHz (int step) noexcept
{
    const auto index = static_cast<std::size_t> (std::clamp (step, 0, static_cast<int> (clockStepsKHz.size()) - 1));
    return clockStepsKHz[index] * 1000.0 * clockScale;
}

// The nominal rate (as the steps are named) at a Clock position 0..10 that may fall between
// steps, for Smooth. Between two steps the rate moves geometrically, so a sweep is an even
// glide in pitch, and every whole position is exactly its step.
inline double clockNominalKHz (double position) noexcept
{
    const auto last = static_cast<int> (clockStepsKHz.size()) - 1;
    const auto p = std::clamp (position, 0.0, static_cast<double> (last));
    const auto below = std::min (static_cast<int> (p), last - 1);
    const auto fraction = p - static_cast<double> (below);
    const auto low = clockStepsKHz[static_cast<std::size_t> (below)];
    const auto high = clockStepsKHz[static_cast<std::size_t> (below + 1)];
    return low * std::pow (high / low, fraction);
}

#if TIMELOOPER_TUNING
// The Reverb selector's positions must be the slot's reverbs, in the same order.
static_assert (param::tuneReverb.count == static_cast<int> (ReverbSlot::count));
static_assert ([] {
    for (std::size_t i = 0; i < ReverbSlot::count; ++i)
        if (std::string_view (param::tuneReverb.labels[i]) != std::string_view (ReverbSlot::names[i]))
            return false;
    return true;
}());
static_assert (param::tuneReverbType.count == static_cast<int> (reverbtype::count));
static_assert (param::tuneReverbType.defaultIndex == static_cast<int> (reverbtype::defaultType));
static_assert ([] {
    for (std::size_t i = 0; i < reverbtype::count; ++i)
        if (std::string_view (param::tuneReverbType.labels[i]) != std::string_view (reverbtype::names[i]))
            return false;
    return true;
}());
#endif

enum class WetMode { reverb = 0, delay = 1, slip = 2 };
enum class Routing { input = 0, loop = 1, both = 2 };

struct Settings
{
    WetMode wetMode = WetMode::reverb;
    std::size_t reverbAlgorithm = ReverbSlot::defaultAlgorithm;   // listening build only (issue #34)
    std::size_t reverbType = reverbtype::defaultType;             // listening build only
    reverbtype::Knobs reverbKnobs;                                // listening build only
    SlotVoicing reverbVoicing;                                    // default: the reverb as it is
    float wetTime = 0.5f;
    float wetModify = 0.5f;
    bool wetFreeze = false;
    Routing routing = Routing::input;
    bool loopOn = false;
    bool loopOverdub = false;
    float loopFade = 1.0f;
    float fadeFloorDb = Looper::defaultFloorDb;   // set by the prototype Tuning panel
    bool loopNoDub = false;
    float loopLength = 0.5f;
    LoopMode loopMode = LoopMode::tape;
    float loopModify = 0.69f;
    bool loopHalf = false;
    bool wetOn = true;
    bool trails = false;
    float tone = 1.0f;
    float balance = 0.5f;
    float direct = 0.0f;
    bool smooth = false;
    bool wetSpread = false;    // Spread, on the channels Spread Solo picks
    bool loopSpread = false;
    float stereoWidth = 0.5f;
    float rampSpeed = 0.5f;    // for the readouts; the engine runs the ramp
    float rampShape = 0.0f;
};

// Tone (pedal hidden option, p. 15): a simple hi-cut on the wet, two one-pole lowpasses in
// the tick domain, so like everything else its corner follows Clock. 100% is no filter at
// all; the curve is a first guess, to settle by ear.
class WetTone
{
public:
    static float coefficientFor (float tone) noexcept
    {
        const auto closed = 1.0f - std::clamp (tone, 0.0f, 1.0f);
        return std::exp2 (-6.0f * closed * std::sqrt (closed));
    }

    void reset (float tone) noexcept
    {
        coefficient = coefficientFor (tone);
        l1 = l2 = r1 = r2 = 0.0f;
    }

    void process (float tone, float& left, float& right) noexcept
    {
        coefficient += 0.002f * (coefficientFor (tone) - coefficient);
        if (coefficient >= 0.9999f)
        {
            l1 = l2 = left;
            r1 = r2 = right;
            return;
        }
        l1 += coefficient * (left - l1);
        l2 += coefficient * (l1 - l2);
        r1 += coefficient * (right - r1);
        r2 += coefficient * (r1 - r2);
        left = l2;
        right = r2;
    }

private:
    float coefficient = 1.0f;
    float l1 = 0.0f, l2 = 0.0f, r1 = 0.0f, r2 = 0.0f;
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
        // Switch order as on the pedal (p. 40): input only, input + loop, loop only.
        settings.routing = route == 1 ? Routing::both : route == 2 ? Routing::loop : Routing::input;
        settings.loopOn = get (param::loopOn) > 0.5f;
        settings.loopOverdub = get (param::loopOverdub) > 0.5f;
        settings.loopFade = get (param::loopFade) / 100.0f;
        settings.loopNoDub = get (param::loopNoDub) > 0.5f;
#if TIMELOOPER_TUNING
        settings.fadeFloorDb = get (param::tuneFadeFloor);
        settings.reverbAlgorithm = static_cast<std::size_t> (std::max (0, index (param::tuneReverb)));
        settings.reverbType = static_cast<std::size_t> (std::clamp (index (param::tuneReverbType), 0, static_cast<int> (reverbtype::count) - 1));
        settings.reverbKnobs = { get (param::tuneReverbSize) / 100.0f, get (param::tuneReverbDecay) / 100.0f, get (param::tuneReverbPreDelay) / 100.0f,
                                 get (param::tuneReverbHighCut) / 100.0f, get (param::tuneReverbDiffusion) / 100.0f };
        settings.reverbVoicing = reverbtype::voicing (settings.reverbType, settings.reverbKnobs);
#endif
        settings.loopLength = get (param::loopLength) / 100.0f;
        const auto loop = index (param::loopMode);
        settings.loopMode = loop == 0 ? LoopMode::env : loop == 2 ? LoopMode::stretch : LoopMode::tape;
        settings.loopModify = get (param::loopModify) / 100.0f;
        settings.loopHalf = get (param::loopHalf) > 0.5f;
        settings.wetOn = get (param::wetOn) > 0.5f;
        settings.trails = get (param::trails) > 0.5f;
        settings.tone = get (param::tone) / 100.0f;
        settings.balance = get (param::levelBalance) / 100.0f;
        settings.direct = get (param::directLoop) / 100.0f;
        settings.smooth = get (param::smooth) > 0.5f;
        const auto spreadOn = get (param::spread) > 0.5f;
        const auto solo = index (param::spreadSolo);   // 0 wet only, 1 both, 2 loop only
        settings.wetSpread = spreadOn && solo != 2;
        settings.loopSpread = spreadOn && solo != 0;
        settings.stereoWidth = get (param::stereoWidth) / 100.0f;
        settings.rampSpeed = get (param::rampSpeed) / 100.0f;
        settings.rampShape = get (param::rampShape) / 100.0f;
        return settings;
    }

    // Clock: the nearest of the 11 steps, or anywhere between them with Smooth on.
    template <typename Get>
    static double tickRate (Get&& get) noexcept
    {
        return tickRateAt (static_cast<double> (get (param::clock)), get (param::smooth) > 0.5f);
    }

    static double tickRateAt (double position, bool smooth) noexcept
    {
        if (smooth)
            return clockNominalKHz (position) * 1000.0 * clockScale;
        return clockStepHz (static_cast<int> (std::lround (position)));
    }

    // Ramping (pedal pp. 46-47): which knobs bounce, and how. The engine's ramp generator
    // gives the bounce position (0 = the knob's setting, 1 = the far end of its range).
    struct RampSettings
    {
        bool clock = false;
        bool mix = false;
        bool sweepTop = false;
        float speed = 0.5f;
        float shape = 0.0f;
        bool any() const noexcept { return clock || mix; }
    };

    template <typename Get>
    static RampSettings ramp (Get&& get) noexcept
    {
        return { get (param::rampClock) > 0.5f, get (param::rampMix) > 0.5f, get (param::rampSweepTop) > 0.5f,
                 get (param::rampSpeed) / 100.0f, get (param::rampShape) / 100.0f };
    }

    // A knob's value while it bounces. Sweep Top: between the bottom of its range and the
    // knob. Otherwise (the pedal's default): between the knob and the top. With Clock near
    // the top and Sweep off, that is the chorus and vibrato of a bounce just below the top.
    static float bounce (float knob, float lowest, float highest, float position, bool sweepTop) noexcept
    {
        const auto farEnd = sweepTop ? lowest : highest;
        return knob + position * (farEnd - knob);
    }

    template <typename Get>
    static float mix (Get&& get) noexcept
    {
        return std::clamp (get (param::mix) / 100.0f, 0.0f, 1.0f);
    }

    // Dry Kill (pedal dip switch, p. 45): the level of the clean signal at the output, 0 or 1.
    template <typename Get>
    static float dryLevel (Get&& get) noexcept
    {
        return get (param::dryKill) > 0.5f ? 0.0f : 1.0f;
    }

    // Level Balance (p. 16): wet and loop are both at unity at noon; turning one way fades
    // the other out.
    static void balanceGains (float balance, float& wet, float& loop) noexcept
    {
        wet = std::clamp (2.0f * (1.0f - balance), 0.0f, 1.0f);
        loop = std::clamp (2.0f * balance, 0.0f, 1.0f);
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
        loopLength = settings.loopLength;
        looper.setLength (loopLength);
        inputSend = target (Routing::input, true);
        loopSend = target (Routing::input, false);
        lastWetLeft = lastWetRight = 0.0f;
        wetInGain = wetOutGain = settings.wetOn ? 1.0f : 0.0f;
        wetSilenced = !settings.wetOn;
        tone.reset (settings.tone);
        balance = settings.balance;
        direct = settings.direct;
        pushWet();
    }

    void set (const Settings& newSettings) noexcept
    {
        settings = newSettings;
        requested = settings.wetMode;
        looper.set (settings.loopOn, settings.loopMode, settings.loopModify);
        looper.setOverdub (settings.loopOverdub);
        looper.setFade (settings.loopFade, settings.loopNoDub, settings.fadeFloorDb);
        looper.setHalf (settings.loopHalf);
        looper.setSpread (settings.loopSpread);
        delay.setSpread (settings.wetSpread, settings.stereoWidth);
        reverb.setSpread (settings.wetSpread, settings.stereoWidth);
        reverb.select (settings.reverbAlgorithm);
        reverb.setVoicing (settings.reverbVoicing);
        slip.setSpread (settings.wetSpread, settings.stereoWidth);
    }

    bool isLoopWaiting() const noexcept { return looper.isWaiting(); }

    // The loop window in the UI: see Looper::scanDisplay. Audio thread.
    void scanLoopDisplay (int budget) noexcept { looper.scanDisplay (budget); }
    // Any thread.
    const Looper::Display& loopDisplay() const noexcept { return looper.display(); }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        // Time, Modify and Length glide per tick instead of stepping once per host block.
        time += smoothing * (settings.wetTime - time);
        modify += smoothing * (settings.wetModify - modify);
        loopLength += smoothing * (settings.loopLength - loopLength);
        pushWet();
        looper.setLength (loopLength);

        // While bypassed, the looper records what the wet channel produces as well as the
        // input, whatever the routing (pedal p. 41): play through Reverb, engage the loop,
        // and the ambience is in it. The wet is one tick old, so loop -> wet -> loop is never
        // a same-tick cycle. Env still listens to the input alone.
        float loopLeft = 0.0f, loopRight = 0.0f;
        looper.tick (inLeft + lastWetLeft, inRight + lastWetRight, inLeft, inRight, loopLeft, loopRight);

        // Routing only applies while both channels are on (pedal p. 8, p. 40): with the loop
        // not playing, the wet hears the input, and with the wet off the loop is heard
        // directly. Sends crossfade, so switching never clicks.
        const auto routing = looper.isPlaying() && settings.wetOn ? settings.routing : Routing::input;
        inputSend = approach (inputSend, target (routing, true));
        loopSend = approach (loopSend, target (routing, false));
        // Wet on/off (left footswitch). Off, nothing new goes in. With Trails the tail rings
        // out; without, the wet fades out in a few ms and is then cleared a chunk per tick,
        // so switching it back on never brings back an old tail.
        wetInGain = approach (wetInGain, settings.wetOn ? 1.0f : 0.0f);
        wetOutGain = approach (wetOutGain, settings.wetOn || settings.trails ? 1.0f : 0.0f);
        const auto wetInLeft = wetInGain * (inputSend * inLeft + loopSend * loopLeft);
        const auto wetInRight = wetInGain * (inputSend * inRight + loopSend * loopRight);

        // Switching wet mode fades the wet out, swaps, and fades back in.
        // The mode that stops is then cleared a chunk per tick, so its old tail
        // never comes back when you switch to it again.
        if (requested != active)
        {
            modeGain = std::max (0.0f, modeGain - fadeStep);
            // Switched back before the new mode's old tail was cleared: stay silent until
            // the chunked clear below finishes it (a few ms at most), rather than clearing
            // it all in one tick and spiking the CPU in one audio callback.
            if (modeGain <= 0.0f && clearDone (requested))
            {
                startClear (active);
                active = requested;
            }
        }
        else if (modeGain < 1.0f)
        {
            modeGain = std::min (1.0f, modeGain + fadeStep);
        }

        for (const auto mode : { WetMode::reverb, WetMode::delay, WetMode::slip })
            if (mode != active)
                clearStep (mode);

        if (!wetSilenced && wetOutGain <= 0.0f)
        {
            wetSilenced = true;
            startClear (active);
        }
        if (wetSilenced)
        {
            clearStep (active);
            // Back on: stay silent until the clear has finished (a few ms at most).
            if (wetOutGain > 0.0f && clearDone (active))
                wetSilenced = false;
            wetOutGain = wetSilenced ? 0.0f : wetOutGain;
        }

        float wetLeft = 0.0f, wetRight = 0.0f;
        if (!wetSilenced)
        {
            switch (active)
            {
                case WetMode::delay: delay.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
                case WetMode::slip: slip.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
                case WetMode::reverb: reverb.tick (wetInLeft, wetInRight, wetLeft, wetRight); break;
            }
            tone.process (settings.tone, wetLeft, wetRight);
        }

        // Soft clip: close to linear at musical levels, holds the wet under 0 dBFS.
        lastWetLeft = wetOutGain * modeGain * softClip (wetLeft);
        lastWetRight = wetOutGain * modeGain * softClip (wetRight);

        // A loop routed into the wet is heard only through it: "100% wet" (pedal p. 41),
        // unless Direct blends some clean loop back in. The direct loop fades with the send,
        // so routing changes still crossfade.
        balance = glide (balance, settings.balance);
        direct = glide (direct, settings.direct);
        float wetLevel = 1.0f, loopLevel = 1.0f;
        balanceGains (balance, wetLevel, loopLevel);
        const auto heardLoop = loopLevel * ((1.0f - loopSend) + direct * loopSend);
        outLeft = wetLevel * lastWetLeft + heardLoop * loopLeft;
        outRight = wetLevel * lastWetRight + heardLoop * loopRight;
    }

private:
    static float target (Routing routing, bool input) noexcept
    {
        if (input)
            return routing == Routing::loop ? 0.0f : 1.0f;
        return routing == Routing::input ? 0.0f : 1.0f;
    }

    // A per-tick glide that lands exactly on its goal (a plain one-pole stalls a hair short
    // in float, which would leave the far end of Balance or Direct not quite silent).
    static float glide (float value, float goal) noexcept
    {
        const auto next = value + smoothing * (goal - value);
        return std::abs (goal - next) < 1.0e-4f ? goal : next;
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

    bool clearDone (WetMode mode) const noexcept
    {
        switch (mode)
        {
            case WetMode::delay: return delay.clearDone();
            case WetMode::slip: return slip.clearDone();
            case WetMode::reverb: return reverb.clearDone();
        }
        return true;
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
    ReverbSlot reverb;
    WetSlip slip;
    WetMode requested = WetMode::reverb;
    WetMode active = WetMode::reverb;
    float loopLength = 0.5f;
    float lastWetLeft = 0.0f, lastWetRight = 0.0f;
    float modeGain = 1.0f;
    float time = 0.5f;
    float modify = 0.5f;
    float inputSend = 1.0f;
    float loopSend = 0.0f;
    float wetInGain = 1.0f;
    float wetOutGain = 1.0f;
    bool wetSilenced = false;
    WetTone tone;
    float balance = 0.5f;
    float direct = 0.0f;
};
}
