#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "params/Params.h"
#include <algorithm>
#include <limits>
#include <locale>
#include <sstream>

namespace
{
constexpr auto stateType = "TimeLooperState";
constexpr auto schemaKey = "schemaVersion";
constexpr int schemaVersion = 1;

struct ParameterBounds
{
    const char* id;
    float minimum;
    float maximum;
};

constexpr auto parameterBounds = [] {
    std::array<ParameterBounds, params::floats.size() + params::stepped.size() + params::bools.size()> bounds {};
    std::size_t i = 0;
    for (const auto* p : params::floats)
        bounds[i++] = { p->id, p->minimum, p->maximum };
    for (const auto* p : params::stepped)
        bounds[i++] = { p->id, 0.0f, static_cast<float> (p->count - 1) };
    for (const auto* p : params::bools)
        bounds[i++] = { p->id, 0.0f, 1.0f };
    return bounds;
}();

bool isValidState (const juce::XmlElement& xml)
{
    if (!xml.hasTagName (stateType) || xml.getStringAttribute (schemaKey) != juce::String (schemaVersion))
        return false;

    // Every child must be a known parameter, at most once, with a finite in-range value.
    // Parameters missing from older states keep their current values.
    // Reject the entire snapshot on bad input so the current parameters remain intact.
    std::array<bool, parameterBounds.size()> seen {};
    int count = 0;
    for (const auto* child : xml.getChildIterator())
    {
        if (!child->hasTagName ("PARAM"))
            return false;

        const auto id = child->getStringAttribute ("id");
        const auto* match = std::find_if (parameterBounds.begin(), parameterBounds.end(),
                                          [&] (const auto& bounds) { return id == bounds.id; });
        if (match == parameterBounds.end())
            return false;

        auto& wasSeen = seen[static_cast<std::size_t> (match - parameterBounds.begin())];
        if (wasSeen)
            return false;
        wasSeen = true;

        // A classic-locale stream rejects non-finite spellings and overflow before DSP sees them.
        std::istringstream value (child->getStringAttribute ("value").toStdString());
        value.imbue (std::locale::classic());
        float number = 0.0f;
        if (!((value >> std::noskipws >> number) && value.eof() && number >= match->minimum && number <= match->maximum))
            return false;
        ++count;
    }
    return count > 0;
}

juce::AudioProcessorValueTreeState::ParameterLayout makeParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (const auto* p : params::floats)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { p->minimum, p->maximum, 0.0f, p->skew },
            p->defaultValue, juce::AudioParameterFloatAttributes {}.withLabel (p->unit)));

    // Stepped knobs are floats with whole-number steps, so the WebView knob drives them;
    // their text is the step name.
    for (const auto* p : params::stepped)
    {
        const auto* stepped = p;
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { 0.0f, static_cast<float> (p->count - 1), 1.0f },
            static_cast<float> (p->defaultIndex),
            juce::AudioParameterFloatAttributes {}
                .withStringFromValueFunction ([stepped] (float value, int) {
                    const auto index = juce::jlimit (0, stepped->count - 1, juce::roundToInt (value));
                    return juce::String (stepped->labels[static_cast<std::size_t> (index)]);
                })
                .withValueFromStringFunction ([stepped] (const juce::String& text) {
                    for (int i = 0; i < stepped->count; ++i)
                        if (text.trim().equalsIgnoreCase (stepped->labels[static_cast<std::size_t> (i)]))
                            return static_cast<float> (i);
                    return text.getFloatValue();
                })));
    }

    for (const auto* p : params::bools)
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { p->id, p->versionHint }, p->name, p->defaultValue));
    return layout;
}

const std::atomic<float>& raw (juce::AudioProcessorValueTreeState& state, const char* id)
{
    auto* value = state.getRawParameterValue (id);
    jassert (value != nullptr);
    return *value;
}
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, stateType, makeParameterLayout()),
      outputGainDb (raw (parameters, params::outputGain.id)),
      mixPercent (raw (parameters, params::mix.id)),
      clockStep (raw (parameters, params::clock.id)),
      wetModeIndex (raw (parameters, params::wetMode.id)),
      wetTimePercent (raw (parameters, params::wetTime.id)),
      wetModifyPercent (raw (parameters, params::wetModify.id)),
      wetFreezeFlag (raw (parameters, params::wetFreeze.id)),
      routingIndex (raw (parameters, params::routing.id)),
      loopOnFlag (raw (parameters, params::loopOn.id)),
      loopLengthPercent (raw (parameters, params::loopLength.id)),
      loopSpeedIndex (raw (parameters, params::loopSpeed.id))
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
    // The loop plays and frozen sound holds with no input, so the host must keep calling us.
    return std::numeric_limits<double>::infinity();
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
namespace
{
float load (const std::atomic<float>& value) noexcept
{
    return value.load (std::memory_order_relaxed);
}

int loadIndex (const std::atomic<float>& value) noexcept
{
    return static_cast<int> (std::lround (load (value)));
}
}

timelooper::Settings PluginProcessor::readSettings() const noexcept
{
    timelooper::Settings settings;
    settings.wetMode = loadIndex (wetModeIndex) == 1 ? timelooper::WetMode::delay : timelooper::WetMode::reverb;
    settings.wetTime = load (wetTimePercent) / 100.0f;
    settings.wetModify = load (wetModifyPercent) / 100.0f;
    settings.wetFreeze = load (wetFreezeFlag) > 0.5f;
    const auto route = loadIndex (routingIndex);
    settings.routing = route == 1 ? timelooper::Routing::loop : route == 2 ? timelooper::Routing::both : timelooper::Routing::input;
    settings.loopOn = load (loopOnFlag) > 0.5f;
    settings.loopLength = load (loopLengthPercent) / 100.0f;
    settings.loopSpeed = loadIndex (loopSpeedIndex);
    return settings;
}

float PluginProcessor::mixTarget() const noexcept
{
    return juce::jlimit (0.0f, 1.0f, load (mixPercent) / 100.0f);
}

void PluginProcessor::prepareToPlay (double sampleRate, int)
{
    // Nothing is allocated here: every buffer is sized in ticks and was allocated in the
    // constructor, independent of the host rate.
    clock.prepare (sampleRate);
    capsule.set (readSettings());
    capsule.reset();
    heldLeft = heldRight = 0.0f;
    mixNow = mixTarget();
    mixStep = static_cast<float> (1.0 / (0.020 * sampleRate));
    outputGain.prepare (sampleRate, load (outputGainDb));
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
    capsule.set (readSettings());
    clock.setTickRate (timelooper::clockStepHz (loadIndex (clockStep)));
    const auto target = mixTarget();

    const auto samples = buffer.getNumSamples();
    const auto* inLeft = buffer.getReadPointer (0);
    const auto* inRight = buffer.getReadPointer (getTotalNumInputChannels() - 1);
    auto* outLeft = buffer.getWritePointer (0);
    auto* outRight = buffer.getWritePointer (1);

    auto mixAngle = mixNow * juce::MathConstants<float>::halfPi;
    auto dryGain = std::cos (mixAngle);
    auto wetGain = std::sin (mixAngle);

    for (int i = 0; i < samples; ++i)
    {
        const auto left = inLeft[i];
        const auto right = inRight[i];

        // Sample-and-hold in and out of the tick domain, no filters: the input is held
        // for every tick that falls in this sample, and the output holds the last tick.
        for (auto due = clock.advance(); due > 0; --due)
            capsule.tick (left, right, heldLeft, heldRight);

        if (mixNow < target || mixNow > target)
        {
            mixNow = mixNow < target ? std::min (target, mixNow + mixStep) : std::max (target, mixNow - mixStep);
            mixAngle = mixNow * juce::MathConstants<float>::halfPi;
            dryGain = std::cos (mixAngle);
            wetGain = std::sin (mixAngle);
        }

        // The dry signal never enters the tick domain: zero latency.
        outLeft[i] = dryGain * left + wetGain * heldLeft;
        outRight[i] = dryGain * right + wetGain * heldRight;
    }

    outputGain.process (outLeft, outRight, outLeft, outRight, samples, load (outputGainDb));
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
        xml != nullptr && isValidState (*xml))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
