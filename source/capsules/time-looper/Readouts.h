#pragma once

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

inline std::string describe (std::string_view id, const Settings& s, double tickHz)
{
    if (id == param::wetTime.id)
    {
        switch (s.wetMode)
        {
            case WetMode::delay: return seconds (WetDelay::ticksFor (s.wetTime), tickHz);
            case WetMode::slip: return seconds (WetSlip::windowFor (s.wetTime), tickHz);
            case WetMode::reverb: return "~" + seconds (WetReverb::decayTicksFor (s.wetTime), tickHz);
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
        const auto length = Looper::lengthFor (s.loopLength);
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
