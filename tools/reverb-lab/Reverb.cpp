#include "Reverb.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ > 0) || defined(_M_FP_FAST)
 #error "The reverb laboratory requires IEEE finite-value checks."
#endif

namespace reverb_lab
{
namespace
{
constexpr std::array referenceLengths { 1499, 1789, 1999, 2381, 2791, 3163, 3557, 4001 };
constexpr std::array<float, 8> modulationRates { 0.23f, 0.31f, 0.37f, 0.41f, 0.47f, 0.53f, 0.59f, 0.67f };
constexpr float inverseRootEight = 0.3535533905932738f;
constexpr float freezeGain = 0.99999f;

float finiteOrZero (float value) noexcept
{
    return std::isfinite (value) ? value : 0.0f;
}

float clampControl (float value, float low = 0.0f, float high = 1.0f) noexcept
{
    return std::clamp (finiteOrZero (value), low, high);
}

float smooth (float value, float target, float coefficient) noexcept
{
    const auto next = value + coefficient * (target - value);
    // Finish when rounding prevents further progress, particularly for exactly muted freeze injection.
    return next == value || std::abs (target - next) < 1.0e-7f ? target : next;
}

float limit (float value) noexcept
{
    const auto magnitude = std::abs (value);
    if (magnitude < 1.0e-20f)
        return 0.0f;

    // A passive soft knee above 0.5. Quiet recirculation remains linear.
    return magnitude <= 0.5f ? value
                             : std::copysign (1.0f - 0.25f / magnitude, value);
}

void rotate (float& a, float& b, float cosine, float sine) noexcept
{
    const auto oldA = a;
    a = cosine * oldA - sine * b;
    b = sine * oldA + cosine * b;
}
}

void Reverb::prepare (double sampleRate, Settings initial, Projection projection)
{
    if (!std::isfinite (sampleRate) || sampleRate < 8000.0 || sampleRate > 192000.0)
        throw std::invalid_argument ("Reverb sample rate must be between 8 and 192 kHz");

    rate = static_cast<float> (sampleRate);
    smoothing = -std::expm1 (-1.0f / (0.020f * rate));
    dampingCoefficient = -std::expm1 (-2.0f * std::numbers::pi_v<float> * 1400.0f / rate);
    modulationSamples = 0.0014f * rate;
    const auto tapHistory = static_cast<std::size_t> (std::ceil (modulationSamples)) + 1;
    outputProjection = projection;
    for (std::size_t i = 0; i < lines; ++i)
    {
        auto& line = delay[i];
        line.delaySamples = static_cast<std::size_t> (std::lround (referenceLengths[i] * sampleRate / 48000.0));
        line.data.assign (line.delaySamples + tapHistory, 0.0f);
        line.cursor = 0;
        line.damped = 0.0f;
        line.phase = static_cast<float> (i) / static_cast<float> (lines);
        line.phaseStep = modulationRates[i] / rate;
    }

    setSettings (initial);
    current = target;
    gain = targetGain;
}

void Reverb::setSettings (Settings values)
{
    target = { clampControl (values.time, 0.15f, 20.0f),
               clampControl (values.smear), clampControl (values.damping), clampControl (values.modulation),
               clampControl (values.spread), clampControl (values.feedback), clampControl (values.freeze), clampControl (values.mix) };

    for (std::size_t i = 0; i < lines; ++i)
    {
        const auto seconds = static_cast<float> (delay[i].delaySamples) / rate;
        targetGain[i] = target.feedback * std::pow (10.0f, -3.0f * seconds / target.time);
    }
}

std::size_t Reverb::firstWetSample() const noexcept
{
    return delay.front().delaySamples;
}

void Reverb::process (const Stereo* input, Stereo* output, std::size_t samples) noexcept
{
    for (std::size_t i = 0; i < samples; ++i)
        output[i] = processSample (input[i]);
}

Stereo Reverb::processSample (Stereo dry) noexcept
{
    dry = { finiteOrZero (dry.left), finiteOrZero (dry.right) };
    current.smear = smooth (current.smear, target.smear, smoothing);
    current.damping = smooth (current.damping, target.damping, smoothing);
    current.modulation = smooth (current.modulation, target.modulation, smoothing);
    current.spread = smooth (current.spread, target.spread, smoothing);
    current.freeze = smooth (current.freeze, target.freeze, smoothing);
    current.mix = smooth (current.mix, target.mix, smoothing);

    Field recirculating {};
    float mid = 0.0f;
    float side = 0.0f;
    const auto damping = current.damping * (1.0f - current.freeze);
    for (std::size_t i = 0; i < lines; ++i)
    {
        auto& line = delay[i];
        const auto size = line.data.size();
        const auto read = line.cursor >= line.delaySamples ? line.cursor - line.delaySamples
                                                           : line.cursor + size - line.delaySamples;
        const auto sample = line.data[read];
        line.damped += dampingCoefficient * (sample - line.damped);
        if (std::abs (line.damped) < 1.0e-20f)
            line.damped = 0.0f;

        gain[i] = smooth (gain[i], targetGain[i], smoothing);
        recirculating[i] = std::lerp (sample, line.damped, damping) * std::lerp (gain[i], freezeGain, current.freeze);

        // Modulate the observed taps only. The fixed-delay feedback network stays passive.
        line.phase += line.phaseStep;
        if (line.phase >= 1.0f)
            line.phase -= 1.0f;
        const auto triangle = 1.0f - std::abs (2.0f * line.phase - 1.0f);
        const auto offset = triangle * current.modulation * modulationSamples;
        const auto whole = static_cast<std::size_t> (offset);
        const auto tap = read >= whole ? read - whole : read + size - whole;
        const auto previous = tap == 0 ? size - 1 : tap - 1;
        const auto voice = std::lerp (line.data[tap], line.data[previous], offset - static_cast<float> (whole));
        mid += voice;
        const auto position = outputProjection == Projection::signedField
            ? ((i & 1u) == 0u ? -1.0f : 1.0f)
            : (2.0f * static_cast<float> (i) / static_cast<float> (lines - 1) - 1.0f);
        side += position * voice;
    }

    const auto angle = current.smear * std::numbers::pi_v<float> * 0.25f;
    const auto cosine = std::cos (angle);
    const auto sine = std::sin (angle);
    for (std::size_t stride = 1; stride < lines; stride *= 2)
        for (std::size_t i = 0; i < lines; ++i)
            if ((i & stride) == 0)
                rotate (recirculating[i], recirculating[i + stride], cosine, sine);

    const auto inputLeft = std::clamp (dry.left, -1.0f, 1.0f);
    const auto inputRight = std::clamp (dry.right, -1.0f, 1.0f);
    const auto injection = 0.24f * (1.0f - current.freeze);
    for (std::size_t i = 0; i < lines; ++i)
    {
        auto& line = delay[i];
        const auto input = (i & 1u) == 0u ? inputLeft : inputRight;
        const auto polarity = (i & 2u) == 0u ? -1.0f : 1.0f;
        line.data[line.cursor] = limit (recirculating[i] + polarity * input * injection);
        if (++line.cursor == line.data.size())
            line.cursor = 0;
    }

    const auto width = current.spread * side;
    const auto scale = inverseRootEight / (1.0f + 0.41421356f * current.spread);
    return { std::lerp (dry.left, limit ((mid - width) * scale), current.mix),
             std::lerp (dry.right, limit ((mid + width) * scale), current.mix) };
}
}
