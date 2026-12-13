#pragma once

#ifndef TIMELOOPER_TUNING
    #define TIMELOOPER_TUNING 0
#endif

#include "reverbs/DattorroReverb.h"
#include "reverbs/DiffuseFdnReverb.h"
#include "reverbs/EightLineReverb.h"
#include "reverbs/FourLineReverb.h"
#include "reverbs/SlotStages.h"
#include "reverbs/Voicing.h"
#include <cmath>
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
// - slotLevel: output trim so every reverb in the slot is equally loud.
// - supports / setVoicing (Voicing): which voicing controls it uses, and taking them up.
// - set (time, modify, freeze): called every tick with the knobs (0..1) and Freeze.
// - setSpread (on, width): Spread and Stereo Width (0..1).
// - tick (inL, inR, outL, outR): one tick of stereo audio.
// - reset (): clear at once, from the message thread or prepare.
// - startClear / clearStep / clearDone: clear a chunk per tick while the reverb is silent.
// - decayTicksFor (time): rough RT60 in ticks, for the Time readout.
// - roomTicksFor (time, size) / dampingCyclesFor (time, voicing): its longest delay and its
//   damping corner (cycles per tick, 0 for none), for the Size and Damping readouts.
template <typename T>
concept SlotReverb = std::default_initializable<T>
                     && requires (T reverb, const T constReverb, float value, bool flag, float& out) {
                            { T::name } -> std::convertible_to<const char*>;
                            { T::slotLevel } -> std::convertible_to<float>;
                            { T::supports } -> std::convertible_to<VoicingSupport>;
                            reverb.setVoicing (Voicing {});
                            reverb.set (value, value, flag);
                            reverb.setSpread (flag, value);
                            reverb.tick (value, value, out, out);
                            reverb.reset();
                            reverb.startClear();
                            { reverb.clearStep() } -> std::same_as<bool>;
                            { constReverb.clearDone() } -> std::same_as<bool>;
                            { T::decayTicksFor (value) } -> std::convertible_to<double>;
                            { T::roomTicksFor (value, value) } -> std::convertible_to<double>;
                            { T::dampingCyclesFor (value, Voicing {}) } -> std::convertible_to<double>;
                        };

// The wet engine's reverb slot: holds every reverb in the list below. To add a reverb,
// write a class that meets SlotReverb in reverbs/ and add it to the list; the selector picks
// it up. The first one in the list is the default.
//
// With more than one reverb (the listening build), every reverb runs all the time and hears
// the same input, so a switch is instant and the new one already has its tail: the slot
// crossfades from one to the other over fadeTicks. Each reverb's slotLevel trims it so they
// come out equally loud (matched by a test), and the louder one doesn't win the A/B.
template <SlotReverb... Reverbs>
class ReverbSlotOf
{
public:
    static constexpr std::size_t count = sizeof...(Reverbs);
    static constexpr std::size_t defaultAlgorithm = 0;
    static constexpr std::array<const char*, count> names { Reverbs::name... };
    static constexpr std::array<float, count> levels { Reverbs::slotLevel... };
    static constexpr std::array<VoicingSupport, count> supports { Reverbs::supports... };
    // About 16 ms at the top Clock step: long enough not to click, short enough to A/B.
    static constexpr int fadeTicks = 1024;

    // Which reverb plays. Out-of-range picks fall back to the default.
    void select (std::size_t algorithm) noexcept
    {
        const auto pick = algorithm < count ? algorithm : defaultAlgorithm;
        if (pick == selected)
            return;
        previous = selected;
        selected = pick;
        fadeLeft = fadeTicks;
    }
    std::size_t current() const noexcept { return selected; }

    // Voicing for every reverb plus the slot's own stages (listening build). The default
    // voicing changes nothing.
    void setVoicing (const SlotVoicing& next) noexcept
    {
        voicing = next;
        forEach ([&] (auto& reverb, std::size_t) { reverb.setVoicing (next.reverb); });
        preDelay.setTicks (next.preDelayTicks);
        early.set (next.earlySpanTicks, next.early);
        spring.setDecay (next.reverb.decay / 2.5f);
    }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        frozen = freezeOn;
        forEach ([&] (auto& reverb, std::size_t) { reverb.set (time, modify, freezeOn); });
    }

    void setSpread (bool on, float width) noexcept
    {
        forEach ([&] (auto& reverb, std::size_t) { reverb.setSpread (on, width); });
        early.setSpread (on);
        spring.setSpread (on);
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        // Frozen, nothing new gets into the reverb or the stages around it.
        auto dryL = frozen ? 0.0f : inL, dryR = frozen ? 0.0f : inR;
        preDelay.tick (dryL, dryR);
        if (! frozen)
        {
            inL = dryL + shimmerL;
            inR = dryR + shimmerR;
        }
        tail (inL, inR, outL, outR);

        if (voicing.shimmer > 0.0f)
        {
            float upL = 0.0f, upR = 0.0f;
            octave.tick (outL, outR, upL, upR);
            const auto gain = 0.45f * std::clamp (voicing.shimmer, 0.0f, 1.0f);
            shimmerL = gain * upL;
            shimmerR = gain * upR;
        }
        else
            shimmerL = shimmerR = 0.0f;

        if (voicing.spring > 0.0f)
        {
            float springL = 0.0f, springR = 0.0f;
            spring.tick (dryL, dryR, springL, springR);
            const auto mix = std::clamp (voicing.spring, 0.0f, 1.0f);
            outL += mix * (springLevel * springL - outL);
            outR += mix * (springLevel * springR - outR);
        }
        early.tick (dryL, dryR, outL, outR);
    }

private:
    // The selected reverb (crossfading on a switch). Every reverb runs, so a switch is
    // instant.
    void tail (float inL, float inR, float& outL, float& outR) noexcept
    {
        if constexpr (count == 1)
        {
            std::get<0> (reverbs).tick (inL, inR, outL, outR);
            outL *= levels[0];
            outR *= levels[0];
        }
        else
        {
            // Equal-power crossfade: the two reverbs' tails are unrelated, so their powers add.
            auto newGain = 1.0f, oldGain = 0.0f;
            if (fadeLeft > 0)
            {
                const auto progress = 1.0f - static_cast<float> (fadeLeft) / static_cast<float> (fadeTicks);
                newGain = std::sin (1.5707963f * progress);
                oldGain = std::cos (1.5707963f * progress);
                --fadeLeft;
            }
            outL = outR = 0.0f;
            forEach ([&] (auto& reverb, std::size_t index) {
                float l = 0.0f, r = 0.0f;
                reverb.tick (inL, inR, l, r);
                const auto gain = levels[index] * (index == selected ? newGain : index == previous ? oldGain : 0.0f);
                outL += gain * l;
                outR += gain * r;
            });
        }
    }

public:
    void reset() noexcept
    {
        forEach ([] (auto& reverb, std::size_t) { reverb.reset(); });
        clearStages();
        fadeLeft = 0;
    }

    void startClear() noexcept
    {
        forEach ([] (auto& reverb, std::size_t) { reverb.startClear(); });
        clearStages();
    }

    bool clearStep() noexcept
    {
        auto done = true;
        forEach ([&] (auto& reverb, std::size_t) { done = reverb.clearStep() && done; });
        return done;
    }

    bool clearDone() const noexcept
    {
        auto done = true;
        std::apply ([&] (const auto&... reverb) { ((done = reverb.clearDone() && done), ...); }, reverbs);
        return done;
    }

    static double decayTicksFor (std::size_t algorithm, float time) noexcept
    {
        auto ticks = 0.0;
        std::size_t index = 0;
        ((index++ == algorithm ? (void) (ticks = Reverbs::decayTicksFor (time)) : (void) 0), ...);
        return ticks;
    }

    static double roomTicksFor (std::size_t algorithm, float time, float size) noexcept
    {
        auto ticks = 0.0;
        std::size_t index = 0;
        ((index++ == algorithm ? (void) (ticks = Reverbs::roomTicksFor (time, size)) : (void) 0), ...);
        return ticks;
    }

    static double dampingCyclesFor (std::size_t algorithm, float time, const Voicing& v) noexcept
    {
        auto cycles = 0.0;
        std::size_t index = 0;
        ((index++ == algorithm ? (void) (cycles = Reverbs::dampingCyclesFor (time, v)) : (void) 0), ...);
        return cycles;
    }

private:
    void clearStages() noexcept
    {
        preDelay.clear();
        early.clear();
        spring.clear();
        octave.clear();
        shimmerL = shimmerR = 0.0f;
    }

    static constexpr float springLevel = 0.9f;

    template <typename Action>
    void forEach (Action&& action) noexcept
    {
        std::apply ([&] (auto&... reverb) {
            std::size_t index = 0;
            (action (reverb, index++), ...);
        },
            reverbs);
    }

    std::tuple<Reverbs...> reverbs;
    std::size_t selected = defaultAlgorithm;
    std::size_t previous = defaultAlgorithm;
    int fadeLeft = 0;
    SlotVoicing voicing;
    slot::PreDelay preDelay;
    slot::EarlyReflections early;
    slot::SpringTank spring;
    slot::OctaveShimmer octave;
    float shimmerL = 0.0f, shimmerR = 0.0f;
    bool frozen = false;
};

// The reverbs on offer, in selector order. Release builds have only the default; the
// listening build (TIMELOOPER_TUNING) adds the others for A/B (issue #34).
#if TIMELOOPER_TUNING
using ReverbSlot = ReverbSlotOf<EightLineReverb, FourLineReverb, DattorroReverb, DiffuseFdnReverb>;
#else
using ReverbSlot = ReverbSlotOf<EightLineReverb>;
#endif

}
