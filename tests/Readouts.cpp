#include "capsules/time-looper/Readouts.h"
#include <PluginProcessor.h>
#include <catch2/catch_test_macros.hpp>

namespace
{
namespace param = timelooper::param;
using timelooper::LoopMode;
using timelooper::Settings;
using timelooper::WetMode;
using timelooper::readout::describe;

const auto topClock = timelooper::clockStepHz (10);      // 62.5 kHz
const auto bottomClock = timelooper::clockStepHz (0);    // ~1.95 kHz
}

TEST_CASE ("Readouts give real units that follow Clock and mode", "[readout]")
{
    Settings s;

    s.wetMode = WetMode::delay;
    s.wetTime = 0.5f;   // 64 + 0.25 * (48000 - 64) = 12048 ticks
    CHECK (describe (param::wetTime.id, s, topClock) == "193 ms");
    s.wetTime = 1.0f;   // 48000 ticks, 32x longer at the bottom Clock step
    CHECK (describe (param::wetTime.id, s, topClock) == "768 ms");
    CHECK (describe (param::wetTime.id, s, bottomClock) == "24.6 s");

    s.wetModify = 0.5f;
    CHECK (describe (param::wetModify.id, s, topClock) == "FB 50%");
    s.wetModify = 1.0f;
    CHECK (describe (param::wetModify.id, s, topClock) == "FB hold");

    s.wetMode = WetMode::slip;
    s.wetModify = 1.0f;
    CHECK (describe (param::wetModify.id, s, topClock) == "Fwd +12 st");
    s.wetModify = 0.5f;
    CHECK (describe (param::wetModify.id, s, topClock) == "Fwd -12 st");
    s.wetModify = 0.0f;
    CHECK (describe (param::wetModify.id, s, topClock) == "Rev +12 st");

    s.wetMode = WetMode::reverb;
    s.wetModify = 0.4f;
    CHECK (describe (param::wetModify.id, s, topClock) == "Smear 40%");
    CHECK (describe (param::wetTime.id, s, topClock).starts_with ("~"));

    s.loopLength = 1.0f;   // the whole 64000-tick buffer
    s.loopMode = LoopMode::tape;
    CHECK (describe (param::loopLength.id, s, topClock) == "1.02 s");
    CHECK (describe (param::loopLength.id, s, bottomClock) == "32.8 s");
    s.loopMode = LoopMode::stretch;   // slices go up to the whole loop
    CHECK (describe (param::loopLength.id, s, topClock) == "Slice 1.02 s");

    s.loopMode = LoopMode::tape;
    s.loopModify = 0.69f;
    CHECK (describe (param::loopModify.id, s, topClock) == "Tape 1x");
    s.loopMode = LoopMode::stretch;
    s.loopModify = 0.5f;
    CHECK (describe (param::loopModify.id, s, topClock) == "Stretch Stalled");
    s.loopMode = LoopMode::env;
    s.loopModify = 0.42f;
    CHECK (describe (param::loopModify.id, s, topClock) == "Sens 42%");

    CHECK (describe (param::mix.id, s, topClock).empty());   // the UI keeps its own readout
}

TEST_CASE ("Tape and Stretch zones follow the pedal's published MIDI value ranges", "[readout][loop]")
{
    using timelooper::Looper;
    const auto at = [] (int cc) { return static_cast<float> (cc) / 127.0f; };
    // Tape (MIDI manual p. 8), zones left to right: Rev 4x, Rev 2x, Rev 1x, Rev 0.5x, 0.5x, 1x, 2x, 4x.
    // 0.5x Forward is 62-84, 1x Forward 85-97, 4x Forward 120-127, 4x Reverse 0-4.
    CHECK (Looper::speedZone (at (84)) == 4u);
    CHECK (Looper::speedZone (at (85)) == 5u);
    CHECK (Looper::speedZone (at (97)) == 5u);
    CHECK (Looper::speedZone (at (120)) == 7u);
    CHECK (Looper::speedZone (at (4)) == 0u);
    // Stretch zones: Rev none .. Stalled (4) .. 1.5x (7), None (8). Stalled 61-80; None only at 127.
    CHECK (Looper::stretchZone (at (61)) == 4u);
    CHECK (Looper::stretchZone (at (80)) == 4u);
    CHECK (Looper::stretchZone (at (126)) == 7u);
    CHECK (Looper::stretchZone (at (127)) == 8u);
}

TEST_CASE ("The processor describes knobs from its current parameter values", "[readout]")
{
    PluginProcessor processor;
    const auto set = [&] (const char* id, float value) {
        for (auto* p : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (value));
    };
    set (param::wetMode.id, 1.0f);
    set (param::wetTime.id, 100.0f);
    set (param::clock.id, 10.0f);
    CHECK (processor.describeParameter (param::wetTime.id) == "768 ms");
    set (param::clock.id, 0.0f);
    CHECK (processor.describeParameter (param::wetTime.id) == "24.6 s");
    CHECK (processor.describeParameter ("no_such_parameter").isEmpty());
}

TEST_CASE ("Fade reads as the level each overdubbed pass keeps", "[readout][overdub]")
{
    timelooper::Settings s;
    const auto fade = [&] (float amount) {
        s.loopFade = amount;
        return timelooper::readout::describe (timelooper::param::loopFade.id, s, timelooper::clockStepHz (10));
    };
    CHECK (fade (1.0f) == "No fade");
    CHECK (fade (0.0f) == "-14.0 dB/pass");
    CHECK (fade (0.5f) == "-4.4 dB/pass");
}
