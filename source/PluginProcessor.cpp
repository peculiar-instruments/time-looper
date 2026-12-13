#include "PluginProcessor.h"
#include "capsules/time-looper/Readouts.h"
#include "capsules/time-looper/TypedValue.h"
#include "PluginEditor.h"
#include "dsp/SafetyClip.h"
#include "params/Params.h"
#include "capsules/time-looper/Parameters.h"
#include "capsules/time-looper/MidiMap.h"
#include <algorithm>
#include <limits>
#include <locale>
#include <sstream>

namespace
{
constexpr auto stateType = "TimeLooperState";
constexpr auto schemaKey = "schemaVersion";
constexpr int schemaVersion = 1;
// The development ID of the output gain before #7 fixed it as output_gain; old states are migrated.
constexpr auto draftOutputGainId = "draft_output_gain";
// MIDI learn mappings, saved beside the parameters: <MIDI_MAP><MAP param channel cc/></MIDI_MAP>.
// Channel is 1..16 as people count them.
constexpr auto midiMapTag = "MIDI_MAP";

struct ParameterBounds
{
    const char* id;
    float minimum;
    float maximum;
};

namespace capsuleParams = timelooper::param;

// Engine parameters first, then the capsule's own table.
constexpr std::array engineFloats { &params::outputGain, &params::inputTrim };

constexpr auto parameterBounds = [] {
    std::array<ParameterBounds, engineFloats.size() + capsuleParams::floats.size()
                                    + capsuleParams::stepped.size() + capsuleParams::bools.size()> bounds {};
    std::size_t i = 0;
    for (const auto* p : engineFloats)
        bounds[i++] = { p->id, p->minimum, p->maximum };
    for (const auto* p : capsuleParams::floats)
        bounds[i++] = { p->id, p->minimum, p->maximum };
    for (const auto* p : capsuleParams::stepped)
        bounds[i++] = { p->id, 0.0f, static_cast<float> (p->count - 1) };
    for (const auto* p : capsuleParams::bools)
        bounds[i++] = { p->id, 0.0f, 1.0f };
    return bounds;
}();

// A prototype parameter ID (before v1.0.0) as released: proto_tune_rv_* became reverb_*,
// proto_tune_reverb reverb_algo, proto_tune_fade_floor fade_floor, and the other proto_*
// lost the prefix. Any other ID is returned as it is.
juce::String releasedId (const juce::String& id)
{
    if (id.startsWith ("proto_tune_rv_"))
        return "reverb_" + id.fromFirstOccurrenceOf ("proto_tune_rv_", false, false);
    if (id == "proto_tune_reverb")
        return "reverb_algo";
    if (id == "proto_tune_fade_floor")
        return "fade_floor";
    return id.startsWith ("proto_") ? id.fromFirstOccurrenceOf ("proto_", false, false) : id;
}

bool isValidState (juce::XmlElement& xml)
{
    if (!xml.hasTagName (stateType) || xml.getStringAttribute (schemaKey) != juce::String (schemaVersion))
        return false;

    // Migrate the development ID of the output gain.
    if (auto* draft = xml.getChildByAttribute ("id", draftOutputGainId);
        draft != nullptr && xml.getChildByAttribute ("id", params::outputGain.id) == nullptr)
        draft->setAttribute ("id", params::outputGain.id);

    // Migrate the prototype IDs (proto_*, renamed for v1.0.0), in parameters and MIDI mappings.
    for (auto* child : xml.getChildIterator())
    {
        if (child->hasTagName ("PARAM"))
            child->setAttribute ("id", releasedId (child->getStringAttribute ("id")));
        else if (child->hasTagName (midiMapTag))
            for (auto* entry : child->getChildWithTagNameIterator ("MAP"))
                entry->setAttribute ("param", releasedId (entry->getStringAttribute ("param")));
    }

    // Every known parameter may appear at most once, with a finite in-range value.
    // Unknown IDs (from a newer or older build) are skipped, not fatal.
    // Parameters missing from older states keep their current values.
    // Reject the entire snapshot on bad input so the current parameters remain intact.
    std::array<bool, parameterBounds.size()> seen {};
    int count = 0;
    for (const auto* child : xml.getChildIterator())
    {
        if (child->hasTagName (midiMapTag))
            continue;   // MIDI mappings: read separately, bad entries skipped
        if (!child->hasTagName ("PARAM"))
            return false;

        const auto id = child->getStringAttribute ("id");
        const auto* match = std::find_if (parameterBounds.begin(), parameterBounds.end(),
                                          [&] (const auto& bounds) { return id == bounds.id; });
        if (match == parameterBounds.end())
            continue;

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
    for (const auto* p : engineFloats)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { p->minimum, p->maximum, 0.0f, p->skew },
            p->defaultValue, juce::AudioParameterFloatAttributes {}.withLabel (p->unit)));

    for (const auto* p : capsuleParams::floats)
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { p->minimum, p->maximum, 0.0f, p->skew },
            p->defaultValue, juce::AudioParameterFloatAttributes {}.withLabel (p->unit)));

    // Stepped knobs are floats with whole-number steps, so the WebView knob drives them;
    // their text is the step name.
    for (const auto* p : capsuleParams::stepped)
    {
        const auto* stepped = p;
        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { p->id, p->versionHint }, p->name,
            juce::NormalisableRange<float> { 0.0f, static_cast<float> (p->count - 1), p->continuous ? 0.0f : 1.0f },
            static_cast<float> (p->defaultIndex),
            juce::AudioParameterFloatAttributes {}
                .withStringFromValueFunction ([stepped] (float value, int) {
                    const auto index = juce::jlimit (0, stepped->count - 1, juce::roundToInt (value));
                    // Clock between steps (Smooth): the rate itself.
                    if (stepped == &capsuleParams::clock && std::abs (value - static_cast<float> (index)) > 0.01f)
                        return juce::String (timelooper::clockNominalKHz (static_cast<double> (value)), 1) + " kHz";
                    return juce::String (stepped->labels[static_cast<std::size_t> (index)]);
                })
                .withValueFromStringFunction ([stepped] (const juce::String& text) {
                    for (int i = 0; i < stepped->count; ++i)
                        if (text.trim().equalsIgnoreCase (stepped->labels[static_cast<std::size_t> (i)]))
                            return static_cast<float> (i);
                    return text.getFloatValue();
                })));
    }

    for (const auto* p : capsuleParams::bools)
        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { p->id, p->versionHint }, p->name, p->defaultValue));
    return layout;
}

// How MIDI moves each parameter, and its default CC, in getParameters() order. Both come
// from midi/midi-map.json (capsules/time-looper/MidiMap.h), which covers every parameter.
static_assert (std::size (timelooper::midimap::entries) <= engine::MidiLearn::maxControls,
    "midi-map.json: more host parameters than MidiLearn's 64-bit control mask holds");
std::vector<engine::MidiControl> midiTargets (const juce::AudioProcessor& processor)
{
    using timelooper::midimap::MapKind;
    using timelooper::midimap::MapValues;
    std::vector<engine::MidiControl> controls;
    for (const auto* p : processor.getParameters())
    {
        const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (p);
        const auto id = ranged != nullptr ? ranged->getParameterID() : juce::String();
        const auto* entry = timelooper::midimap::find (id.toStdString());
        jassert (entry != nullptr);   // MidiMap.h checks this at compile time
        if (entry == nullptr)
        {
            controls.push_back ({});
            continue;
        }
        const auto kind = [&] {
            if (entry->reaction == timelooper::midimap::MapReaction::continuous)
                return engine::MidiTarget::continuous;
            if (entry->reaction == timelooper::midimap::MapReaction::momentary)
                return engine::MidiTarget::momentary;
            switch (entry->kind)
            {
                case MapKind::toggle: return engine::MidiTarget::toggle;
                case MapKind::trigger: return engine::MidiTarget::trigger;
                case MapKind::choice: return entry->values == MapValues::pedal ? engine::MidiTarget::switch3 : engine::MidiTarget::choice;
                case MapKind::continuous: break;
            }
            return engine::MidiTarget::continuous;
        }();
        controls.push_back ({ kind, entry->options, entry->cc });
        if (id == timelooper::param::clock.id)
            controls.back().zoneTops = timelooper::clockCcTops;
        else if (id == timelooper::param::rampShape.id)
            controls.back().zoneTops = timelooper::rampShapeCcTops;
    }
    return controls;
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
      learn (midiTargets (*this))
{
    const auto add = [this] (const auto* p) { values.emplace_back (p, &raw (parameters, p->id)); };
    for (const auto* p : engineFloats)
        add (p);
    for (const auto* p : capsuleParams::floats)
        add (p);
    for (const auto* p : capsuleParams::stepped)
        add (p);
    for (const auto* p : capsuleParams::bools)
        add (p);
#if TIMELOOPER_TUNING
    // Found once here: looking up by ID builds a String, which the audio thread must not.
    reverbReset = parameters.getParameter (capsuleParams::tuneReverbReset.id);
    const std::array knobs { &capsuleParams::tuneReverbSize, &capsuleParams::tuneReverbDecay, &capsuleParams::tuneReverbPreDelay,
                             &capsuleParams::tuneReverbHighCut, &capsuleParams::tuneReverbDiffusion };
    for (std::size_t i = 0; i < knobs.size(); ++i)
        reverbKnobs[i] = parameters.getParameter (knobs[i]->id);
#endif
    resetAll = parameters.getParameter (capsuleParams::resetAll.id);
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p);
            ranged != nullptr && ranged != resetAll && ranged->getParameterID() != params::outputGain.id && ranged->getParameterID() != params::inputTrim.id)
            resettable.push_back (ranged);
    startTimer (10);
}

//==============================================================================
// MIDI learn and the default CC map (engine/MidiLearn.h). CCs move parameters on the audio
// thread as they arrive (receiveMidi), so a VST3 host hears about it through the same process
// call; the message thread only arms learn, installs what was learned, and answers the UI.

int PluginProcessor::parameterIndex (const juce::String& id) const
{
    const auto& all = getParameters();
    for (int i = 0; i < all.size(); ++i)
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (all[i]); ranged != nullptr && ranged->getParameterID() == id)
            return i;
    return -1;
}

void PluginProcessor::midiLearn (const juce::String& id)
{
    if (const auto index = parameterIndex (id); index >= 0)
        learn.arm (index);
}

void PluginProcessor::midiCancelLearn() { learn.cancel(); }

void PluginProcessor::midiForget (const juce::String& id)
{
    if (const auto index = parameterIndex (id); index >= 0)
        learn.forget (index);
}

void PluginProcessor::midiForgetAll() { learn.forgetAll(); }

juce::var PluginProcessor::midiState() const
{
    const auto& all = getParameters();
    const auto idOf = [&] (int index) {
        const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (all[index]);
        return ranged != nullptr ? ranged->getParameterID() : juce::String();
    };
    auto* mappings = new juce::DynamicObject();
    for (const auto& m : learn.all())
    {
        const auto id = idOf (m.target);
        auto list = mappings->getProperty (id);
        if (!list.isArray())
            list = juce::Array<juce::var>();
        const auto channel = engine::midiChannelOf (m.slot) + 1;
        list.append ("CC " + juce::String (engine::midiControllerOf (m.slot)) + (channel > 1 ? " ch " + juce::String (channel) : juce::String()));
        mappings->setProperty (id, list);
    }
    // The default map's CC, for controls with nothing learned.
    auto* defaults = new juce::DynamicObject();
    for (int index = 0; index < all.size(); ++index)
        if (const auto cc = learn.defaultCc (index); cc >= 0 && !learn.learned (index))
            defaults->setProperty (idOf (index), "CC " + juce::String (cc));
    auto* state = new juce::DynamicObject();
    const auto armed = learn.armed();
    state->setProperty ("learning", armed >= 0 ? idOf (armed) : juce::String());
    state->setProperty ("mappings", juce::var (mappings));
    state->setProperty ("defaults", juce::var (defaults));
    return juce::var (state);
}

void PluginProcessor::applyMidi() { learn.takeLearned(); }

namespace
{
// A change the plugin makes itself, from the audio thread, with no gesture: off the message
// thread the VST3 wrapper reports it to the host in this process call's output parameter
// changes instead of calling the host's edit methods.
void setFromAudioThread (juce::AudioProcessorParameter& p, float value) noexcept
{
    if (!juce::approximatelyEqual (p.getValue(), value))
        p.setValueNotifyingHost (value);
}
}

void PluginProcessor::applyReverbReset() noexcept
{
#if TIMELOOPER_TUNING
    if (reverbReset == nullptr || reverbReset->getValue() < 0.5f)
        return;
    for (auto* knob : reverbKnobs)
        if (knob != nullptr)
            setFromAudioThread (*knob, knob->getDefaultValue());
    setFromAudioThread (*reverbReset, 0.0f);
#endif
}

void PluginProcessor::applyResetAll (int samples) noexcept
{
    if (resetAll == nullptr || resetAll->getValue() < 0.5f)
    {
        resetHeld = 0.0;
        return;
    }
    resetHeld += samples;
    if (resetHeld < resetHoldSamples)
        return;
    for (auto* p : resettable)
        setFromAudioThread (*p, p->getDefaultValue());
    setFromAudioThread (*resetAll, 0.0f);
    resetHeld = 0.0;
}

void PluginProcessor::receiveMidi (const juce::MidiBuffer& midi) noexcept
{
    // Raw bytes, so nothing is built or allocated: a CC is 0xBn, controller, value.
    const auto& all = getParameters();
    for (const auto meta : midi)
        if (meta.numBytes >= 3 && (meta.data[0] & 0xf0) == 0xb0)
            learn.handle (
                meta.data[0] & 0x0f, meta.data[1] & 0x7f, meta.data[2] & 0x7f,
                [&] (int index) { return all.getUnchecked (index)->getValue(); },
                [&] (int index, float value) { setFromAudioThread (*all.getUnchecked (index), value); });
    applyReverbReset();
}

juce::String PluginProcessor::describeParameter (const juce::String& id) const
{
    const auto get = getter();
    return juce::String (timelooper::readout::describe (id.toStdString(), timelooper::Capsule::read (get),
                                                        timelooper::Capsule::tickRate (get)));
}

juce::var PluginProcessor::positionForText (const juce::String& id, const juce::String& text) const
{
    auto* parameter = parameters.getParameter (id);
    const auto* target = parameters.getRawParameterValue (id);
    if (parameter == nullptr || target == nullptr)
        return {};
    // The readout as it would be with this knob at `position` and everything else as now.
    const auto describeAt = [&] (float position) {
        const auto moved = parameter->convertFrom0to1 (position);
        const auto get = [&] (const auto& entry) {
            for (const auto& [key, atomic] : values)
                if (key == &entry)
                    return atomic == target ? moved : atomic->load (std::memory_order_relaxed);
            return 0.0f;
        };
        auto shown = timelooper::readout::describe (id.toStdString(), timelooper::Capsule::read (get), timelooper::Capsule::tickRate (get));
        // Clock on its steps (Smooth off) has no readout of its own: the step names
        // ("16 kHz") are what it shows.
        if (shown.empty() && id == timelooper::param::clock.id)
            shown = capsuleParams::clock.labels[static_cast<std::size_t> (std::lround (position * static_cast<float> (capsuleParams::clock.count - 1)))];
        return shown;
    };
    const auto current = parameter->getValue();
    if (describeAt (current).empty())
        return {};
    const auto position = timelooper::typed::positionFor (text.toStdString(), describeAt, current);
    return position ? static_cast<double> (*position) : -1.0;
}

float PluginProcessor::value (const void* parameter) const noexcept
{
    for (const auto& [key, atomic] : values)
        if (key == parameter)
            return atomic->load (std::memory_order_relaxed);
    jassertfalse;
    return 0.0f;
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
void PluginProcessor::prepareToPlay (double sampleRate, int)
{
    // Nothing is allocated here: every buffer is sized in ticks and was allocated in the
    // constructor, independent of the host rate.
    const auto get = getter();
    tickDomain.prepare (sampleRate, timelooper::Capsule::mix (get), timelooper::Capsule::dryLevel (get));
    resetHoldSamples = (sampleRate > 0.0 ? sampleRate : 48000.0) * resetAllHoldSeconds;
    resetHeld = 0.0;
    tickDomain.setTickRate (timelooper::Capsule::tickRate (get));
    capsule.set (timelooper::Capsule::read (get));
    capsule.reset();
    ramp.prepare (sampleRate);
    ramping = false;
    samplesSeen = 0;
    outputGain.prepare (sampleRate, value (&params::outputGain));
    inputTrim.prepare (sampleRate, value (&params::inputTrim));
}

void PluginProcessor::releaseResources() {}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto input = layouts.getMainInputChannelSet();
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) noexcept
#if defined(__clang__)
 #if __has_feature(realtime_sanitizer) && __has_cpp_attribute(clang::nonblocking)
    [[clang::nonblocking]]
 #endif
#endif
{
    juce::ScopedNoDenormals noDenormals;
    receiveMidi (midi);
    applyResetAll (buffer.getNumSamples());
    const auto get = getter();
    capsule.set (timelooper::Capsule::read (get));
    tickDomain.setTickRate (timelooper::Capsule::tickRate (get));

    const auto samples = buffer.getNumSamples();
    auto* outLeft = buffer.getWritePointer (0);
    auto* outRight = buffer.getWritePointer (1);
    // A mono input feeds both sides; from here on the buffer is stereo.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, samples);

    inputTrim.process (outLeft, outRight, outLeft, outRight, samples, value (&params::inputTrim));
    auto peak = 0.0f;
    for (int i = 0; i < samples; ++i)
        peak = std::max ({ peak, std::abs (outLeft[i]), std::abs (outRight[i]) });
    for (auto shown = inputPeak.load (std::memory_order_relaxed);
         peak > shown && !inputPeak.compare_exchange_weak (shown, peak, std::memory_order_relaxed);)
    {
    }

    // Ramping moves Clock and Mix. It steps on a fixed grid of host samples counted from
    // prepareToPlay, never on block edges, so the sound doesn't depend on the block size.
    const auto bounce = timelooper::Capsule::ramp (get);
    if (bounce.any() && !ramping)
    {
        ramp.restart();   // a bounce starts at the knob
        rampHeld = 0.0f;
    }
    ramping = bounce.any();
    const auto mixKnob = timelooper::Capsule::mix (get);
    const auto clockKnob = get (capsuleParams::clock);
    const auto smooth = get (capsuleParams::smooth) > 0.5f;
    const auto dry = timelooper::Capsule::dryLevel (get);
    constexpr int grid = 32;
    for (int done = 0; done < samples;)
    {
        auto count = samples - done;
        auto mixNow = mixKnob;
        if (ramping)
        {
            // Each grid cell holds the value from its own start, however blocks cut it up.
            if (samplesSeen % grid == 0)
                rampHeld = ramp.value (bounce.shape);
            count = std::min (count, grid - static_cast<int> (samplesSeen % grid));
            const auto at = rampHeld;
            ramp.advance (count, bounce.speed);
            if (bounce.clock)
                tickDomain.setTickRate (timelooper::Capsule::tickRateAt (
                    timelooper::Capsule::bounce (clockKnob, 0.0f, static_cast<float> (capsuleParams::clock.count - 1), at, bounce.sweepTop), smooth));
            if (bounce.mix)
                mixNow = timelooper::Capsule::bounce (mixKnob, 0.0f, 1.0f, at, bounce.sweepTop);
        }
        tickDomain.process (capsule, outLeft + done, outRight + done, outLeft + done, outRight + done, count, mixNow, dry);
        done += count;
        samplesSeen += count;
    }
    // The loop window: measure a little more of the loop buffer, about 8 buffer samples per
    // host sample, so the whole loop is redrawn every 0.2 s or so at any block size.
    capsule.scanLoopDisplay (std::max (256, 8 * samples));
    outputGain.process (outLeft, outRight, outLeft, outRight, samples, value (&params::outputGain));
    // Dry and wet are both at unity at Mix noon, and the loop adds on top: keep the sum
    // under 0 dBFS without changing anything below the knee.
    dsp::safetyClip (outLeft, outRight, samples);
}

void PluginProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    // Learning and mapped controls still work while bypassed.
    receiveMidi (midi);
    applyResetAll (buffer.getNumSamples());
    // Keep the last rendered gain. On re-enable, ramp from it towards the latest parameter value.
    if (getTotalNumInputChannels() == 1)
        buffer.copyFrom (1, 0, buffer, 0, 0, buffer.getNumSamples());
    // Dry Kill holds even when bypassed (pedal p. 45), for a plugin on a parallel send.
    if (timelooper::Capsule::dryLevel (getter()) < 0.5f)
        buffer.clear();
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
    {
        auto* map = xml->createNewChildElement (midiMapTag);
        for (const auto& m : learn.all())
        {
            const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*> (getParameters()[m.target]);
            if (ranged == nullptr)
                continue;
            auto* entry = map->createNewChildElement ("MAP");
            entry->setAttribute ("param", ranged->getParameterID());
            entry->setAttribute ("channel", engine::midiChannelOf (m.slot) + 1);
            entry->setAttribute ("cc", engine::midiControllerOf (m.slot));
        }
        copyXmlToBinary (*xml, destData);
    }
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0)
        return;

    if (auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && isValidState (*xml))
    {
        // MIDI mappings: entries for unknown controls or out-of-range numbers are skipped.
        // A project saved without any is loaded as having none.
        std::vector<engine::MidiLearn::Mapping> mappings;
        if (auto* map = xml->getChildByName (midiMapTag))
        {
            for (const auto* entry : map->getChildWithTagNameIterator ("MAP"))
            {
                const auto channel = entry->getIntAttribute ("channel", 0) - 1;
                const auto cc = entry->getIntAttribute ("cc", -1);
                const auto index = parameterIndex (entry->getStringAttribute ("param"));
                if (index >= 0 && channel >= 0 && channel < engine::midiChannels && cc >= 0 && cc < engine::midiControllers)
                    mappings.push_back ({ engine::midiSlot (channel, cc), index });
            }
            xml->removeChildElement (map, true);
        }
        learn.replace (mappings);

        // Drop parameters this build doesn't know, so they aren't saved again.
        for (auto* child = xml->getFirstChildElement(); child != nullptr;)
        {
            auto* next = child->getNextElement();
            const auto id = child->getStringAttribute ("id");
            if (std::none_of (parameterBounds.begin(), parameterBounds.end(), [&] (const auto& b) { return id == b.id; }))
                xml->removeChildElement (child, true);
            child = next;
        }
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}

namespace
{
juce::var resultVar (const ReverbPresets::Result& result)
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("ok", result.ok);
    object->setProperty ("message", result.message);
    return juce::var (object);
}
}

// Presets read parameters in their own units and set them as host gestures, so a load is
// recorded by automation and undo like a knob move.
static ReverbPresets::Access presetAccess (juce::AudioProcessorValueTreeState& tree)
{
    return {
        [&tree] (const char* id) {
            auto* p = tree.getParameter (id);
            return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f;
        },
        [&tree] (const char* id, float value) {
            if (auto* p = tree.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (value));
                p->endChangeGesture();
            }
        },
    };
}

juce::var PluginProcessor::reverbPresetList() const
{
    return reverbPresets.list();
}

juce::var PluginProcessor::reverbPresetSave (const juce::String& name)
{
    return resultVar (reverbPresets.save (name, presetAccess (parameters)));
}

juce::var PluginProcessor::reverbPresetLoad (const juce::String& name, bool withReverb)
{
    return resultVar (reverbPresets.load (name, withReverb, presetAccess (parameters)));
}

juce::var PluginProcessor::reverbPresetDelete (const juce::String& name)
{
    return resultVar (reverbPresets.remove (name));
}
