#pragma once

namespace timelooper
{
// How a reverb in the slot is voiced, on top of what Time and Modify do (listening build,
// issue #34). Every value is a multiplier and 1 means "as Time and Modify set it", so the
// default voicing leaves a reverb exactly as it was.
struct Voicing
{
    float size = 1.0f;         // room size (line lengths)
    float decay = 1.0f;        // tail length (RT60)
    float brightness = 1.0f;   // how long the highs last against the body: >1 brighter
    float diffusion = 1.0f;    // the smear's blur (Modify's diffusers)
    float modDepth = 1.0f;     // slow pitch drift in the tail
    float modRate = 1.0f;      // how fast it drifts
};

// Everything the slot is voiced with: the reverb's own voicing plus the stages the slot
// puts around any reverb (SlotStages.h). The default is all off: the reverb as it was.
struct SlotVoicing
{
    Voicing reverb;
    float preDelayTicks = 0.0f;     // gap before the reverb (ticks)
    float early = 0.0f;             // early reflections level, 0..1
    float earlySpanTicks = 2000.0f; // over how long they come
    float spring = 0.0f;            // spring tank in place of the tail, 0..1
    float shimmer = 0.0f;           // octave-up feedback, 0..1
};

// Which voicing controls a reverb uses; the panel greys out the others.
struct VoicingSupport
{
    bool size = true;
    bool decay = true;
    bool brightness = true;
    bool diffusion = true;
    bool modulation = true;
};
}
