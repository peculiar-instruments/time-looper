#include "capsules/time-looper/TypedValue.h"
#include "capsules/time-looper/Parameters.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

// Typing a value into a knob's readout, in real units (Steve's request, after issue #34).
namespace
{
namespace param = timelooper::param;
namespace typed = timelooper::typed;

struct Plugin
{
    PluginProcessor processor;

    juce::RangedAudioParameter& parameter (const char* id)
    {
        for (auto* p : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
                return *ranged;
        FAIL ("no parameter " << id);
        throw;
    }

    void set (const char* id, float value) { parameter (id).setValueNotifyingHost (parameter (id).convertTo0to1 (value)); }

    // Types `text` into the knob's readout as the UI does, and returns what it then reads.
    std::string type (const char* id, const char* text)
    {
        const auto position = processor.positionForText (id, text);
        REQUIRE (position.isDouble());
        REQUIRE (static_cast<double> (position) >= 0.0);
        parameter (id).setValueNotifyingHost (static_cast<float> (static_cast<double> (position)));
        return processor.describeParameter (id).toStdString();
    }

    double position (const char* id) { return parameter (id).getValue(); }
};

// The readout's number in its base unit (s, Hz, m, %...).
double amount (const std::string& readout)
{
    const auto r = typed::read (readout);
    REQUIRE (r.hasNumber);
    return r.number * typed::base (r.unit).scale;
}
}

TEST_CASE ("Typed values: the text is split into words, a number and its unit", "[typed]")
{
    const auto r = typed::read ("~Slice 2.50 s");
    CHECK (r.words == std::vector<std::string> { "slice" });
    CHECK (r.number == Catch::Approx (2.5));
    CHECK (r.unit == "s");
    CHECK (typed::read ("FB 40%").unit == "%");
    CHECK (typed::read ("800hz").unit == "hz");
    CHECK (typed::read ("1.2k").unit == "k");
    CHECK (typed::read ("Fwd +7 st").number == Catch::Approx (7.0));
    CHECK (typed::read ("Wet -3 dB").number == Catch::Approx (-3.0));
    CHECK (typed::read ("Tape Rev 0.5x").words == std::vector<std::string> { "tape", "rev" });
    CHECK (! typed::read ("Open").hasNumber);
    CHECK (typed::base ("ms").scale == Catch::Approx (0.001));
    CHECK (typed::base ("khz").unit == "hz");
}

TEST_CASE ("Typed values: delay times in s or ms, a bare number in the unit shown, out of range to the end", "[typed]")
{
    Plugin p;
    p.set (param::wetMode.id, 1.0f);   // Delay
    p.set (param::clock.id, 10.0f);    // top step: times up to 768 ms

    CHECK (amount (p.type (param::wetTime.id, "500 ms")) == Catch::Approx (0.5).epsilon (0.01));
    const auto at500ms = p.position (param::wetTime.id);
    p.type (param::wetTime.id, "0.5 s");
    CHECK (p.position (param::wetTime.id) == Catch::Approx (at500ms).margin (0.002));
    p.type (param::wetTime.id, "0.5sec");
    CHECK (p.position (param::wetTime.id) == Catch::Approx (at500ms).margin (0.002));

    // Showing ms: a bare 300 is 300 ms.
    CHECK (amount (p.type (param::wetTime.id, "300")) == Catch::Approx (0.3).epsilon (0.01));

    CHECK (p.type (param::wetTime.id, "100 s") == "768 ms");
    CHECK (p.position (param::wetTime.id) == Catch::Approx (1.0));
    p.type (param::wetTime.id, "0 ms");
    CHECK (p.position (param::wetTime.id) == Catch::Approx (0.0).margin (0.001));

    // At the bottom Clock step the same knob reaches seconds.
    p.set (param::clock.id, 0.0f);
    CHECK (amount (p.type (param::wetTime.id, "12 s")) == Catch::Approx (12.0).epsilon (0.01));
}

TEST_CASE ("Typed values: percentages, names and words", "[typed]")
{
    Plugin p;
    p.set (param::wetMode.id, 1.0f);   // Delay: Modify is feedback
    CHECK (p.type (param::wetModify.id, "FB 40%") == "FB 40%");
    CHECK (p.type (param::wetModify.id, "65") == "FB 65%");
    CHECK (p.type (param::wetModify.id, "25 %") == "FB 25%");
    CHECK (p.type (param::wetModify.id, "hold") == "FB hold");

    CHECK (amount (p.type (param::tone.id, "800 Hz")) == Catch::Approx (800.0).epsilon (0.02));
    CHECK (amount (p.type (param::tone.id, "1.5k")) == Catch::Approx (1500.0).epsilon (0.02));
    CHECK (amount (p.type (param::tone.id, "2 kHz")) == Catch::Approx (2000.0).epsilon (0.02));
    CHECK (p.type (param::tone.id, "open") == "Open");

    p.set (param::wetMode.id, 2.0f);   // Slip: Modify is speed and direction
    CHECK (p.type (param::wetModify.id, "Rev +5 st") == "Rev +5 st");
    CHECK (p.type (param::wetModify.id, "fwd -7") == "Fwd -7 st");

    p.set (param::loopMode.id, 1.0f);  // Tape
    CHECK (p.type (param::loopModify.id, "Rev 2x") == "Tape Rev 2x");
    CHECK (p.type (param::loopModify.id, "2x") == "Tape 2x");
    CHECK (p.type (param::loopModify.id, "0.5x") == "Tape 0.5x");

    CHECK (p.type (param::levelBalance.id, "even") == "Even");
    CHECK (p.type (param::levelBalance.id, "loop -6 dB") == "Loop -6 dB");
    CHECK (p.type (param::levelBalance.id, "wet only") == "Wet only");
    CHECK (p.type (param::directLoop.id, "unity") == "Unity");
    CHECK (p.type (param::directLoop.id, "none") == "None");

    CHECK (p.type (param::rampShape.id, "sine") == "Sine");
    CHECK (p.type (param::rampSpeed.id, "2 Hz") == "2.0 Hz");
}

TEST_CASE ("Typed values: nothing matching is refused; knobs with no readout are left to the UI", "[typed]")
{
    Plugin p;
    p.set (param::wetMode.id, 1.0f);
    CHECK (static_cast<double> (p.processor.positionForText (param::wetTime.id, "banana")) == Catch::Approx (-1.0));
    CHECK (static_cast<double> (p.processor.positionForText (param::wetTime.id, "40 Hz")) == Catch::Approx (-1.0));   // a time, not a frequency
    CHECK (static_cast<double> (p.processor.positionForText (param::wetTime.id, "")) == Catch::Approx (-1.0));
    CHECK (p.processor.positionForText (param::mix.id, "40").isVoid());
    CHECK (p.processor.positionForText ("no_such_parameter", "40").isVoid());
}

#if TIMELOOPER_TUNING
TEST_CASE ("Typed values: the reverb knobs take metres, seconds, ms, kHz and %", "[typed][reverb]")
{
    Plugin p;
    p.set (param::wetMode.id, 0.0f);   // Reverb
    for (int algorithm = 0; algorithm < 4; ++algorithm)
    {
        CAPTURE (algorithm);
        p.set (param::tuneReverb.id, static_cast<float> (algorithm));
        CHECK (amount (p.type (param::tuneReverbDecay.id, "3 s")) == Catch::Approx (3.0).epsilon (0.03));
        CHECK (amount (p.type (param::tuneReverbPreDelay.id, "40 ms")) == Catch::Approx (0.04).epsilon (0.03));
        CHECK (p.type (param::tuneReverbPreDelay.id, "none") == "None");
        CHECK (amount (p.type (param::tuneReverbHighCut.id, "8 kHz")) == Catch::Approx (8000.0).epsilon (0.03));
        CHECK (amount (p.type (param::tuneReverbDiffusion.id, "60%")) == Catch::Approx (60.0).margin (1.0));
        CHECK (amount (p.type (param::tuneReverbSize.id, "35 m")) == Catch::Approx (35.0).epsilon (0.05));
        // Smaller than this reverb's room goes: the smallest it has.
        p.type (param::tuneReverbSize.id, "1 m");
        CHECK (p.position (param::tuneReverbSize.id) == Catch::Approx (0.0));
    }
}
#endif

TEST_CASE ("Typed values: Enter on the text as it was leaves the knob where it is", "[typed]")
{
    Plugin p;
    // 30% of the way from Triangle to Square: a readout that covers most of that stretch.
    p.parameter (param::rampShape.id).setValueNotifyingHost (0.075f);
    const auto before = p.position (param::rampShape.id);
    const auto shown = p.processor.describeParameter (param::rampShape.id);
    CHECK (shown == "Triangle > Square");
    CHECK (p.type (param::rampShape.id, shown.toRawUTF8()) == "Triangle > Square");
    CHECK (p.position (param::rampShape.id) == Catch::Approx (before));

    p.set (param::wetMode.id, 1.0f);
    p.set (param::wetModify.id, 42.3f);
    const auto at = p.position (param::wetModify.id);
    p.type (param::wetModify.id, "FB 42%");
    CHECK (p.position (param::wetModify.id) == Catch::Approx (at));
}

TEST_CASE ("Typed values: the nearest value wins, on one scale above and below zero", "[typed]")
{
    // Only 0 st and 3 st on offer: 1.2 is nearer 0.
    const auto twoValues = [] (float position) { return std::string (position < 0.5f ? "0 st" : "3 st"); };
    const auto at = typed::positionFor ("1.2 st", twoValues, 0.9f);
    REQUIRE (at);
    CHECK (*at < 0.5f);
    const auto atBare = typed::positionFor ("1.2", twoValues, 0.9f);
    REQUIRE (atBare);
    CHECK (*atBare < 0.5f);
}

TEST_CASE ("Typed values: a number finds a named value", "[typed]")
{
    Plugin p;
    p.set (param::levelBalance.id, 20.0f);
    CHECK (p.type (param::levelBalance.id, "0 dB") == "Even");
    p.set (param::directLoop.id, 50.0f);
    CHECK (p.type (param::directLoop.id, "0 dB") == "Unity");
    p.set (param::wetMode.id, 1.0f);
    CHECK (p.type (param::wetModify.id, "100%") == "FB hold");
    CHECK (p.type (param::wetModify.id, "FB 100") == "FB hold");
    p.set (param::loopFade.id, 50.0f);
    CHECK (p.type (param::loopFade.id, "0 dB/pass") == "No fade");
#if TIMELOOPER_TUNING
    p.set (param::wetMode.id, 0.0f);
    p.set (param::tuneReverbPreDelay.id, 80.0f);
    CHECK (p.type (param::tuneReverbPreDelay.id, "0 ms") == "None");
    p.set (param::tuneReverbPreDelay.id, 80.0f);
    CHECK (p.type (param::tuneReverbPreDelay.id, "0") == "None");
    CHECK (p.position (param::tuneReverbPreDelay.id) == Catch::Approx (0.0));
#endif
}

TEST_CASE ("Typed values: numbers are plain decimals, with a point or a comma", "[typed]")
{
    CHECK (typed::read ("2,5 s").number == Catch::Approx (2.5));
    CHECK (typed::read ("2,5 s").unit == "s");
    CHECK (typed::read ("-.5").number == Catch::Approx (-0.5));
    CHECK (typed::read ("3.").number == Catch::Approx (3.0));
    const auto hex = typed::read ("0x1a");
    CHECK (hex.number == Catch::Approx (0.0));
    CHECK (hex.unit == "x1a");
    const auto exponent = typed::read ("1e3");
    CHECK (exponent.number == Catch::Approx (1.0));
    CHECK (exponent.unit == "e3");
    CHECK (! typed::read ("-").hasNumber);
    CHECK (! typed::read (".").hasNumber);
    CHECK (! typed::read (",").hasNumber);

    Plugin p;
    p.set (param::wetMode.id, 1.0f);
    p.set (param::clock.id, 10.0f);
    CHECK (amount (p.type (param::wetTime.id, "0,5 s")) == Catch::Approx (0.5).epsilon (0.01));
}

TEST_CASE ("Typed values: a word said twice still matches", "[typed]")
{
    Plugin p;
    p.set (param::loopMode.id, 1.0f);
    CHECK (p.type (param::loopModify.id, "tape tape rev 2x") == "Tape Rev 2x");
}

TEST_CASE ("Typed values: Clock takes a rate, on its steps or, with Smooth, between them", "[typed]")
{
    Plugin p;
    const auto clockAt = [&] { return p.parameter (param::clock.id).convertFrom0to1 (static_cast<float> (p.position (param::clock.id))); };
    // Smooth off: the step names. The UI snaps to the nearest step; here, round.
    p.set (param::smooth.id, 0.0f);
    p.type (param::clock.id, "16 kHz");
    CHECK (std::lround (clockAt()) == 6);
    p.type (param::clock.id, "3k");
    CHECK (std::lround (clockAt()) == 1);
    p.type (param::clock.id, "22 kHz");   // nearer 24 than 16
    CHECK (std::lround (clockAt()) == 7);
    p.type (param::clock.id, "100 kHz");
    CHECK (std::lround (clockAt()) == 10);

    // Smooth on: anywhere between steps.
    p.set (param::smooth.id, 1.0f);
    CHECK (amount (p.type (param::clock.id, "20 kHz")) == Catch::Approx (20000.0).epsilon (0.01));
    CHECK (amount (p.type (param::clock.id, "5.5k")) == Catch::Approx (5500.0).epsilon (0.01));
}
