// MIDI learn (BEHAVIOUR.md "MIDI control"): right-click a control, move a hardware control,
// mapped. One armed at a time, first CC wins, cancel, re-learn replaces, forget and forget
// all, one CC on several controls, saved with the project, pickup after a load, and safe
// under a CC flood and while mappings change.

#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <thread>
#include <utility>
#include <vector>

namespace
{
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

void setValue (PluginProcessor& processor, const char* id, float normalised)
{
    parameter (processor, id).setValueNotifyingHost (normalised);
}

// One host block carrying the CCs, then the message thread's look.
void send (PluginProcessor& processor, const std::vector<Cc>& ccs, bool bypassed = false)
{
    juce::AudioBuffer<float> audio (2, 64);
    audio.clear();
    juce::MidiBuffer midi;
    int position = 0;
    for (const auto& cc : ccs)
        midi.addEvent (juce::MidiMessage::controllerEvent (cc.channel, cc.controller, cc.value), std::min (position++, 63));
    if (bypassed)
        processor.processBlockBypassed (audio, midi);
    else
        processor.processBlock (audio, midi);
    processor.applyMidi();
}

juce::var mappingsOf (PluginProcessor& processor, const char* id)
{
    return processor.midiState()["mappings"][id];
}

struct Fixture
{
    Fixture() { processor.prepareToPlay (48000.0, 64); }
    PluginProcessor processor;
};
}

TEST_CASE ("MIDI learn: arm a control, move a hardware control, mapped", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn ("proto_wet_time");
    CHECK (p.midiState()["learning"].toString() == "proto_wet_time");
    const auto before = value (p, "proto_wet_time");
    send (p, { { 1, 21, 40 } });
    CHECK (p.midiState()["learning"].toString().isEmpty());
    REQUIRE (mappingsOf (p, "proto_wet_time").size() == 1);
    CHECK (mappingsOf (p, "proto_wet_time")[0].toString() == "CC 21");
    CHECK (value (p, "proto_wet_time") == Catch::Approx (before));   // the teaching move doesn't count

    send (p, { { 1, 21, 127 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (1.0f));
    send (p, { { 1, 21, 0 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (0.0f));
    // Another channel is another control.
    send (p, { { 2, 21, 127 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (0.0f));
}

TEST_CASE ("MIDI learn: first CC wins, cancel, re-learn replaces, forget", "[midi]")
{
    Fixture f;
    auto& p = f.processor;

    p.midiLearn ("proto_mix");
    send (p, { { 3, 5, 10 }, { 1, 6, 10 } });
    REQUIRE (mappingsOf (p, "proto_mix").size() == 1);
    CHECK (mappingsOf (p, "proto_mix")[0].toString() == "CC 5 ch 3");

    p.midiLearn ("proto_mix");
    send (p, { { 1, 7, 10 } });
    REQUIRE (mappingsOf (p, "proto_mix").size() == 1);
    CHECK (mappingsOf (p, "proto_mix")[0].toString() == "CC 7");

    // Arming another control disarms the first; cancel disarms everything.
    p.midiLearn ("proto_wet_time");
    p.midiLearn ("proto_wet_modify");
    CHECK (p.midiState()["learning"].toString() == "proto_wet_modify");
    p.midiCancelLearn();
    send (p, { { 1, 8, 10 } });
    CHECK (mappingsOf (p, "proto_wet_time").isVoid());
    CHECK (mappingsOf (p, "proto_wet_modify").isVoid());

    p.midiLearn ("proto_wet_time");
    send (p, { { 1, 9, 10 } });
    p.midiForget ("proto_mix");
    CHECK (mappingsOf (p, "proto_mix").isVoid());
    CHECK (mappingsOf (p, "proto_wet_time").size() == 1);
    p.midiForgetAll();
    CHECK (mappingsOf (p, "proto_wet_time").isVoid());
}

TEST_CASE ("MIDI learn: one CC can drive several controls", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    for (const auto* id : { "proto_wet_time", "proto_mix" })
    {
        p.midiLearn (id);
        send (p, { { 1, 30, 1 } });
    }
    send (p, { { 1, 30, 127 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (1.0f));
    CHECK (value (p, "proto_mix") == Catch::Approx (1.0f));
}

TEST_CASE ("MIDI learn: a button toggles on/off controls, each press", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    REQUIRE (value (p, "proto_wet_freeze") < 0.5f);
    p.midiLearn ("proto_wet_freeze");
    send (p, { { 1, 40, 127 }, { 1, 40, 0 } });   // the press that teaches it
    CHECK (value (p, "proto_wet_freeze") < 0.5f);

    send (p, { { 1, 40, 127 } });
    CHECK (value (p, "proto_wet_freeze") > 0.5f);
    send (p, { { 1, 40, 0 } });                    // release: no change
    CHECK (value (p, "proto_wet_freeze") > 0.5f);
    send (p, { { 1, 40, 127 }, { 1, 40, 0 } });   // a quick tap inside one look still counts
    CHECK (value (p, "proto_wet_freeze") < 0.5f);
}

TEST_CASE ("MIDI learn: Overdub follows the button while held", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn ("proto_loop_overdub");
    send (p, { { 1, 41, 127 }, { 1, 41, 0 } });
    send (p, { { 1, 41, 127 } });
    CHECK (value (p, "proto_loop_overdub") > 0.5f);
    send (p, { { 1, 41, 0 } });
    CHECK (value (p, "proto_loop_overdub") < 0.5f);
}

TEST_CASE ("MIDI learn: 3-way switches take the pedal's values, or step on a button", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn ("proto_wet_mode");
    send (p, { { 1, 21, 1 } });

    // The pedal's values: 0-1 / 2 / above 2.
    for (const auto& [cc, position] : { std::pair { 0, 0.0f }, std::pair { 2, 0.5f }, std::pair { 3, 1.0f }, std::pair { 1, 0.0f }, std::pair { 90, 1.0f } })
    {
        send (p, { { 1, 21, cc } });
        CAPTURE (cc);
        CHECK (value (p, "proto_wet_mode") == Catch::Approx (position));
    }

    // A button (127 from 0, then 0) steps to the next position and wraps.
    send (p, { { 1, 21, 0 } });
    REQUIRE (value (p, "proto_wet_mode") == Catch::Approx (0.0f));
    for (const auto position : { 0.5f, 1.0f, 0.0f, 0.5f })
    {
        send (p, { { 1, 21, 127 } });
        CHECK (value (p, "proto_wet_mode") == Catch::Approx (position));
        send (p, { { 1, 21, 0 } });   // release: stays
        CHECK (value (p, "proto_wet_mode") == Catch::Approx (position));
    }
}

TEST_CASE ("MIDI learn: works while the plugin is bypassed", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn ("proto_mix");
    send (p, { { 1, 50, 3 } }, true);
    send (p, { { 1, 50, 127 } }, true);
    CHECK (value (p, "proto_mix") == Catch::Approx (1.0f));
}

TEST_CASE ("MIDI learn: a CC flood keeps the latest value and never blocks", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    p.midiLearn ("proto_wet_time");
    send (p, { { 1, 21, 1 } });
    std::vector<Cc> flood;
    for (int i = 0; i < 20000; ++i)
        flood.push_back ({ 1 + i % 16, i % 128, i % 128 });
    flood.push_back ({ 1, 21, 99 });
    send (p, flood);
    CHECK (value (p, "proto_wet_time") == Catch::Approx (99.0f / 127.0f));
}

TEST_CASE ("MIDI learn: changing mappings while CCs arrive is safe", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    std::atomic<bool> running { true };
    std::thread audio ([&] {
        juce::AudioBuffer<float> buffer (2, 64);
        int n = 0;
        while (running.load())
        {
            juce::MidiBuffer midi;
            for (int i = 0; i < 32; ++i, ++n)
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 20 + n % 8, n % 128), i);
            buffer.clear();
            p.processBlock (buffer, midi);
        }
    });
    const char* ids[] = { "proto_wet_time", "proto_mix", "proto_wet_freeze", "proto_wet_mode" };
    for (int i = 0; i < 2000; ++i)
    {
        const auto* id = ids[i % 4];
        switch (i % 5)
        {
            case 0: p.midiLearn (id); break;
            case 1: p.midiForget (id); break;
            case 2: p.midiCancelLearn(); break;
            case 3: if (i % 50 == 3) p.midiForgetAll(); break;
            default: break;
        }
        p.applyMidi();
        juce::ignoreUnused (p.midiState());
    }
    running = false;
    audio.join();
    // Every parameter is still in range.
    for (auto* parameter : p.getParameters())
    {
        CHECK (parameter->getValue() >= 0.0f);
        CHECK (parameter->getValue() <= 1.0f);
    }
}

TEST_CASE ("MIDI learn: mappings are saved with the project, and controls pick up after a load", "[midi][state]")
{
    juce::MemoryBlock state;
    {
        Fixture f;
        auto& p = f.processor;
        p.midiLearn ("proto_wet_time");
        send (p, { { 1, 21, 1 } });
        p.midiLearn ("proto_mix");
        send (p, { { 4, 21, 1 } });
        p.midiLearn ("proto_wet_mode");
        send (p, { { 1, 23, 1 } });
        p.midiLearn ("proto_wet_freeze");
        send (p, { { 1, 24, 127 }, { 1, 24, 0 } });
        setValue (p, "proto_wet_time", 0.5f);
        setValue (p, "proto_wet_mode", 0.5f);
        p.getStateInformation (state);
    }

    Fixture f;
    auto& p = f.processor;
    p.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
    CHECK (mappingsOf (p, "proto_wet_time")[0].toString() == "CC 21");
    CHECK (mappingsOf (p, "proto_mix")[0].toString() == "CC 21 ch 4");
    CHECK (mappingsOf (p, "proto_wet_mode")[0].toString() == "CC 23");
    CHECK (mappingsOf (p, "proto_wet_freeze")[0].toString() == "CC 24");
    REQUIRE (value (p, "proto_wet_time") == Catch::Approx (0.5f));

    // Pickup: the knob is at 50%; the hardware at 10% doesn't move it, nor does 30%.
    send (p, { { 1, 21, 13 } });
    send (p, { { 1, 21, 38 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (0.5f));
    // Passing 50% picks it up; from then on it follows.
    send (p, { { 1, 21, 70 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (70.0f / 127.0f));
    send (p, { { 1, 21, 20 } });
    CHECK (value (p, "proto_wet_time") == Catch::Approx (20.0f / 127.0f));

    // A switch picks up when the hardware reaches its position.
    send (p, { { 1, 23, 0 } });
    CHECK (value (p, "proto_wet_mode") == Catch::Approx (0.5f));
    send (p, { { 1, 23, 2 } });
    send (p, { { 1, 23, 0 } });
    CHECK (value (p, "proto_wet_mode") == Catch::Approx (0.0f));

    // Buttons need no pickup: each press toggles.
    send (p, { { 1, 24, 127 } });
    CHECK (value (p, "proto_wet_freeze") > 0.5f);

    // A project saved with no mappings loads with none.
    juce::MemoryBlock empty;
    {
        Fixture clean;
        clean.processor.getStateInformation (empty);
    }
    p.setStateInformation (empty.getData(), static_cast<int> (empty.getSize()));
    CHECK (mappingsOf (p, "proto_wet_time").isVoid());
}

TEST_CASE ("MIDI learn: bad mapping entries in a saved state are skipped", "[midi][state]")
{
    Fixture f;
    auto& p = f.processor;
    juce::MemoryBlock state;
    p.getStateInformation (state);
    auto xml = juce::AudioProcessor::getXmlFromBinary (state.getData(), static_cast<int> (state.getSize()));
    REQUIRE (xml != nullptr);
    auto* map = xml->getChildByName ("MIDI_MAP");
    REQUIRE (map != nullptr);
    const auto add = [&] (const char* param, int channel, int cc) {
        auto* e = map->createNewChildElement ("MAP");
        e->setAttribute ("param", param);
        e->setAttribute ("channel", channel);
        e->setAttribute ("cc", cc);
    };
    add ("no_such_param", 1, 10);
    add ("proto_mix", 0, 10);
    add ("proto_mix", 17, 10);
    add ("proto_mix", 1, 128);
    add ("proto_mix", 1, 11);
    juce::MemoryBlock edited;
    juce::AudioProcessor::copyXmlToBinary (*xml, edited);
    p.setStateInformation (edited.getData(), static_cast<int> (edited.getSize()));
    REQUIRE (mappingsOf (p, "proto_mix").size() == 1);
    CHECK (mappingsOf (p, "proto_mix")[0].toString() == "CC 11");
}

#if TIMELOOPER_TUNING
TEST_CASE ("MIDI learn: a button resets the reverb knobs, with no window open, every press", "[midi]")
{
    Fixture f;
    auto& p = f.processor;
    const char* knobs[] = { "proto_tune_rv_size", "proto_tune_rv_decay", "proto_tune_rv_predelay", "proto_tune_rv_high_cut", "proto_tune_rv_diffusion" };
    p.midiLearn ("proto_tune_rv_reset");
    send (p, { { 1, 60, 127 } });   // the teaching press
    send (p, { { 1, 60, 0 } });
    p.applyReverbReset();
    REQUIRE (mappingsOf (p, "proto_tune_rv_reset").size() == 1);

    for (int press = 0; press < 2; ++press)
    {
        for (const auto* id : knobs)
            setValue (p, id, 0.9f);
        // A momentary button: press (127), the 10 ms timer runs, release (0).
        send (p, { { 1, 60, 127 } });
        p.applyReverbReset();
        for (const auto* id : knobs)
        {
            INFO ("press " << press << ": " << id);
            CHECK (value (p, id) == Catch::Approx (0.5f));
        }
        CHECK (value (p, "proto_tune_rv_reset") == 0.0f);   // turned straight off again
        send (p, { { 1, 60, 0 } });
        p.applyReverbReset();
    }

    // Untouched otherwise: the knobs stay where they are put.
    setValue (p, "proto_tune_rv_size", 0.2f);
    p.applyReverbReset();
    CHECK (value (p, "proto_tune_rv_size") == Catch::Approx (0.2f));
}
#endif
