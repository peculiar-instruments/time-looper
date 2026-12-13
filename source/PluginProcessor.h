#pragma once

#include "capsules/time-looper/TimeLooperCapsule.h"
#include "dsp/OutputGain.h"
#include "engine/MidiLearn.h"
#include "engine/Ramp.h"
#include "engine/TickDomain.h"
#include "presets/ReverbPresets.h"
#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor : public juce::AudioProcessor,
                        private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) noexcept override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // What a knob currently sets, in real units ("375 ms", "Fwd +7 st"), for the UI.
    // Empty for parameters the capsule does not describe. Message thread.
    juce::String describeParameter (const juce::String& id) const;
    // The knob position (0..1) for a value typed into its readout in real units ("2.5 s",
    // "800 Hz"), -1 if nothing matches, or undefined (void) for a knob with no readout.
    juce::var positionForText (const juce::String& id, const juce::String& text) const;

    // The loudest input sample (after Input Trim) since the last call, for the UI meter.
    // Any thread; lock-free.
    float takeInputPeak() noexcept { return inputPeak.exchange (0.0f, std::memory_order_relaxed); }

    // What the loop window draws: the loop's peaks, playhead and layers. Any thread; lock-free.
    const timelooper::Looper::Display& loopDisplay() const noexcept { return capsule.loopDisplay(); }

    // MIDI learn (engine/MidiLearn.h). Message thread. Controls are named by parameter ID.
    void midiLearn (const juce::String& id);
    void midiCancelLearn();
    void midiForget (const juce::String& id);
    void midiForgetAll();
    // { learning: id or "", mappings: { id: [ "CC 21", "CC 7 ch 2" ] }, defaults: { id: "CC 14" } } for
    // the UI; defaults lists the default map's CC for controls with nothing learned.
    juce::var midiState() const;
    // Installs a mapping MIDI learn has caught. Message thread, on a 10 ms timer; public so
    // tests can call it without a message loop. (CCs themselves move controls on the audio
    // thread, in processBlock.)
    void applyMidi();
    // Listening build: if Reset Knobs is on, puts the five reverb knobs back to the middle
    // and turns it off. Audio thread, each block (so a VST3 host hears it from process());
    // public for tests.
    void applyReverbReset() noexcept;
    // Reset All: while it is on (held), counts host samples; after a second of holding, puts
    // every parameter but Output Gain and Input Trim back to its default and turns it off.
    // Released sooner, nothing happens. Audio thread, each block; public for tests.
    void applyResetAll (int samples) noexcept;
    static constexpr double resetAllHoldSeconds = 1.0;

    // Reverb presets (listening build, presets/ReverbPresets.h). Message thread. Each returns
    // { ok, message } for the panel, except the list: [{ name, reverb, type }].
    juce::var reverbPresetList() const;
    juce::var reverbPresetSave (const juce::String& name);
    juce::var reverbPresetLoad (const juce::String& name, bool withReverb);
    juce::var reverbPresetDelete (const juce::String& name);
    // Where presets live; tests point it at a scratch folder.
    void setReverbPresetFolder (const juce::File& folder, bool useTrash = true) { reverbPresets = ReverbPresets (folder, useTrash); }

private:
    void timerCallback() override
    {
        applyMidi();
    }
    void receiveMidi (const juce::MidiBuffer& midi) noexcept;
    int parameterIndex (const juce::String& id) const;

    // Current value of a capsule or engine parameter, read lock-free on any thread.
    float value (const void* parameter) const noexcept;
    auto getter() const noexcept
    {
        return [this] (const auto& parameter) { return value (&parameter); };
    }

    juce::AudioProcessorValueTreeState parameters;
    // (parameter table entry, its atomic value), built once in the constructor.
    std::vector<std::pair<const void*, const std::atomic<float>*>> values;

    engine::TickDomain tickDomain;
    engine::Ramp ramp;
    bool ramping = false;
    float rampHeld = 0.0f;          // the bounce position for the current grid cell
    std::int64_t samplesSeen = 0;   // host samples since prepareToPlay, for the ramp's grid
    timelooper::Capsule capsule;
    dsp::OutputGain outputGain;
    dsp::OutputGain inputTrim;   // the same ramped gain, at the input
    std::atomic<float> inputPeak { 0.0f };
    engine::MidiLearn learn;
#if TIMELOOPER_TUNING
    // Reset Knobs and the knobs it resets (listening build), found once for the audio thread.
    juce::RangedAudioParameter* reverbReset = nullptr;
    std::array<juce::RangedAudioParameter*, 5> reverbKnobs {};
#endif
    // Reset All, and the parameters it resets, found once for the audio thread.
    juce::RangedAudioParameter* resetAll = nullptr;
    std::vector<juce::RangedAudioParameter*> resettable;
    double resetHoldSamples = 48000.0 * resetAllHoldSeconds;
    double resetHeld = 0.0;
    ReverbPresets reverbPresets;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
