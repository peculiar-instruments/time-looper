#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace timelooper
{
// Cheap tanh-like soft clip. Close to linear at low levels, saturates near +-1.
// Keeps feedback loops (infinite repeats, freeze) bounded.
inline float softClip (float x) noexcept
{
    x = std::clamp (x, -3.0f, 3.0f);
    const auto x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// Spread (pedal pp. 36-39): moves a stereo sound to `pan` (-1 left .. +1 right) by its
// mid, keeping its side, with equal-power gains that are both 1 at the centre. So pan 0 is
// exactly the input, and a mono sound panned hard has the same power as in the middle.
inline void autopan (float pan, float& left, float& right) noexcept
{
    const auto mid = 0.5f * (left + right);
    const auto side = 0.5f * (left - right);
    const auto angle = 0.78539816f * (std::clamp (pan, -1.0f, 1.0f) + 1.0f);
    left = 1.41421356f * std::cos (angle) * mid + side;
    right = 1.41421356f * std::sin (angle) * mid - side;
}

// A Spread switch fading in and out over 256 ticks, so turning Spread on or off never clicks.
struct SpreadFade
{
    float amount = 0.0f;
    bool on = false;

    float next() noexcept
    {
        amount = on ? std::min (1.0f, amount + 1.0f / 256.0f) : std::max (0.0f, amount - 1.0f / 256.0f);
        return amount;
    }
};

// A slow sine for Spread's panning, stepped once per tick (so, like everything in the
// capsule, its speed follows Clock).
struct PanSweep
{
    double phase = 0.0;

    float next (double periodTicks) noexcept
    {
        phase += 1.0 / std::max (periodTicks, 2.0);
        phase -= std::floor (phase);
        return static_cast<float> (std::sin (6.283185307179586 * phase));
    }
};

// Power-of-two circular buffer of ticks, allocated once in the constructor.
class TickLine
{
public:
    explicit TickLine (int minimumLength)
    {
        int size = 1;
        while (size < minimumLength)
            size <<= 1;
        data.assign (static_cast<std::size_t> (size), 0.0f);
        mask = size - 1;
    }

    int capacity() const noexcept { return mask + 1; }

    void write (float value) noexcept
    {
        writeIndex = (writeIndex + 1) & mask;
        data[static_cast<std::size_t> (writeIndex)] = value;
    }

    // delay = 0 reads the sample just written.
    float read (int delay) const noexcept
    {
        return data[static_cast<std::size_t> ((writeIndex - delay) & mask)];
    }

    void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); }

    // Clears part of the buffer, so a large clear can be spread over many ticks.
    void clearRange (int start, int count) noexcept
    {
        const auto first = std::clamp (start, 0, capacity());
        const auto last = std::clamp (start + count, 0, capacity());
        std::fill (data.begin() + first, data.begin() + last, 0.0f);
    }

private:
    std::vector<float> data;
    int mask = 0;
    int writeIndex = 0;
};

// Spreads clearing a set of lines over many ticks, a chunk per tick, so switching
// modes never does one big clear inside a single audio callback.
class ChunkedClear
{
public:
    static constexpr int chunk = 1024;

    void start() noexcept { cursor = 0; }
    bool done() const noexcept { return cursor < 0; }

    // Returns true when finished.
    template <typename... Lines>
    bool step (Lines&... lines) noexcept
    {
        if (cursor < 0)
            return true;
        (lines.clearRange (cursor, chunk), ...);
        cursor += chunk;
        if (((cursor >= lines.capacity()) && ...))
            cursor = -1;
        return cursor < 0;
    }

private:
    int cursor = -1;
};

// Schroeder allpass: smears (diffuses) without colouring the level.
class Allpass
{
public:
    explicit Allpass (int length) : line (length + 1), delay (length) {}

    // Change the delay (ticks), up to the length it was built with.
    void setDelay (int ticks) noexcept { delay = std::clamp (ticks, 1, line.capacity() - 1); }

    float process (float input, float gain) noexcept
    {
        const auto delayed = line.read (delay - 1);
        const auto v = input + gain * delayed;
        line.write (v);
        return delayed - gain * v;
    }

    void clear() noexcept { line.clear(); }
    int capacity() const noexcept { return line.capacity(); }
    void clearRange (int start, int count) noexcept { line.clearRange (start, count); }

private:
    TickLine line;
    int delay;
};
}
