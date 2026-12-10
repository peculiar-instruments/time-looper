#pragma once

#include "reverbs/EightLineReverb.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <tuple>

namespace timelooper
{
// What a reverb must provide to sit in the slot. Everything runs per tick on the audio
// thread, so none of it may allocate or lock; a reverb allocates its lines when it is built.
//
// - name: shown on the selector.
// - set (time, modify, freeze): called every tick with the knobs (0..1) and Freeze.
// - setSpread (on, width): Spread and Stereo Width (0..1).
// - tick (inL, inR, outL, outR): one tick of stereo audio.
// - reset (): clear at once, from the message thread or prepare.
// - startClear / clearStep / clearDone: clear a chunk per tick while the reverb is silent.
// - decayTicksFor (time): rough RT60 in ticks, for the Time readout.
template <typename T>
concept SlotReverb = std::default_initializable<T>
                     && requires (T reverb, const T constReverb, float value, bool flag, float& out) {
                            { T::name } -> std::convertible_to<const char*>;
                            reverb.set (value, value, flag);
                            reverb.setSpread (flag, value);
                            reverb.tick (value, value, out, out);
                            reverb.reset();
                            reverb.startClear();
                            { reverb.clearStep() } -> std::same_as<bool>;
                            { constReverb.clearDone() } -> std::same_as<bool>;
                            { T::decayTicksFor (value) } -> std::convertible_to<double>;
                        };

// The wet engine's reverb slot: holds every reverb in the list below and plays the
// selected one. To add a reverb, write a class that meets SlotReverb in reverbs/ and add it
// to the list; the selector picks it up. The first one in the list is the default.
template <SlotReverb... Reverbs>
class ReverbSlotOf
{
public:
    static constexpr std::size_t count = sizeof...(Reverbs);
    static constexpr std::size_t defaultAlgorithm = 0;
    static constexpr std::array<const char*, count> names { Reverbs::name... };

    // Which reverb plays. Out-of-range picks fall back to the default.
    void select (std::size_t algorithm) noexcept { selected = algorithm < count ? algorithm : defaultAlgorithm; }
    std::size_t current() const noexcept { return selected; }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        onSelected ([&] (auto& reverb) { reverb.set (time, modify, freezeOn); });
    }

    void setSpread (bool on, float width) noexcept
    {
        onSelected ([&] (auto& reverb) { reverb.setSpread (on, width); });
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        onSelected ([&] (auto& reverb) { reverb.tick (inL, inR, outL, outR); });
    }

    void reset() noexcept
    {
        onSelected ([] (auto& reverb) { reverb.reset(); });
    }

    void startClear() noexcept
    {
        onSelected ([] (auto& reverb) { reverb.startClear(); });
    }

    bool clearStep() noexcept
    {
        auto done = true;
        onSelected ([&] (auto& reverb) { done = reverb.clearStep(); });
        return done;
    }

    bool clearDone() const noexcept
    {
        auto done = true;
        onSelected ([&] (const auto& reverb) { done = reverb.clearDone(); });
        return done;
    }

    static double decayTicksFor (std::size_t algorithm, float time) noexcept
    {
        auto ticks = 0.0;
        std::size_t index = 0;
        ((index++ == algorithm ? (void) (ticks = Reverbs::decayTicksFor (time)) : (void) 0), ...);
        return ticks;
    }

private:
    template <typename Action>
    void onSelected (Action&& action) noexcept
    {
        std::apply ([&] (auto&... reverb) {
            std::size_t index = 0;
            ((index++ == selected ? action (reverb) : (void) 0), ...);
        },
            reverbs);
    }

    template <typename Action>
    void onSelected (Action&& action) const noexcept
    {
        std::apply ([&] (const auto&... reverb) {
            std::size_t index = 0;
            ((index++ == selected ? action (reverb) : (void) 0), ...);
        },
            reverbs);
    }

    std::tuple<Reverbs...> reverbs;
    std::size_t selected = defaultAlgorithm;
};

// The reverbs on offer, in selector order.
using ReverbSlot = ReverbSlotOf<EightLineReverb>;
}
