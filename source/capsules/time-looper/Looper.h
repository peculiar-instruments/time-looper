#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace timelooper
{
// Always-recording loop buffer with Tape playback.
//
// While the loop is not playing it records every tick into a fixed 64,000-tick
// buffer (about 1 s at the top Clock step, 32 s at the lowest). Turning the loop on
// plays what just happened: the last Length ticks before that moment. Recording
// pauses while it plays (no overdub yet) and resumes after it fades out.
//
// If Loop is on but there is not yet a full Length of audio (just after loading a
// project saved with Loop on, or engaging right after start), it keeps recording
// until there is, then starts looping. So Loop on is never silent.
class Looper
{
public:
    static constexpr int bufferTicks = 64000;
    static constexpr int minimumTicks = 256;
    static constexpr int edgeTicks = 32;      // short fade at the loop boundary (declick)
    static constexpr float fadeStep = 1.0f / 512.0f;

    // Tape speeds for the Modify control, left to right.
    static constexpr std::array<float, 8> speeds { -4.0f, -2.0f, -1.0f, -0.5f, 0.5f, 1.0f, 2.0f, 4.0f };

    Looper()
    {
        left.assign (bufferTicks, 0.0f);
        right.assign (bufferTicks, 0.0f);
    }

    void reset() noexcept
    {
        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        writeIndex = recorded = 0;
        playing = false;
        gain = 0.0f;
        position = 0.0;
    }

    // lengthAmount 0..1, speedIndex into speeds.
    void set (bool on, float lengthAmount, int speedIndex) noexcept
    {
        engaged = on;
        speed = speeds[static_cast<std::size_t> (std::clamp (speedIndex, 0, static_cast<int> (speeds.size()) - 1))];
        const auto shaped = lengthAmount * lengthAmount;
        length = std::clamp (static_cast<int> (static_cast<float> (minimumTicks) + shaped * static_cast<float> (bufferTicks - minimumTicks)),
                             minimumTicks, bufferTicks);
    }

    // True while Loop is on but still gathering a full Length before it plays.
    bool isWaiting() const noexcept { return engaged && !playing; }
    bool isPlaying() const noexcept { return playing; }

    void tick (float inLeft, float inRight, float& outLeft, float& outRight) noexcept
    {
        if (!playing && engaged && recorded >= length)
        {
            // Snapshot "what just happened".
            endIndex = writeIndex;
            available = recorded;
            position = 0.0;
            playing = true;
        }

        if (!playing)
        {
            left[static_cast<std::size_t> (writeIndex)] = inLeft;
            right[static_cast<std::size_t> (writeIndex)] = inRight;
            writeIndex = writeIndex + 1 == bufferTicks ? 0 : writeIndex + 1;
            recorded = std::min (recorded + 1, bufferTicks);
            outLeft = outRight = 0.0f;
            return;
        }

        gain = engaged ? std::min (1.0f, gain + fadeStep) : std::max (0.0f, gain - fadeStep);
        if (!engaged && gain <= 0.0f)
        {
            playing = false;
            outLeft = outRight = 0.0f;
            return;
        }

        const auto window = std::min (length, available);
        const auto span = static_cast<double> (window);
        position = std::fmod (position, span);
        if (position < 0.0)
            position += span;

        // Read with linear interpolation between ticks.
        const auto whole = static_cast<int> (position);
        const auto fraction = static_cast<float> (position - whole);
        const auto start = endIndex - window;
        const auto a = wrap (start + whole);
        const auto b = wrap (start + (whole + 1 == window ? 0 : whole + 1));

        const auto edge = std::min ({ 1.0f,
                                      static_cast<float> (position) / static_cast<float> (edgeTicks),
                                      static_cast<float> (span - position) / static_cast<float> (edgeTicks) });
        const auto level = gain * edge;
        outLeft = level * (left[a] + fraction * (left[b] - left[a]));
        outRight = level * (right[a] + fraction * (right[b] - right[a]));

        position += static_cast<double> (speed);
    }

private:
    static std::size_t wrap (int index) noexcept
    {
        index %= bufferTicks;
        return static_cast<std::size_t> (index < 0 ? index + bufferTicks : index);
    }

    std::vector<float> left, right;
    int writeIndex = 0;
    int recorded = 0;
    int endIndex = 0;
    int available = 1;
    int length = bufferTicks;
    double position = 0.0;
    float speed = 1.0f;
    float gain = 0.0f;
    bool playing = false;
    bool engaged = false;
};
}
