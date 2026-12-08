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

private:
    std::vector<float> data;
    int mask = 0;
    int writeIndex = 0;
};

// Schroeder allpass: smears (diffuses) without colouring the level.
class Allpass
{
public:
    explicit Allpass (int length) : line (length + 1), delay (length) {}

    float process (float input, float gain) noexcept
    {
        const auto delayed = line.read (delay - 1);
        const auto v = input + gain * delayed;
        line.write (v);
        return delayed - gain * v;
    }

    void clear() noexcept { line.clear(); }

private:
    TickLine line;
    int delay;
};
}
