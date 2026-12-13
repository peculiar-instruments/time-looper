// The default CC map (midi/midi-map.json, BEHAVIOUR.md "MIDI control"): one entry per host
// parameter, no CC twice, the four reactions, every channel, and learned mappings
// overriding the default until forgotten.

#include <PluginProcessor.h>
#include <capsules/time-looper/MidiMap.h>
#include <capsules/time-looper/TimeLooperCapsule.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <set>

namespace
{
namespace midimap = timelooper::midimap;

struct Cc
{
    int channel;   // 1..16
    int controller;
    int value;
};

juce::RangedAudioParameter& parameter (PluginProcessor& processor, const char* id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw std::logic_error ("unreachable");
}

float value (PluginProcessor& processor, const char* id) { return parameter (processor, id).getValue(); }

void send (PluginProcessor& processor, const std::vector<Cc>& ccs)
{
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    int position = 0;
    for (const auto& cc : ccs)
        midi.addEvent (juce::MidiMessage::controllerEvent (cc.channel, cc.controller, cc.value), std::min (position++, 63));
    processor.processBlock (audio, midi);
    processor.applyMidi();
}

int ccOf (const char* id)
{
    const auto* entry = midimap::find (id);
    REQUIRE (entry != nullptr);
    return entry->cc;
}

struct Fixture
{
    Fixture() { processor.prepareToPlay (48000.0, 64); }
    PluginProcessor processor;
};

// juce::File, not std::filesystem: Apple marks std::filesystem unavailable below macOS 10.15,
// and the plugin targets earlier.
const auto mapFile = juce::File (__FILE__).getParentDirectory().getParentDirectory().getChildFile ("midi").getChildFile ("midi-map.json");
}

TEST_CASE ("MIDI map: every host parameter has exactly one entry, and every entry is a host parameter", "[midi][midimap]")
{
    Fixture f;
    std::set<std::string> host;
    for (auto* p : f.processor.getParameters())
    {
        const auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        REQUIRE (ranged != nullptr);
        host.insert (ranged->getParameterID().toStdString());
    }
    std::multiset<std::string> mapped;
    for (const auto& e : midimap::entries)
        mapped.insert (e.id);
    for (const auto& id : host)
    {
        INFO (id);
        CHECK (mapped.count (id) == 1);
    }
    for (const auto& id : mapped)
    {
        INFO (id);
        CHECK (host.contains (id));
    }

    // The table the plugin was built with is the file in the repo: same entries, same CCs.
    const auto json = juce::JSON::parse (mapFile);
    const auto* list = json["parameters"].getArray();
    REQUIRE (list != nullptr);
    int inThisBuild = 0;
    for (const auto& entry : *list)
    {
        const auto id = entry["id"].toString().toStdString();
        if (!host.contains (id))
        {
            INFO (id << " is missing from this build, so it must be a tuning parameter");
            CHECK (static_cast<bool> (entry["tuning"]));
            continue;
        }
        ++inThisBuild;
        INFO (id);
        CHECK (static_cast<int> (entry["cc"]) == ccOf (id.c_str()));
    }
    CHECK (inThisBuild == static_cast<int> (std::size (midimap::entries)));
}

TEST_CASE ("MIDI map: no CC is used twice, and every CC is 0-127", "[midi][midimap]")
{
    std::set<int> seen;
    for (const auto& e : midimap::entries)
    {
        INFO (e.id << " CC " << e.cc);
        CHECK (e.cc >= 0);
        CHECK (e.cc <= 127);
        CHECK (seen.insert (e.cc).second);
    }
}

TEST_CASE ("MIDI map: continuous controls follow 0-127 across the range", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("wet_time");
    for (const auto v : { 0, 64, 127, 1 })
    {
        send (p, { { 1, cc, v } });
        CAPTURE (v);
        CHECK (value (p, "wet_time") == Catch::Approx (static_cast<float> (v) / 127.0f));
    }
}

TEST_CASE ("MIDI map: toggles flip on each press (crossing up to 64); the release is ignored", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("wet_freeze");
    REQUIRE (value (p, "wet_freeze") < 0.5f);
    // Momentary presses: 127 then 0. Repeats without a release, and values below 64, do nothing.
    for (const auto& [v, on] : { std::pair { 127, true }, std::pair { 0, true }, std::pair { 127, false }, std::pair { 127, false },
                                 std::pair { 0, false }, std::pair { 63, false }, std::pair { 64, true }, std::pair { 100, true },
                                 std::pair { 63, true }, std::pair { 64, false } })
    {
        send (p, { { 1, cc, v } });
        CAPTURE (v);
        CHECK ((value (p, "wet_freeze") > 0.5f) == on);
    }
}

TEST_CASE ("MIDI map: a press flips whatever state the control is in", "[midi][midimap]")
{
    // Wet starts on; a mouse click or a project load can change any toggle. The controller
    // never has to agree with it: the next press flips it from there.
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("wet_on");
    REQUIRE (value (p, "wet_on") > 0.5f);
    send (p, { { 16, cc, 127 }, { 16, cc, 0 } });
    CHECK (value (p, "wet_on") < 0.5f);
    parameter (p, "wet_on").setValueNotifyingHost (1.0f);   // the mouse turns it back on
    send (p, { { 16, cc, 127 }, { 16, cc, 0 } });
    CHECK (value (p, "wet_on") < 0.5f);
}

TEST_CASE ("MIDI map: Overdub is on only while held", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto dub = ccOf ("loop_overdub");
    for (const auto& [v, on] : { std::pair { 127, true }, std::pair { 127, true }, std::pair { 0, false }, std::pair { 64, true }, std::pair { 63, false } })
    {
        send (p, { { 1, dub, v } });
        CAPTURE (v);
        CHECK ((value (p, "loop_overdub") > 0.5f) == on);
    }
}

TEST_CASE ("MIDI map: a trigger fires on 64 and up and ignores the release", "[midi][midimap]")
{
    // The engine on its own, so this runs in builds without the tuning trigger.
    engine::MidiLearn learn ({ { engine::MidiTarget::trigger, 0, 5 } });
    float now = 0.0f;
    int fired = 0;
    const auto cc = [&] (int channel, int value) {
        learn.handle (channel, 5, value, [&] (int) { return now; }, [&] (int, float v) {
            ++fired;
            now = v;
        });
        now = 0.0f;   // the plugin turns a trigger straight off again
    };
    cc (15, 127);
    CHECK (fired == 1);
    cc (15, 0);   // release
    CHECK (fired == 1);
    cc (0, 30);   // below 64
    CHECK (fired == 1);
    cc (0, 64);
    CHECK (fired == 2);
    cc (0, 127);   // 64 and up again, without a release between: fires again
    CHECK (fired == 3);
}

#if TIMELOOPER_TUNING
TEST_CASE ("MIDI map: Reset Knobs fires from its default CC", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    parameter (p, "reverb_size").setValueNotifyingHost (0.9f);
    send (p, { { 16, ccOf ("reverb_reset"), 127 } });
    p.applyReverbReset();
    CHECK (value (p, "reverb_size") == Catch::Approx (0.5f));
    CHECK (value (p, "reverb_reset") == 0.0f);
    parameter (p, "reverb_size").setValueNotifyingHost (0.9f);
    send (p, { { 16, ccOf ("reverb_reset"), 0 } });   // the release does nothing
    p.applyReverbReset();
    CHECK (value (p, "reverb_size") == Catch::Approx (0.9f));
}
#endif

TEST_CASE ("MIDI map: Clock follows the CC across its range; Smooth decides whether it steps", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("clock");
    send (p, { { 1, cc, 64 } });
    auto& clock = parameter (p, "clock");
    const auto position = static_cast<double> (clock.convertFrom0to1 (clock.getValue()));
    // 64 is in 12k's range (54-69), which spans positions 4.5 to 5.5 from CC 53.5 to 69.5.
    CHECK (position == Catch::Approx (4.5 + (64.0 - 53.5) / 16.0));   // between step 5 and step 6

    // Smooth on: the rate lands between the steps. Smooth off: on step 5.
    const auto smoothOn = timelooper::Capsule::tickRateAt (position, true);
    CHECK (smoothOn > timelooper::clockStepHz (5) * 1.001);
    CHECK (smoothOn < timelooper::clockStepHz (6));
    CHECK (timelooper::Capsule::tickRateAt (position, false) == Catch::Approx (timelooper::clockStepHz (5)));

    send (p, { { 1, cc, 127 } });
    CHECK (value (p, "clock") == Catch::Approx (1.0f));
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, "clock") == Catch::Approx (0.0f));
}

TEST_CASE ("MIDI map: every CC18 value lands on the Clock step of the MIDI manual's range (p. 8)", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("clock");
    auto& clock = parameter (p, "clock");
    for (int v = 0; v <= 127; ++v)
    {
        send (p, { { 1, cc, v } });
        const auto step = static_cast<int> (std::lround (clock.convertFrom0to1 (clock.getValue())));
        int expected = 0;
        while (v > timelooper::clockCcTops[static_cast<std::size_t> (expected)])
            ++expected;
        CAPTURE (v);
        CHECK (step == expected);
    }
}

TEST_CASE ("MIDI map: Ramp Shape takes the MIDI manual's CC25 ranges for its five shapes and morphs between them", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("ramp_shape");
    const auto shapeAt = [&] (int v) {
        send (p, { { 1, cc, v } });
        return value (p, "ramp_shape") * 4.0f;   // 0 Triangle .. 4 Smooth Random
    };
    CHECK (shapeAt (0) == Catch::Approx (0.0f));
    CHECK (shapeAt (127) == Catch::Approx (4.0f));
    // Each range's nearest whole shape is that range's shape: 0-14, 15-54, 55-80, 81-126, 127.
    for (const auto& [v, shape] : { std::pair { 14, 0 }, std::pair { 15, 1 }, std::pair { 54, 1 }, std::pair { 55, 2 },
                                    std::pair { 80, 2 }, std::pair { 81, 3 }, std::pair { 126, 3 }, std::pair { 127, 4 } })
    {
        CAPTURE (v);
        CHECK (std::lround (shapeAt (v)) == shape);
    }
    // Between shapes it morphs: 34 lies between Square's range edges, not on a whole shape.
    const auto between = shapeAt (34);
    CHECK (between > 0.5f);
    CHECK (between < 1.5f);
    CHECK_FALSE (between == Catch::Approx (std::round (between)));
}

TEST_CASE ("MIDI map: other choices split 0-127 evenly between their positions", "[midi][midimap]")
{
    // The engine on its own: the only such choices (Rev Algo, Type) are in the tuning build.
    engine::MidiLearn learn ({ { engine::MidiTarget::choice, 7, 9 } });
    float now = 0.0f;
    // Position = value * 7 / 128: 0-18 is 0, 19-36 is 1, ... 110-127 is 6.
    for (const auto& [v, position] : { std::pair { 0, 0 }, std::pair { 18, 0 }, std::pair { 19, 1 }, std::pair { 64, 3 },
                                       std::pair { 109, 5 }, std::pair { 110, 6 }, std::pair { 127, 6 } })
    {
        learn.handle (0, 9, v, [&] (int) { return now; }, [&] (int, float x) { now = x; });
        CAPTURE (v);
        CHECK (now == Catch::Approx (static_cast<float> (position) / 6.0f));
    }
}

TEST_CASE ("MIDI map: the pedal's 3-way switches take its values, or step on a button", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    for (const auto* id : { "wet_mode", "routing", "loop_mode", "spread_solo" })
    {
        INFO (id);
        const auto cc = ccOf (id);
        for (const auto& [v, position] : { std::pair { 0, 0.0f }, std::pair { 2, 0.5f }, std::pair { 3, 1.0f }, std::pair { 1, 0.0f }, std::pair { 0, 0.0f } })
        {
            send (p, { { 1, cc, v } });
            CAPTURE (v);
            CHECK (value (p, id) == Catch::Approx (position));
        }
        // A button: 127 from 0 steps, the release stays.
        send (p, { { 1, cc, 127 } });
        CHECK (value (p, id) == Catch::Approx (0.5f));
        send (p, { { 1, cc, 0 } });
        CHECK (value (p, id) == Catch::Approx (0.5f));
    }
}

TEST_CASE ("MIDI map: a CC on channel 16 and on channel 1 both reach the mapped parameter", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("mix");
    send (p, { { 16, cc, 127 } });
    CHECK (value (p, "mix") == Catch::Approx (1.0f));
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, "mix") == Catch::Approx (0.0f));
    send (p, { { 9, cc, 64 } });
    CHECK (value (p, "mix") == Catch::Approx (64.0f / 127.0f));
}

TEST_CASE ("MIDI map: a learned mapping overrides the default, and forgetting brings it back", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto cc = ccOf ("wet_time");
    CHECK (p.midiState()["defaults"]["wet_time"].toString() == "CC " + juce::String (cc));

    p.midiLearn ("wet_time");
    send (p, { { 1, 40, 10 } });
    CHECK (p.midiState()["defaults"]["wet_time"].isVoid());
    send (p, { { 1, 40, 0 } });
    send (p, { { 1, cc, 127 } });   // the default no longer moves it
    CHECK (value (p, "wet_time") == Catch::Approx (0.0f));
    // Other controls keep their defaults.
    send (p, { { 1, ccOf ("mix"), 127 } });
    CHECK (value (p, "mix") == Catch::Approx (1.0f));

    p.midiForget ("wet_time");
    send (p, { { 1, cc, 127 } });
    CHECK (value (p, "wet_time") == Catch::Approx (1.0f));

    p.midiLearn ("wet_time");
    send (p, { { 1, 40, 10 } });
    p.midiForgetAll();   // "clear all" restores every default
    send (p, { { 1, cc, 0 } });
    CHECK (value (p, "wet_time") == Catch::Approx (0.0f));
    CHECK (p.midiState()["defaults"]["wet_time"].toString() == "CC " + juce::String (cc));
}

TEST_CASE ("MIDI map: a learned CC is taken over on its channel; the default still works on others", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    REQUIRE (ccOf ("wet_time") == 14);
    p.midiLearn ("mix");
    send (p, { { 16, 14, 1 } });
    REQUIRE (p.midiState()["mappings"]["mix"][0].toString() == "CC 14 ch 16");

    const auto before = value (p, "wet_time");
    send (p, { { 16, 14, 127 } });
    CHECK (value (p, "mix") == Catch::Approx (1.0f));
    CHECK (value (p, "wet_time") == Catch::Approx (before));   // Time does not move

    send (p, { { 1, 14, 127 } });
    CHECK (value (p, "wet_time") == Catch::Approx (1.0f));     // channel 1 is still Time's default
    CHECK (value (p, "mix") == Catch::Approx (1.0f));

    // Two learned controls may still share a CC.
    p.midiLearn ("wet_modify");
    send (p, { { 16, 14, 1 } });
    send (p, { { 16, 14, 100 } });
    CHECK (value (p, "mix") == Catch::Approx (100.0f / 127.0f));
    CHECK (value (p, "wet_modify") == Catch::Approx (100.0f / 127.0f));
    CHECK (value (p, "wet_time") == Catch::Approx (1.0f));

    // Clear all gives the default back on channel 16.
    p.midiForgetAll();
    send (p, { { 16, 14, 0 } });
    CHECK (value (p, "wet_time") == Catch::Approx (0.0f));
}

TEST_CASE ("MIDI map: Note messages are not part of the map", "[midi][midimap]")
{
    Fixture f;
    auto& p = f.processor;
    const auto before = value (p, "wet_time");
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, ccOf ("wet_time"), static_cast<juce::uint8> (127)), 0);
    p.processBlock (audio, midi);
    p.applyMidi();
    CHECK (value (p, "wet_time") == Catch::Approx (before));
}
