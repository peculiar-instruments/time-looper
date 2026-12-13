#pragma once

#include "../TickMath.h"
#include "EightLineReverb.h"
#include "Voicing.h"
#include <array>

namespace timelooper
{
// One of the reverbs that fit the wet engine's reverb slot (ReverbSlot.h): the 8-line tank
// with a chain of longer allpass diffusers in front, the layout of most modern algorithmic
// halls (diffuse first, then a feedback delay network). The 8-line's own input diffusers
// are short on purpose; these are longer and scale with the room, so the first moments of
// the tail are already a wash rather than a cluster of early echoes. Same tail, same
// controls, a softer and denser onset: the A/B against the plain 8-line is exactly that.
//
// Modify is the smear, as on every reverb: the front diffusers grow with it, none at min
// (so at min this is the 8-line exactly, multi-tap echoes and all). Diffusion scales them.
//
// The same diffusers on both sides, so a mono input stays mono with Spread off.
class DiffuseFdnReverb
{
public:
    static constexpr const char* name = "Diff FDN";
    // Allpasses keep the level, so the same as the 8-line.
    static constexpr float slotLevel = 1.0f;
    static constexpr VoicingSupport supports {};

    static constexpr int stageCount = 6;
    // Each diffuser's length as a share of the 8-line's size (longest line): 1 to 9% of
    // the room, mutually awkward, longest last.
    static constexpr std::array<float, stageCount> stageShare { 0.0113f, 0.0171f, 0.0263f, 0.0391f, 0.0587f, 0.0889f };
    // Their gains at full Modify: high, for a dense wash.
    static constexpr std::array<float, stageCount> stageGain { 0.75f, 0.75f, 0.7f, 0.7f, 0.65f, 0.65f };
    static constexpr int stageMaximum = static_cast<int> (0.0889f * static_cast<float> (EightLineReverb::bufferSize)) + 4;

    DiffuseFdnReverb()
        : frontL { stage(), stage(), stage(), stage(), stage(), stage() },
          frontR { stage(), stage(), stage(), stage(), stage(), stage() }
    {
    }

    void reset() noexcept
    {
        tank.reset();
        clearFront();
        size = targetSize;
    }

    void startClear() noexcept
    {
        tank.startClear();
        frontCursor = 0;
    }
    bool clearDone() const noexcept { return tank.clearDone() && frontCursor < 0; }
    bool clearStep() noexcept
    {
        if (frontCursor >= 0)
        {
            for (std::size_t i = 0; i < stageCount; ++i)
            {
                frontL[i].clearRange (frontCursor, clearChunk);
                frontR[i].clearRange (frontCursor, clearChunk);
            }
            frontCursor += clearChunk;
            if (frontCursor >= frontL[0].capacity())
                frontCursor = -1;
        }
        return tank.clearStep() && frontCursor < 0;
    }

    void setSpread (bool on, float width) noexcept { tank.setSpread (on, width); }

    static double decayTicksFor (float time) noexcept { return EightLineReverb::decayTicksFor (time); }
    static double roomTicksFor (float time, float size) noexcept { return EightLineReverb::roomTicksFor (time, size); }
    static double dampingCyclesFor (float time, const Voicing& v) noexcept { return EightLineReverb::dampingCyclesFor (time, v); }

    void set (float time, float modify, bool freezeOn) noexcept
    {
        tank.set (time, modify, freezeOn);
        const auto t = std::clamp (time, 0.0f, 1.0f);
        const auto m = std::clamp (modify, 0.0f, 1.0f);
        targetSize = std::min (EightLineReverb::sizeFor (t) * voicing.size, static_cast<float> (EightLineReverb::bufferSize));
        amount = std::min (1.13f, std::sqrt (m) * voicing.diffusion);
    }

    void setVoicing (const Voicing& next) noexcept
    {
        voicing = next;
        tank.setVoicing (next);
    }

    void tick (float inL, float inR, float& outL, float& outR) noexcept
    {
        size += 0.0005f * (targetSize - size);
        if (amount > 0.0f)
            for (std::size_t i = 0; i < stageCount; ++i)
            {
                const auto delay = std::max (1, static_cast<int> (stageShare[i] * size));
                const auto gain = std::min (0.85f, stageGain[i] * amount);
                frontL[i].setDelay (delay);
                frontR[i].setDelay (delay);
                inL = frontL[i].process (inL, gain);
                inR = frontR[i].process (inR, gain);
            }
        tank.tick (inL, inR, outL, outR);
    }

private:
    static constexpr int clearChunk = 1024;
    static Allpass stage() { return Allpass (stageMaximum); }

    void clearFront() noexcept
    {
        for (std::size_t i = 0; i < stageCount; ++i)
        {
            frontL[i].clear();
            frontR[i].clear();
        }
        frontCursor = -1;
    }

    EightLineReverb tank;
    std::array<Allpass, stageCount> frontL, frontR;
    Voicing voicing;
    float size = static_cast<float> (EightLineReverb::minimumSize);
    float targetSize = static_cast<float> (EightLineReverb::minimumSize);
    float amount = 0.0f;
    int frontCursor = -1;
};
}
