#pragma once

namespace engine
{
// The central clock. One tick = one step of the capsule's DSP.
//
// The tick rate is the capsule's internal sample rate (the pedal's Clock knob).
// Ticks are counted against the host sample counter with a fractional phase, so
// nothing drifts and it works the same at any host rate. There is no timer, thread
// or allocation here, and no other part keeps its own time base: everything that
// is time-based counts ticks.
class TickClock
{
public:
    void prepare (double hostSampleRate) noexcept
    {
        hostRate = hostSampleRate > 0.0 ? hostSampleRate : 48000.0;
        phase = 0.0;
        setTickRate (tickHz);
    }

    void setTickRate (double ticksPerSecond) noexcept
    {
        tickHz = ticksPerSecond;
        increment = tickHz / hostRate;
    }

    double getTickRate() const noexcept { return tickHz; }

    // Call once per host sample. Returns how many ticks fall in this sample:
    // 0 or 1 when the tick rate is below the host rate, 1 or 2 when above.
    int advance() noexcept
    {
        phase += increment;
        const auto due = static_cast<int> (phase);
        phase -= due;
        return due;
    }

private:
    double hostRate = 48000.0;
    double tickHz = 48000.0;
    double increment = 1.0;
    double phase = 0.0;
};
}
