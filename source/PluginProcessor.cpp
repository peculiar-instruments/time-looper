#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "params/Params.h"
#include <locale>
#include <sstream>

namespace
{
constexpr auto stateType = "TimeLooperState";
constexpr auto schemaKey = "schemaVersion";
constexpr int schemaVersion = 1;
constexpr auto draftOutputGainId = "draft_output_gain";

bool validateAndMigrateState (juce::XmlElement& xml)
{
    if (!xml.hasTagName (stateType) || xml.getStringAttribute (schemaKey) != juce::String (schemaVersion))
        return false;

    auto* gain = xml.getFirstChildElement();
    if (gain == nullptr || gain->getNextElement() != nullptr || !gain->hasTagName ("PARAM"))
        return false;

    const auto id = gain->getStringAttribute ("id");
    if (id != params::outputGain.id && id != draftOutputGainId)
        return false;

    // Reject the entire snapshot on bad input so the current parameter remains intact.
    // A classic-locale stream rejects non-finite spellings and overflow before DSP sees them.
    std::istringstream value (gain->getStringAttribute ("value").toStdString());
    value.imbue (std::locale::classic());
    float gainDb = 0.0f;
    if (!(value >> std::noskipws >> gainDb) || !value.eof()
        || gainDb < params::outputGain.minimum || gainDb > params::outputGain.maximum)
        return false;

    if (id == draftOutputGainId)
        gain->setAttribute ("id", params::outputGain.id);
    return true;
}

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout()
{
    const auto& gain = params::outputGain;
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID { gain.id, gain.versionHint }, gain.name,
        juce::NormalisableRange<float> { gain.minimum, gain.maximum, 0.0f, gain.skew },
        gain.defaultValue, juce::AudioParameterFloatAttributes{}.withLabel (gain.unit)));
    return layout;
}
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, stateType, makeParameterLayout()),
      outputGainDb (*parameters.getRawParameterValue (params::outputGain.id))
{
}

PluginProcessor::~PluginProcessor() = default;

const juce::String PluginProcessor::getName() const
{
    return JucePlugin_Name;
}

bool PluginProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool PluginProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool PluginProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double PluginProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int PluginProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int PluginProcessor::getCurrentProgram()
{
    return 0;
}

void PluginProcessor::setCurrentProgram (int index)
{
    juce::ignoreUnused (index);
}

const juce::String PluginProcessor::getProgramName (int index)
{
    juce::ignoreUnused (index);
    // Steinberg's VST3 validator fails plugins whose single default program has no name
    return "Default";
}

void PluginProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused (index, newName);
}

//==============================================================================
void PluginProcessor::prepareToPlay (double sampleRate, int)
{
    outputGain.prepare (sampleRate, outputGainDb.load (std::memory_order_relaxed));
}

void PluginProcessor::releaseResources() {}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto input = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) noexcept
#if defined(__clang__)
 #if __has_feature(realtime_sanitizer) && __has_cpp_attribute(clang::nonblocking)
    [[clang::nonblocking]]
 #endif
#endif
{
    juce::ScopedNoDenormals noDenormals;
    outputGain.process (buffer.getReadPointer (0),
                        buffer.getReadPointer (getTotalNumInputChannels() - 1),
                        buffer.getWritePointer (0), buffer.getWritePointer (1),
                        buffer.getNumSamples(), outputGainDb.load (std::memory_order_relaxed));
}

void PluginProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Keep the last rendered gain. On re-enable, ramp from it towards the latest parameter value.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
}

bool PluginProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

//==============================================================================
void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty (schemaKey, schemaVersion, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    if (auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && validateAndMigrateState (*xml))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
