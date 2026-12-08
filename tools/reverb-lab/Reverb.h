#pragma once

#include <array>
#include <cstddef>
#include <vector>

namespace reverb_lab
{
struct Stereo
{
    float left = 0.0f;
    float right = 0.0f;
};

struct Settings
{
    float time = 3.5f;       // Broadband RT60 in seconds before damping.
    float smear = 0.82f;
    float damping = 0.35f;
    float modulation = 0.25f;
    float spread = 0.85f;
    float feedback = 1.0f;  // Multiplier on the decay gain.
    float freeze = 0.0f;
    float mix = 0.35f;
};

enum class Projection { signedField, positiveTaps };

class Reverb
{
public:
    // Prepare on a non-realtime thread. The supported host rate is 8–192 kHz.
    void prepare (double sampleRate, Settings initial = {}, Projection = Projection::signedField);
    // Call after prepare, on the same thread as process. This performs bounded control-rate work.
    void setSettings (Settings);

    // Fixed host-rate samples. Input/output may alias. Size and cadence are controlled by the caller.
    void process (const Stereo* input, Stereo* output, std::size_t samples) noexcept;
    [[nodiscard]] std::size_t firstWetSample() const noexcept;

private:
    static constexpr std::size_t lines = 8;
    using Field = std::array<float, lines>;

    struct Line
    {
        std::vector<float> data;
        std::size_t cursor = 0;
        std::size_t delaySamples = 0;
        float damped = 0.0f;
        float phase = 0.0f;
        float phaseStep = 0.0f;
    };

    Stereo processSample (Stereo dry) noexcept;

    std::array<Line, lines> delay;
    Field gain {}, targetGain {};
    Settings current {}, target {};
    Projection outputProjection = Projection::signedField;
    float rate = 48000.0f;
    float smoothing = 0.0f;
    float dampingCoefficient = 0.0f;
    float modulationSamples = 0.0f;
};
}
