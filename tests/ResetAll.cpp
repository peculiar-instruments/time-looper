// Reset All (Parameters.h, PluginProcessor::applyResetAll): held for a second, every parameter
// goes back to its default except Output Gain and Input Trim; MIDI mappings stay; a short
// tap does nothing. Held from the page (the parameter) or from MIDI (CC118, momentary).

#include "capsules/time-looper/MidiMap.h"
#include "capsules/time-looper/Parameters.h"
#include <PluginProcessor.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace
{
constexpr double sampleRate = 48000.0;
constexpr int blockSize = 64;

juce::RangedAudioParameter& find (PluginProcessor& processor, const juce::String& id)
{
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
            return *ranged;
    FAIL ("no parameter " << id);
    throw std::logic_error ("unreachable");
}

bool kept (const juce::String& id)
{
    return id == params::outputGain.id || id == params::inputTrim.id || id == timelooper::param::resetAll.id;
}

// Every parameter away from its default (switches flipped, the rest moved by a third), except
// the triggers: Reset All itself, and Reset Knobs, which would reset the reverb knobs at once.
void moveEverything (PluginProcessor& processor)
{
    for (auto* p : processor.getParameters())
    {
        auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (ranged->getParameterID() == timelooper::param::resetAll.id || ranged->getParameterID() == "reverb_reset")
            continue;
        const auto d = ranged->getDefaultValue();
        const auto isSwitch = dynamic_cast<juce::AudioParameterBool*> (p) != nullptr;
        ranged->setValueNotifyingHost (isSwitch ? (d < 0.5f ? 1.0f : 0.0f) : (d < 0.5f ? d + 0.34f : d - 0.34f));
    }
}

// Plays `seconds` of silence, with `midi` in the first block.
void play (PluginProcessor& processor, double seconds, juce::MidiBuffer midi = {})
{
    juce::AudioBuffer<float> audio (2, blockSize);
    const auto blocks = static_cast<int> (seconds * sampleRate / blockSize);
    for (int b = 0; b < blocks; ++b)
    {
        audio.clear();
        processor.processBlock (audio, midi);
        midi.clear();
    }
}

juce::MidiBuffer cc (int value)
{
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (16, timelooper::midimap::find ("reset_all")->cc, value), 0);
    return midi;
}

struct Snapshot
{
    std::vector<std::pair<juce::String, float>> values;
    explicit Snapshot (PluginProcessor& processor)
    {
        for (auto* p : processor.getParameters())
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
            values.emplace_back (ranged->getParameterID(), ranged->getValue());
        }
    }
};
}

TEST_CASE ("Reset All held for a second: every parameter back to its default; Output Gain, Input Trim and mappings kept", "[reset][midi]")
{
    for (const auto viaMidi : { false, true })
    {
        CAPTURE (viaMidi);
        PluginProcessor processor;
        processor.prepareToPlay (sampleRate, blockSize);
        processor.midiLearn ("wet_time");
        juce::MidiBuffer teach;
        teach.addEvent (juce::MidiMessage::controllerEvent (3, 40, 10), 0);
        play (processor, 0.01, teach);
        processor.applyMidi();
        REQUIRE (processor.midiState()["mappings"]["wet_time"].size() == 1);

        moveEverything (processor);
        const Snapshot before (processor);

        auto& reset = find (processor, timelooper::param::resetAll.id);
        if (viaMidi)
            play (processor, 1.1, cc (127));   // held, never released
        else
        {
            reset.setValueNotifyingHost (1.0f);
            play (processor, 1.1);
        }
        CHECK (reset.getValue() == 0.0f);   // turned off again

        for (const auto& [id, was] : before.values)
        {
            CAPTURE (id);
            const auto& p = find (processor, id);
            if (kept (id))
                CHECK (p.getValue() == Catch::Approx (was));
            else
                CHECK (p.getValue() == Catch::Approx (p.getDefaultValue()));
        }
        CHECK (processor.midiState()["mappings"]["wet_time"].size() == 1);
        if (viaMidi)
            play (processor, 0.1, cc (0));   // the release does nothing more
    }
}

TEST_CASE ("Reset All: a short tap or hold does nothing, from the page or from MIDI", "[reset][midi]")
{
    PluginProcessor processor;
    processor.prepareToPlay (sampleRate, blockSize);
    moveEverything (processor);
    const Snapshot before (processor);
    auto& reset = find (processor, timelooper::param::resetAll.id);

    // MIDI: a tap (press and release in one block), then a 0.8 s hold.
    {
        juce::MidiBuffer tap;
        const auto number = timelooper::midimap::find ("reset_all")->cc;
        tap.addEvent (juce::MidiMessage::controllerEvent (16, number, 127), 0);
        tap.addEvent (juce::MidiMessage::controllerEvent (16, number, 0), 10);
        play (processor, 0.5, tap);
    }
    play (processor, 0.8, cc (127));
    play (processor, 0.5, cc (0));
    // The page: held 0.8 s, let go, held 0.8 s again (the count starts over).
    reset.setValueNotifyingHost (1.0f);
    play (processor, 0.8);
    reset.setValueNotifyingHost (0.0f);
    play (processor, 0.1);
    reset.setValueNotifyingHost (1.0f);
    play (processor, 0.8);
    reset.setValueNotifyingHost (0.0f);
    play (processor, 0.5);

    for (const auto& [id, was] : before.values)
    {
        CAPTURE (id);
        CHECK (find (processor, id).getValue() == Catch::Approx (was));
    }
}
