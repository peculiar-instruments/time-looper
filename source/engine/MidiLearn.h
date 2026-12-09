#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

namespace engine
{
// MIDI learn (BEHAVIOUR.md "MIDI control", DIRECTION.md): an engine feature, so every
// capsule gets it. Two halves:
//
// MidiInbox, audio thread: every CC that arrives is noted in a fixed 16 x 128 table (one
// slot per channel and controller number), lock-free and allocation-free. Each slot keeps
// the latest value, the one before it, and counts of button presses, so a CC flood just
// overwrites values (the latest always wins) and a quick press-and-release between two
// looks is never lost. While learn is armed, the first CC to arrive is reported.
//
// MidiLearn, message thread: owns the mappings (one CC may drive several controls; a
// control may be driven by several CCs) and turns what the inbox saw into parameter
// changes, which the plugin applies as ordinary host parameter changes with gestures, so
// automation, undo and the GUI all agree. It never touches the audio thread.

constexpr int midiChannels = 16;
constexpr int midiControllers = 128;
constexpr int midiSlots = midiChannels * midiControllers;

constexpr int midiSlot (int channel, int controller) noexcept { return channel * midiControllers + controller; }
constexpr int midiChannelOf (int slot) noexcept { return slot / midiControllers; }
constexpr int midiControllerOf (int slot) noexcept { return slot % midiControllers; }

class MidiInbox
{
public:
    // Audio thread. channel 0..15, controller and value 0..127.
    void receive (int channel, int controller, int value) noexcept
    {
        if (channel < 0 || channel >= midiChannels || controller < 0 || controller >= midiControllers)
            return;
        const auto slot = midiSlot (channel, controller);
        const auto v = static_cast<std::uint32_t> (std::clamp (value, 0, 127));

        // Only this thread writes a slot, so read-modify-write needs no compare-exchange.
        auto& cell = slots[static_cast<std::size_t> (slot)];
        const auto old = cell.load (std::memory_order_relaxed);
        const auto previous = old & 0xffu;
        auto rises = (old >> 16) & 0xffu;
        auto presses = (old >> 24) & 0xffu;
        if (previous < 64 && v >= 64)
            rises = (rises + 1) & 0xffu;       // a press, for a control that toggles
        if (previous == 0 && v == 127)
            presses = (presses + 1) & 0xffu;   // a button press, for a switch that steps
        cell.store (v | (previous << 8) | (rises << 16) | (presses << 24), std::memory_order_relaxed);
        dirty[static_cast<std::size_t> (slot / 64)].fetch_or (std::uint64_t { 1 } << (slot % 64), std::memory_order_release);

        if (auto waiting = waitingForCc; armed.load (std::memory_order_relaxed) == waitingForCc)
            armed.compare_exchange_strong (waiting, slot, std::memory_order_acq_rel);
    }

    // Message thread.
    void armLearn() noexcept { armed.store (waitingForCc, std::memory_order_release); }
    void cancelLearn() noexcept { armed.store (notArmed, std::memory_order_release); }
    // The slot that answered learn (first CC wins), or -1. Disarms once taken.
    int takeLearned() noexcept
    {
        auto slot = armed.load (std::memory_order_acquire);
        if (slot < 0)
            return -1;
        return armed.compare_exchange_strong (slot, notArmed, std::memory_order_acq_rel) ? slot : -1;
    }

    struct Reading
    {
        int value, previous, rises, presses;
    };

    static Reading unpack (std::uint32_t packed) noexcept
    {
        return { static_cast<int> (packed & 0xffu), static_cast<int> ((packed >> 8) & 0xffu),
                 static_cast<int> ((packed >> 16) & 0xffu), static_cast<int> ((packed >> 24) & 0xffu) };
    }

    Reading read (int slot) const noexcept { return unpack (slots[static_cast<std::size_t> (slot)].load (std::memory_order_acquire)); }

    // Calls f (slot, reading) for every slot that changed since the last drain.
    template <typename F>
    void drain (F&& f)
    {
        for (std::size_t word = 0; word < dirty.size(); ++word)
        {
            auto bits = dirty[word].exchange (0, std::memory_order_acquire);
            while (bits != 0)
            {
                const auto bit = std::countr_zero (bits);
                bits &= bits - 1;
                const auto slot = static_cast<int> (word * 64) + bit;
                f (slot, read (slot));
            }
        }
    }

private:
    static constexpr int notArmed = -1;
    static constexpr int waitingForCc = -2;

    // value | previous << 8 | rises << 16 | presses << 24
    std::array<std::atomic<std::uint32_t>, midiSlots> slots {};
    std::array<std::atomic<std::uint64_t>, midiSlots / 64> dirty {};
    std::atomic<int> armed { notArmed };
};

// How a CC moves each kind of control (decided with thegdyne, 2026-12-09/10).
enum class MidiTarget
{
    continuous,   // knobs, Clock: 0..127 across the range; picks up after a load
    switch3,      // 3-way switches: the pedal's values 0-1 / 2 / >2, or a button press steps and wraps
    toggle,       // on/off: each button press toggles
    momentary     // Overdub: on while the button is held (value >= 64)
};

class MidiLearn
{
public:
    struct Mapping
    {
        int slot;
        int target;
        bool operator== (const Mapping&) const = default;
    };

    explicit MidiLearn (std::vector<MidiTarget> kinds) : targets (std::move (kinds)), pickup (targets.size(), false) {}

    std::size_t size() const noexcept { return targets.size(); }

    // Arm one control (any other is disarmed). The next CC to arrive is mapped to it.
    void arm (MidiInbox& inbox, int target)
    {
        const std::scoped_lock lock (mutex);
        if (target < 0 || target >= static_cast<int> (targets.size()))
            return;
        armedTarget = target;
        inbox.armLearn();
    }

    void cancel (MidiInbox& inbox)
    {
        const std::scoped_lock lock (mutex);
        armedTarget = -1;
        inbox.cancelLearn();
    }

    int armed() const
    {
        const std::scoped_lock lock (mutex);
        return armedTarget;
    }

    void forget (int target)
    {
        const std::scoped_lock lock (mutex);
        std::erase_if (mappings, [&] (const Mapping& m) { return m.target == target; });
    }

    void forgetAll()
    {
        const std::scoped_lock lock (mutex);
        mappings.clear();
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
    }

    // After a project or preset loads, mapped knobs and switches wait until the hardware
    // reaches their saved value before they follow it, so nothing jumps.
    void startPickup()
    {
        const std::scoped_lock lock (mutex);
        std::fill (pickup.begin(), pickup.end(), true);
    }

    // Message thread, on a timer. current (target) is the control's value 0..1; set
    // (target, value 0..1) changes it.
    template <typename Current, typename Set>
    void apply (MidiInbox& inbox, Current&& current, Set&& set)
    {
        const std::scoped_lock lock (mutex);
        if (const auto slot = inbox.takeLearned(); slot >= 0 && armedTarget >= 0)
        {
            learnLocked (slot, armedTarget);
            armedTarget = -1;
            // The press that taught it is not also a command.
            const auto reading = inbox.read (slot);
            seenRises[static_cast<std::size_t> (slot)] = reading.rises;
            seenPresses[static_cast<std::size_t> (slot)] = reading.presses;
            skip = slot;
        }
        inbox.drain ([&] (int slot, MidiInbox::Reading reading) {
            const auto index = static_cast<std::size_t> (slot);
            const auto rises = (reading.rises - seenRises[index]) & 0xff;
            const auto presses = (reading.presses - seenPresses[index]) & 0xff;
            seenRises[index] = reading.rises;
            seenPresses[index] = reading.presses;
            if (slot == skip)
            {
                skip = -1;
                return;
            }
            for (const auto& m : mappings)
                if (m.slot == slot)
                    move (m.target, reading, rises, presses, current, set);
        });
        skip = -1;
    }

private:
    void learnLocked (int slot, int target)
    {
        std::erase_if (mappings, [&] (const Mapping& m) { return m.target == target; });
        mappings.push_back ({ slot, target });
        pickup[static_cast<std::size_t> (target)] = false;
    }

    template <typename Current, typename Set>
    void move (int target, MidiInbox::Reading reading, int rises, int presses, Current& current, Set& set)
    {
        const auto index = static_cast<std::size_t> (target);
        const auto now = static_cast<float> (current (target));
        switch (targets[index])
        {
            case MidiTarget::continuous:
            {
                const auto goal = static_cast<float> (reading.value) / 127.0f;
                if (pickup[index])
                {
                    // Picked up once the hardware is within a step of the value or has
                    // just passed it.
                    const auto before = static_cast<float> (reading.previous) / 127.0f;
                    const auto close = std::abs (goal - now) <= 1.0f / 127.0f + 1.0e-4f;
                    const auto crossed = (before - now) * (goal - now) <= 0.0f && reading.previous != reading.value;
                    if (!close && !crossed)
                        return;
                    pickup[index] = false;
                }
                set (target, goal);
                return;
            }
            case MidiTarget::switch3:
            {
                const auto position = std::clamp (static_cast<int> (std::lround (now * 2.0f)), 0, 2);
                if (presses > 0)
                {
                    pickup[index] = false;
                    set (target, static_cast<float> ((position + presses) % 3) / 2.0f);
                    return;
                }
                if (reading.value == 0 && reading.previous == 127)
                    return;   // a button's release
                const auto goal = reading.value <= 1 ? 0 : reading.value == 2 ? 1 : 2;
                if (pickup[index])
                {
                    if (goal != position)
                        return;
                    pickup[index] = false;
                }
                set (target, static_cast<float> (goal) / 2.0f);
                return;
            }
            case MidiTarget::toggle:
                if (rises % 2 == 1)
                    set (target, now >= 0.5f ? 0.0f : 1.0f);
                return;
            case MidiTarget::momentary:
                set (target, reading.value >= 64 ? 1.0f : 0.0f);
                return;
        }
    }

    mutable std::mutex mutex;
    std::vector<MidiTarget> targets;
    std::vector<bool> pickup;
    std::vector<Mapping> mappings;
    std::array<int, midiSlots> seenRises {};
    std::array<int, midiSlots> seenPresses {};
    int armedTarget = -1;
    int skip = -1;
};
}
