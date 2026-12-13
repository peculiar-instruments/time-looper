#pragma once

#include "../../engine/Ramp.h"
#include "TimeLooperCapsule.h"
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace timelooper
{
// What a knob currently sets, in real units, for the UI readout: delay time, Slip window,
// reverb decay, loop length and slice in ms or s at the current Clock; feedback, smear and
// sensitivity in %; Slip and loop speeds by name. Uses the same mapping functions as the
// DSP, so the readout can't drift from the sound.
//
// Message thread only (builds a string). Returns an empty string for a parameter it does
// not describe, and the UI then keeps its own readout.
namespace readout
{
static_assert (Looper::speedNames.size() == Looper::speeds.size());
static_assert (Looper::stretchNames.size() == Looper::stretchRates.size());
static_assert (Looper::speedZoneTops.size() == Looper::speeds.size());
static_assert (Looper::stretchZoneTops.size() == Looper::stretchRates.size());

inline std::string seconds (double ticks, double tickHz)
{
    const auto s = ticks / tickHz;
    char text[32];
    if (s >= 10.0)
        std::snprintf (text, sizeof (text), "%.1f s", s);
    else if (s >= 1.0)
        std::snprintf (text, sizeof (text), "%.2f s", s);
    else if (s >= 0.01)
        std::snprintf (text, sizeof (text), "%.0f ms", s * 1000.0);
    else
        std::snprintf (text, sizeof (text), "%.1f ms", s * 1000.0);
    return text;
}

inline std::string percent (const char* prefix, float amount)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%s%.0f%%", prefix, static_cast<double> (amount) * 100.0);
    return text;
}

inline std::string decibels (const char* prefix, float gain)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%s%.0f dB", prefix, 20.0 * std::log10 (std::max (static_cast<double> (gain), 1.0e-6)));
    return text;
}

inline std::string describe (std::string_view id, const Settings& s, double tickHz)
{
    if (id == param::rampSpeed.id)
    {
        const auto hz = engine::Ramp::hzFor (s.rampSpeed);
        char text[32];
        if (hz >= 1.0)
            std::snprintf (text, sizeof (text), "%.1f Hz", hz);
        else
            std::snprintf (text, sizeof (text), "%.1f s", 1.0 / hz);
        return text;
    }
    if (id == param::rampShape.id)
    {
        // A whole shape by name, or the two it is morphing between.
        const auto& names = engine::Ramp::shapeNames;
        const auto position = s.rampShape * static_cast<float> (names.size() - 1);
        const auto nearest = static_cast<std::size_t> (std::lround (position));
        if (std::abs (position - static_cast<float> (nearest)) < 0.12f)
            return names[nearest];
        const auto below = static_cast<std::size_t> (position);
        return std::string (names[below]) + " > " + names[below + 1];
    }
    // With Smooth on, Clock can sit between its named steps: show the rate itself.
    if (id == param::clock.id)
    {
        if (!s.smooth)
            return {};
        const auto kHz = tickHz / (1000.0 * clockScale);
        char text[32];
        std::snprintf (text, sizeof (text), kHz >= 10.0 ? "%.1f kHz" : "%.2f kHz", kHz);
        return text;
    }
    if (id == param::tone.id)
    {
        // Corner of each one-pole stage, at the current Clock.
        const auto a = static_cast<double> (WetTone::coefficientFor (s.tone));
        if (a >= 0.9999)
            return "Open";
        const auto hz = -std::log (1.0 - a) * tickHz / (2.0 * 3.14159265358979323846);
        char text[32];
        if (hz >= 1000.0)
            std::snprintf (text, sizeof (text), "%.1f kHz", hz / 1000.0);
        else
            std::snprintf (text, sizeof (text), "%.0f Hz", hz);
        return text;
    }
    if (id == param::levelBalance.id)
    {
        float wet = 1.0f, loop = 1.0f;
        Capsule::balanceGains (s.balance, wet, loop);
        if (wet >= 0.999f && loop >= 0.999f)
            return "Even";
        if (loop <= 0.0f)
            return "Wet only";
        if (wet <= 0.0f)
            return "Loop only";
        return wet < 1.0f ? decibels ("Wet ", wet) : decibels ("Loop ", loop);
    }
    if (id == param::directLoop.id)
    {
        if (s.direct <= 0.0f)
            return "None";
        if (s.direct >= 0.999f)
            return "Unity";
        return decibels ("", s.direct);
    }
    if (id == param::wetTime.id)
    {
        switch (s.wetMode)
        {
            case WetMode::delay: return seconds (WetDelay::ticksFor (s.wetTime), tickHz);
            case WetMode::slip: return seconds (WetSlip::windowFor (s.wetTime), tickHz);
            case WetMode::reverb: return "~" + seconds (ReverbSlot::decayTicksFor (s.reverbAlgorithm, s.wetTime) * static_cast<double> (s.reverbVoicing.reverb.decay), tickHz);
        }
    }
    if (id == param::wetModify.id)
    {
        switch (s.wetMode)
        {
            case WetMode::delay: return s.wetModify >= 0.995f ? "FB hold" : percent ("FB ", s.wetModify);
            case WetMode::reverb: return percent ("Smear ", s.wetModify);
            case WetMode::slip:
            {
                const auto st = WetSlip::semitonesFor (s.wetModify);
                char text[32];
                std::snprintf (text, sizeof (text), "%s %+d st", WetSlip::speedFor (s.wetModify) < 0.0f ? "Rev" : "Fwd", st);
                return text;
            }
        }
    }
    if (id == param::loopLength.id)
    {
        const auto length = Looper::lengthFor (s.loopLength, Looper::capacityFor (s.loopHalf));
        if (s.loopMode == LoopMode::tape)
            return seconds (length, tickHz);
        return "Slice " + seconds (Looper::sliceFor (length), tickHz);
    }
    if (id == param::loopFade.id)
    {
        if (s.loopFade >= 0.995f)
            return "No fade";
        char text[32];
        std::snprintf (text, sizeof (text), "%.1f dB/pass", 20.0 * std::log10 (static_cast<double> (Looper::keepFor (s.loopFade, s.fadeFloorDb))));
        return text;
    }
#if TIMELOOPER_TUNING
    if (id == param::tuneFadeFloor.id)
    {
        char text[32];
        std::snprintf (text, sizeof (text), "%.1f dB/pass", static_cast<double> (s.fadeFloorDb));
        return text;
    }
    // Reverb voicing knobs: what the loaded reverb now does, in real units at this Clock
    // (the type's own at 12 o'clock).
    {
        const auto& v = s.reverbVoicing.reverb;
        char text[32];
        // Size: the room whose echo paths match the reverb's longest delay, at 343 m/s.
        if (id == param::tuneReverbSize.id)
        {
            const auto metres = ReverbSlot::roomTicksFor (s.reverbAlgorithm, s.wetTime, v.size) / tickHz * 343.0;
            std::snprintf (text, sizeof (text), metres >= 10.0 ? "%.0f m" : "%.1f m", metres);
            return text;
        }
        // Decay: the reverb time (60 dB down), as on Time.
        if (id == param::tuneReverbDecay.id)
            return seconds (ReverbSlot::decayTicksFor (s.reverbAlgorithm, s.wetTime) * static_cast<double> (v.decay), tickHz);
        if (id == param::tuneReverbPreDelay.id)
            return s.reverbVoicing.preDelayTicks < 0.5f ? std::string ("None") : seconds (static_cast<double> (s.reverbVoicing.preDelayTicks), tickHz);
        // Hi Cut (Tail): the frequency above which the tail dies away faster (higher =
        // brighter, clockwise); "Off" where nothing is cut.
        if (id == param::tuneReverbHighCut.id)
        {
            const auto hz = ReverbSlot::dampingCyclesFor (s.reverbAlgorithm, s.wetTime, v) * tickHz;
            if (hz <= 0.0 || hz >= 0.45 * tickHz)
                return "Off";
            std::snprintf (text, sizeof (text), hz >= 1000.0 ? "%.1f kHz" : "%.0f Hz", hz >= 1000.0 ? hz / 1000.0 : hz);
            return text;
        }
        // Diffusion: how smeared the echoes are, 0% (separate) to 100% (a smooth wash).
        if (id == param::tuneReverbDiffusion.id)
            return percent ("", std::clamp (0.5f * v.diffusion, 0.0f, 1.0f));
    }
#endif
    if (id == param::loopModify.id)
    {
        switch (s.loopMode)
        {
            case LoopMode::tape: return std::string ("Tape ") + Looper::speedNames[Looper::speedZone (s.loopModify)];
            case LoopMode::stretch: return std::string ("Stretch ") + Looper::stretchNames[Looper::stretchZone (s.loopModify)];
            case LoopMode::env: return percent ("Sens ", s.loopModify);
        }
    }
    return {};
}
}
}
