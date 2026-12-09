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
