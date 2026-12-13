#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

namespace engine
{
// MIDI learn and the default CC map (BEHAVIOUR.md "MIDI control", DIRECTION.md): an engine
// feature, so every capsule gets it.
//
// CCs move controls on the audio thread, inside processBlock, as they arrive: the plugin
// calls handle() for each CC and sets the parameter there, so a VST3 host hears about it
// through the output parameter changes of that same process call. That is VST3's way for a
// plug-in's own changes made while processing. Changing parameters from the message thread
// instead made JUCE call the host's IComponentHandler from a thread the host does not own
// (on Linux with no editor open, JUCE runs its own message thread), and Bitwig's audio
// thread hung (2026-12-12).
//
// The audio-thread side is lock-free and allocation-free: learned mappings are published as
// one bit mask of controls per CC (channel and number), in atomics; the default map is a
// fixed table. The message thread owns the mapping list (saved with the project, shown in
// the UI), arms and cancels learn, and installs a learned mapping once the audio thread has
// caught the CC that teaches it. One CC may drive several controls, and a control may be
// driven by several CCs.

constexpr int midiChannels = 16;
constexpr int midiControllers = 128;
constexpr int midiSlots = midiChannels * midiControllers;

constexpr int midiSlot (int channel, int controller) noexcept { return channel * midiControllers + controller; }
constexpr int midiChannelOf (int slot) noexcept { return slot / midiControllers; }
constexpr int midiControllerOf (int slot) noexcept { return slot % midiControllers; }

// How a CC moves each kind of control. Set by the kind in midi/midi-map.json (decided with
// thegdyne 2026-12-09/10). Toggles flip on each press again since 2026-12-12: following the
// value drifted out of step with the controller (defaults that start on, mouse changes,
// project loads, the same control on several controller pages).
enum class MidiTarget
{
    continuous,   // knobs: 0..127 across the range; jumps to the incoming value
    switch3,      // the pedal's 3-way switches: its values 0-1 / 2 / >2, or a button press steps and wraps
    choice,       // other named positions: 0..127 split evenly
    toggle,       // flips on each press (the value crossing from below 64 to 64 or above); the release is ignored
    momentary,    // on while held: >= 64 on, < 64 off (Overdub)
    trigger       // fires on a value >= 64; the release is ignored
};

struct MidiControl
{
    MidiTarget kind = MidiTarget::continuous;
    int steps = 0;        // positions, for a choice
    int defaultCc = -1;   // the default map's CC (any channel), or -1
    // For a continuous control with named points (Clock's steps, Ramp Shape's shapes): the
    // highest CC value of each point's range, left to right. Each range lands on its point,
    // and values move linearly between the range edges, so a step rounds to the published
    // range and a morph or Smooth still glides. Empty = 0..127 evenly across the range.
    std::span<const int> zoneTops {};
};

class MidiLearn
{
public:
    // Controls are bits in a 64-bit mask. A capsule checks its count at compile time against
    // this (static_assert next to its midiTargets).
    static constexpr std::size_t maxControls = 64;

    struct Mapping
    {
        int slot;
        int target;
        bool operator== (const Mapping&) const = default;
    };

    explicit MidiLearn (std::vector<MidiControl> controls) : targets (std::move (controls))
    {
        defaultTarget.fill (-1);
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (const auto cc = targets[i].defaultCc; cc >= 0 && cc < midiControllers)
                defaultTarget[static_cast<std::size_t> (cc)] = static_cast<int> (i);
    }

    // The default map's CC for a control, or -1.
    int defaultCc (int target) const noexcept
    {
        return target >= 0 && target < static_cast<int> (targets.size()) ? targets[static_cast<std::size_t> (target)].defaultCc : -1;
    }

    std::size_t size() const noexcept { return targets.size(); }

    //==============================================================================
    // Message thread.

    // Arm one control (any other is disarmed). The next CC to arrive is mapped to it.
    void arm (int target)
    {
        const std::scoped_lock lock (mutex);
        if (target < 0 || target >= static_cast<int> (targets.size()))
            return;
        armedTarget = target;
        armedSlot.store (waitingForCc, std::memory_order_release);
    }

    void cancel()
    {
        const std::scoped_lock lock (mutex);
        armedTarget = -1;
        armedSlot.store (notArmed, std::memory_order_release);
    }

    int armed() const
    {
        const std::scoped_lock lock (mutex);
        return armedTarget;
    }

    // Installs the mapping once the audio thread has caught its CC. Call on a timer.
    // Returns whether a mapping was learned.
    bool takeLearned()
    {
        const std::scoped_lock lock (mutex);
        const auto slot = armedSlot.load (std::memory_order_acquire);
        if (slot < 0 || armedTarget < 0)
            return false;
        learnLocked (slot, armedTarget);   // published before the CC is released below
        armedTarget = -1;
        armedSlot.store (notArmed, std::memory_order_release);
        return true;
    }

    // Forgetting a control's mappings, or all of them, gives its default back.
    void forget (int target)
    {
        const std::scoped_lock lock (mutex);
        std::erase_if (mappings, [&] (const Mapping& m) { return m.target == target; });
        publishLocked();
    }

    void forgetAll()
    {
        const std::scoped_lock lock (mutex);
        mappings.clear();
        publishLocked();
    }

    // Learning again replaces the control's old mapping.
    void learn (int slot, int target)
    {
        const std::scoped_lock lock (mutex);
        learnLocked (slot, target);
    }

    std::vector<Mapping> all() const
    {
        const std::scoped_lock lock (mutex);
        return mappings;
    }

    // Replaces every mapping (loading a project). Out-of-range entries are skipped.
    void replace (const std::vector<Mapping>& loaded)
    {
        const std::scoped_lock lock (mutex);
        mappings.clear();
        for (const auto& m : loaded)
            if (m.slot >= 0 && m.slot < midiSlots && m.target >= 0 && m.target < static_cast<int> (targets.size())
                && std::find (mappings.begin(), mappings.end(), m) == mappings.end())
                mappings.push_back (m);
        publishLocked();
    }

    // Whether a control has a learned mapping (and so its default is off).
    bool learned (int target) const
    {
        const std::scoped_lock lock (mutex);
        return std::any_of (mappings.begin(), mappings.end(), [&] (const Mapping& m) { return m.target == target; });
    }

    //==============================================================================
    // Audio thread: one CC, in the order they arrive. current (target) is the control's
    // value 0..1; set (target, value 0..1) changes it. channel 0..15.
    template <typename Current, typename Set>
    void handle (int channel, int controller, int value, Current&& current, Set&& set) noexcept
    {
        if (channel < 0 || channel >= midiChannels || controller < 0 || controller >= midiControllers)
            return;
        const auto slot = midiSlot (channel, controller);
        const auto v = std::clamp (value, 0, 127);
        auto& last = previous[static_cast<std::size_t> (slot)];
        const auto before = static_cast<int> (last);
        last = static_cast<std::uint8_t> (v);

        // Learn: the first CC wins. It, and any more on the same CC, are not commands until
        // the message thread has installed the mapping.
        auto caught = armedSlot.load (std::memory_order_acquire);
        if (caught == waitingForCc && armedSlot.compare_exchange_strong (caught, slot, std::memory_order_acq_rel))
            return;
        if (caught == slot)
            return;

        // A learned CC moves only its learned controls; otherwise the default map, on every
        // channel, for a control with nothing learned.
        auto mask = learnedMask[static_cast<std::size_t> (slot)].load (std::memory_order_acquire);
        if (mask == 0)
            if (const auto target = defaultTarget[static_cast<std::size_t> (controller)];
                target >= 0 && (learnedTargets.load (std::memory_order_acquire) & bit (target)) == 0)
                mask = bit (target);
        while (mask != 0)
        {
            const auto target = std::countr_zero (mask);
            mask &= mask - 1;
            move (target, v, before, current, set);
        }
    }

private:
    static constexpr int notArmed = -1;
    static constexpr int waitingForCc = -2;

    static constexpr std::uint64_t bit (int target) noexcept { return std::uint64_t { 1 } << target; }

    void learnLocked (int slot, int target)
    {
        std::erase_if (mappings, [&] (const Mapping& m) { return m.target == target; });
        mappings.push_back ({ slot, target });
        publishLocked();
    }

    // Writes the mapping list into the audio thread's masks.
    void publishLocked()
    {
        std::array<std::uint64_t, midiSlots> masks {};
        std::uint64_t controls = 0;
        for (const auto& m : mappings)
        {
            masks[static_cast<std::size_t> (m.slot)] |= bit (m.target);
            controls |= bit (m.target);
        }
        for (std::size_t i = 0; i < masks.size(); ++i)
            learnedMask[i].store (masks[i], std::memory_order_release);
        learnedTargets.store (controls, std::memory_order_release);
    }

    // 0..1 for a CC value, by zone (MidiControl::zoneTops): the edge between zones k and k+1
    // (top k + 0.5) is position (k + 0.5) / (points - 1); CC 0 is 0 and CC 127 is 1.
    static float zonePosition (std::span<const int> tops, int value) noexcept
    {
        const auto last = static_cast<float> (tops.size() - 1);
        const auto v = static_cast<float> (value);
        auto fromX = 0.0f, fromY = 0.0f;
        for (std::size_t k = 0; k + 1 < tops.size(); ++k)
        {
            const auto x = static_cast<float> (tops[k]) + 0.5f;
            const auto y = (static_cast<float> (k) + 0.5f) / last;
            if (v < x)
                return fromY + (y - fromY) * (v - fromX) / (x - fromX);
            fromX = x;
            fromY = y;
        }
        return fromY + (1.0f - fromY) * (v - fromX) / (127.0f - fromX);
    }

    template <typename Current, typename Set>
    void move (int target, int value, int before, Current& current, Set& set) noexcept
    {
        const auto& control = targets[static_cast<std::size_t> (target)];
        const auto now = static_cast<float> (current (target));
        switch (control.kind)
        {
            case MidiTarget::continuous:
                set (target, control.zoneTops.empty() ? static_cast<float> (value) / 127.0f : zonePosition (control.zoneTops, value));
                return;
            case MidiTarget::switch3:
            {
                const auto position = std::clamp (static_cast<int> (std::lround (now * 2.0f)), 0, 2);
                if (before == 0 && value == 127)
                {
                    // A button press steps to the next position and wraps.
                    set (target, static_cast<float> ((position + 1) % 3) / 2.0f);
                    return;
                }
                if (before == 127 && value == 0)
                    return;   // a button's release
                const auto goal = value <= 1 ? 0 : value == 2 ? 1 : 2;
                set (target, static_cast<float> (goal) / 2.0f);
                return;
            }
            case MidiTarget::choice:
            {
                const auto steps = std::max (control.steps, 2);
                const auto goal = std::min (value * steps / 128, steps - 1);
                set (target, static_cast<float> (goal) / static_cast<float> (steps - 1));
                return;
            }
            case MidiTarget::toggle:
                if (value >= 64 && before < 64)
                    set (target, now >= 0.5f ? 0.0f : 1.0f);
                return;
            case MidiTarget::momentary:
                set (target, value >= 64 ? 1.0f : 0.0f);
                return;
            case MidiTarget::trigger:
                if (value >= 64)
                    set (target, 1.0f);
                return;
        }
    }

    const std::vector<MidiControl> targets;
    std::array<int, midiControllers> defaultTarget {};

    // Shared, lock-free.
    std::array<std::atomic<std::uint64_t>, midiSlots> learnedMask {};
    std::atomic<std::uint64_t> learnedTargets { 0 };
    std::atomic<int> armedSlot { notArmed };   // notArmed, waitingForCc, or the CC caught

    // Audio thread only: each CC's last value, to tell a button press from a turn.
    std::array<std::uint8_t, midiSlots> previous {};

    // Message thread.
    mutable std::mutex mutex;
    std::vector<Mapping> mappings;
    int armedTarget = -1;
};
}
