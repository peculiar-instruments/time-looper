#pragma once

#include "capsules/time-looper/TimeLooperCapsule.h"
#include "dsp/OutputGain.h"
#include "engine/TickClock.h"
#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor : public juce::AudioProcessor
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

private:
    timelooper::Settings readSettings() const noexcept;
    float mixTarget() const noexcept;

    juce::AudioProcessorValueTreeState parameters;
    const std::atomic<float>& outputGainDb;
    const std::atomic<float>& mixPercent;
    const std::atomic<float>& clockStep;
    const std::atomic<float>& wetModeIndex;
    const std::atomic<float>& wetTimePercent;
    const std::atomic<float>& wetModifyPercent;
    const std::atomic<float>& wetFreezeFlag;
    const std::atomic<float>& routingIndex;
    const std::atomic<float>& loopOnFlag;
    const std::atomic<float>& loopLengthPercent;
    const std::atomic<float>& loopSpeedIndex;

    engine::TickClock clock;
    timelooper::Capsule capsule;
    dsp::OutputGain outputGain;
    float mixNow = 0.0f;
    float mixStep = 0.0f;
    float heldLeft = 0.0f;
    float heldRight = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};
