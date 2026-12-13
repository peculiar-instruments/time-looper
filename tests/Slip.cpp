// Slip verification (pedal manual pp. 26-27, WetSlip.h): pitch per semitone step, direction
// either side of noon, what Time does, Clock, and the crossfade. Tests only.
//
// WetSlip runs in ticks; these tests take one tick as 1 / 62500 s (the top Clock step), so
// "440 Hz" is 440 cycles per 62500 ticks. The Clock test runs the whole plugin instead.

#include "PluginProcessor.h"
#include "capsules/time-looper/TimeLooperCapsule.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <vector>

namespace
{
using timelooper::WetSlip;
constexpr double tickRate = 62500.0;
constexpr double pi = 3.14159265358979323846;

// A Modify position (the middle of its step) that plays `semitones`, forward or reverse.
float modifyFor (int semitones, bool forward)
{
    float first = -1.0f, last = -1.0f;
    for (int i = 0; i <= 100000; ++i)
    {
        const auto m = static_cast<float> (i) / 100000.0f;
        if (WetSlip::semitonesFor (m) == semitones && (WetSlip::speedFor (m) > 0.0f) == forward)
        {
            if (first < 0.0f)
                first = m;
            last = m;
        }
    }
    REQUIRE (first >= 0.0f);
    return 0.5f * (first + last);
}

// Power of x at frequency hz (Hann-windowed single-bin DFT).
double powerAt (const std::vector<float>& x, double rate, double hz)
{
    std::complex<double> sum {};
    const auto n = static_cast<double> (x.size());
    const auto step = std::polar (1.0, -2.0 * pi * hz / rate);
    std::complex<double> turn { 1.0, 0.0 };
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto hann = 0.5 - 0.5 * std::cos (2.0 * pi * static_cast<double> (i) / n);
        sum += hann * static_cast<double> (x[i]) * turn;
        turn *= step;
    }
    return std::norm (sum);
}

// The strongest frequency between lo and hi: a 1 Hz scan, then 0.05 Hz around the best.
double peakFrequency (const std::vector<float>& x, double rate, double lo, double hi)
{
    double best = lo, bestPower = -1.0;
    for (auto hz = lo; hz <= hi; hz += 1.0)
        if (const auto p = powerAt (x, rate, hz); p > bestPower)
            bestPower = p, best = hz;
    const auto centre = best;
    for (auto hz = centre - 1.0; hz <= centre + 1.0; hz += 0.05)
        if (const auto p = powerAt (x, rate, hz); p > bestPower)
            bestPower = p, best = hz;
    return best;
}

struct Run
{
    std::vector<float> in, out;
};

// Runs a WetSlip over `ticks` of input from `source`, after `warmup` ticks of it.
template <typename Source>
Run runSlip (float time, float modify, int warmup, int ticks, Source&& source)
{
    WetSlip slip;
    slip.set (time, modify, false);
    slip.reset();
    Run run;
    float l = 0.0f, r = 0.0f;
    for (int t = 0; t < warmup + ticks; ++t)
    {
        const auto x = source (t);
        slip.tick (x, x, l, r);
        if (t >= warmup)
        {
            run.in.push_back (x);
            run.out.push_back (l);
        }
    }
    return run;
}

float sine440 (int tick) { return 0.5f * static_cast<float> (std::sin (2.0 * pi * 440.0 * tick / tickRate)); }

double rmsDb (const std::vector<float>& x, std::size_t from, std::size_t count)
{
    double sum = 0.0;
    for (auto i = from; i < from + count; ++i)
        sum += static_cast<double> (x[i]) * x[i];
    return 10.0 * std::log10 (sum / static_cast<double> (count) + 1.0e-30);
}

// Instantaneous frequency (Hz) at each upward zero crossing, from interpolated crossing times.
struct Crossing
{
    double at, hz;
};
std::vector<Crossing> instantaneousFrequency (const std::vector<float>& x, double rate)
{
    std::vector<Crossing> result;
    double previous = -1.0;
    for (std::size_t i = 1; i < x.size(); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            const auto at = static_cast<double> (i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (previous >= 0.0)
                result.push_back ({ 0.5 * (at + previous), rate / (at - previous) });
            previous = at;
        }
    return result;
}
}

// A two-tap pitch shifter's output lies on a grid: the input frequency plus whole multiples
// of the window rate, (1 - speed) windows a tick. Its strongest line can sit a whole grid
// step from 440 x 2^(s/12) (869.3 Hz for +12 at Time 0.35), so a step is the tolerance.
// At 1x there is no grid; 0.1 Hz covers the measurement.
static double gridStep (float time, float modify)
{
    return std::abs (1.0 - static_cast<double> (WetSlip::speedFor (modify))) * tickRate / (static_cast<double> (WetSlip::windowFor (time)) - 2.0);
}

TEST_CASE ("Slip pitch: a 440 Hz sine at short Time comes out at 440 x 2^(s/12) within one grid step", "[slip]")
{
    constexpr float time = 0.35f;
    for (const auto semitones : { 12, 7, 5, 0 })   // no pitch-down (manual pp. 26-27)
    {
        CAPTURE (semitones);
        const auto modify = modifyFor (semitones, true);
        const auto run = runSlip (time, modify, 20000, 62500, sine440);
        const auto expected = 440.0 * std::exp2 (semitones / 12.0);
        const auto measured = peakFrequency (run.out, tickRate, 100.0, 1500.0);
        const auto tolerance = std::max (gridStep (time, modify), 0.1);
        CAPTURE (expected, measured, tolerance);
        CHECK (std::abs (measured - expected) <= tolerance);
    }
}

TEST_CASE ("Slip direction: a rising sweep falls within each window on the reverse side, rises forward", "[slip]")
{
    // A 2 s sweep, 200 to 5000 Hz. In the middle of each tap's turn (its weight over 0.9) one
    // tap is heard almost alone; the frequency trend there is the direction it reads.
    constexpr double seconds = 2.0, from = 200.0, to = 5000.0;
    const auto sweep = [&] (int tick) {
        const auto t = tick / tickRate;
        if (t > seconds)
            return 0.0f;
        return 0.5f * static_cast<float> (std::sin (2.0 * pi * (from * t + 0.5 * (to - from) / seconds * t * t)));
    };
    constexpr float time = 0.6f;
    const auto window = WetSlip::windowFor (time);

    for (const auto forward : { false, true })
    {
        CAPTURE (forward);
        const auto modify = modifyFor (5, forward);
        const auto speed = WetSlip::speedFor (modify);
        const auto run = runSlip (time, modify, 0, static_cast<int> (seconds * tickRate), sweep);
        const auto crossings = instantaneousFrequency (run.out, tickRate);

        // The taps' phase starts at 0.5 (reset) and moves by (1 - speed) / (window - 2) a tick;
        // tap A dominates near phase 0.5, tap B near 0.
        const auto phaseAt = [&] (double tick) {
            const auto p = 0.5 + tick * (1.0 - static_cast<double> (speed)) / (static_cast<double> (window) - 2.0);
            return p - std::floor (p);
        };
        const auto zoneOf = [&] (double tick) {
            const auto p = phaseAt (tick);
            return std::abs (p - 0.5) < 0.1 ? 1 : (p < 0.1 || p > 0.9) ? 2 : 0;
        };

        int rising = 0, falling = 0;
        std::vector<Crossing> zone;
        int zoneId = 0;
        const auto finish = [&] {
            if (zone.size() >= 8)
            {
                // Least-squares slope of frequency against time over the zone.
                double mt = 0.0, mf = 0.0;
                for (const auto& c : zone)
                    mt += c.at, mf += c.hz;
                mt /= static_cast<double> (zone.size());
                mf /= static_cast<double> (zone.size());
                double num = 0.0, den = 0.0;
                for (const auto& c : zone)
                    num += (c.at - mt) * (c.hz - mf), den += (c.at - mt) * (c.at - mt);
                (num / den > 0.0 ? rising : falling) += 1;
            }
            zone.clear();
        };
        for (const auto& c : crossings)
        {
            if (c.at < window)
                continue;   // the first window reads the silence before the input
            const auto z = zoneOf (c.at);
            if (z != zoneId)
                finish();
            zoneId = z;
            if (z != 0)
                zone.push_back (c);
        }
        finish();

        CAPTURE (rising, falling);
        REQUIRE (rising + falling >= 4);
        if (forward)
            CHECK (rising >= 9 * (rising + falling) / 10);
        else
            CHECK (falling >= 9 * (rising + falling) / 10);
    }
}

// The level swings about 5.4 dB as the two taps cross (they read different parts of the
// input, so they partly cancel). thegdyne listened (the slip-short renders in Behaviour.cpp)
// and accepted it for v1 as steady and consistent; this bound keeps it from getting worse.
TEST_CASE ("Slip Time: short Time is a steady shifted tone", "[slip]")
{
    const auto run = runSlip (0.35f, modifyFor (7, true), 20000, 62500, sine440);
    const auto expected = 440.0 * std::exp2 (7.0 / 12.0);
    CHECK (std::abs (peakFrequency (run.out, tickRate, 100.0, 1500.0) - expected) <= 0.01 * expected);

    // Steady: the level over 10 ms blocks swings no more than 6 dB (5.4 dB accepted for v1).
    constexpr std::size_t block = 625;
    double low = 1.0e9, high = -1.0e9;
    for (std::size_t at = 0; at + block <= run.out.size(); at += block)
    {
        const auto db = rmsDb (run.out, at, block);
        low = std::min (low, db);
        high = std::max (high, db);
    }
    CAPTURE (low, high);
    CHECK (high - low <= 6.0);
}

TEST_CASE ("Slip Time: long Time replays the phrase about one window later (windowFor)", "[slip]")
{
    // A short phrase (a 50 ms 440 Hz burst), then silence, at 1x forward. Where does it
    // come back? The energy-weighted delay of the output should be about one window.
    constexpr float time = 0.6f;
    const auto window = static_cast<double> (WetSlip::windowFor (time));
    constexpr int burst = 3125;
    const auto phrase = [&] (int tick) {
        if (tick >= burst)
            return 0.0f;
        const auto hann = 0.5 - 0.5 * std::cos (2.0 * pi * tick / burst);
        return static_cast<float> (hann) * sine440 (tick);
    };
    const auto run = runSlip (time, modifyFor (0, true), 0, static_cast<int> (2.0 * window) + burst, phrase);

    double weighted = 0.0, energy = 0.0;
    for (std::size_t i = 0; i < run.out.size(); ++i)
    {
        const auto e = static_cast<double> (run.out[i]) * run.out[i];
        weighted += e * static_cast<double> (i);
        energy += e;
    }
    const auto delay = weighted / energy - burst / 2.0;   // from the burst's centre
    CAPTURE (window, delay);
    CHECK (std::abs (delay - window) <= 0.2 * window);
}

namespace
{
// The whole plugin at 48 kHz, 100% wet, Slip at 1x forward.
struct SlipPlugin
{
    static constexpr double hostRate = 48000.0;
    static constexpr int blockSize = 512;
    PluginProcessor processor;
    int n = 0;

    SlipPlugin (float time, float clockStep)
    {
        processor.prepareToPlay (hostRate, blockSize);
        set ("wet_mode", 2.0f);
        set ("mix", 100.0f);
        set ("wet_time", 100.0f * time);
        set ("wet_modify", 100.0f * modifyFor (0, true));
        set ("clock", clockStep);
    }

    void set (const char* id, float value)
    {
        for (auto* p : processor.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged->getParameterID() == id)
                ranged->setValueNotifyingHost (ranged->convertTo0to1 (value));
    }

    // Plays `seconds` of source (by host sample) and returns the left output.
    template <typename Source>
    std::vector<float> play (double seconds, Source&& source)
    {
        juce::AudioBuffer<float> audio (2, blockSize);
        juce::MidiBuffer midi;
        std::vector<float> out;
        const auto blocks = static_cast<int> (seconds * hostRate) / blockSize;
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < blockSize; ++i, ++n)
            {
                const auto x = source (n);
                audio.setSample (0, i, x);
                audio.setSample (1, i, x);
            }
            processor.processBlock (audio, midi);
            out.insert (out.end(), audio.getReadPointer (0), audio.getReadPointer (0) + blockSize);
        }
        return out;
    }
};

float hostSine440 (int n) { return 0.5f * static_cast<float> (std::sin (2.0 * pi * 440.0 * n / SlipPlugin::hostRate)); }

constexpr float clockFull = 10.0f;   // the 64 kHz step
constexpr float clockHalf = 8.0f;    // the 32 kHz step
}

TEST_CASE ("Slip Clock: live input keeps its pitch at half Clock", "[slip]")
{
    for (const auto clock : { clockFull, clockHalf })
    {
        CAPTURE (clock);
        SlipPlugin plugin (0.35f, clock);
        plugin.play (1.0, hostSine440);
        const auto out = plugin.play (1.0, hostSine440);
        CHECK (std::abs (peakFrequency (out, SlipPlugin::hostRate, 100.0, 1500.0) - 440.0) <= 0.01 * 440.0);
    }
}

TEST_CASE ("Slip Clock: the window doubles in length at half Clock", "[slip]")
{
    // A 50 ms burst, then silence: how long after the burst its energy comes back, in host
    // samples, at each Clock.
    const auto returnTime = [] (float clock) {
        SlipPlugin plugin (0.6f, clock);
        constexpr int burst = 2400;
        const auto out = plugin.play (2.0, [] (int n) {
            if (n >= burst)
                return 0.0f;
            return static_cast<float> (0.5 - 0.5 * std::cos (2.0 * pi * n / burst)) * hostSine440 (n);
        });
        double weighted = 0.0, energy = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i)
        {
            const auto e = static_cast<double> (out[i]) * out[i];
            weighted += e * static_cast<double> (i);
            energy += e;
        }
        return weighted / energy - burst / 2.0;
    };
    const auto full = returnTime (clockFull);
    const auto half = returnTime (clockHalf);
    CAPTURE (full, half);
    CHECK (half / full > 1.9);
    CHECK (half / full < 2.1);
}

TEST_CASE ("Slip Clock: frozen material drops an octave when the Clock halves", "[slip][freeze]")
{
    constexpr float time = 0.6f;
    SlipPlugin plugin (time, clockFull);
    plugin.play (1.0, hostSine440);
    plugin.set ("wet_freeze", 1.0f);
    plugin.play (0.5, [] (int) { return 0.0f; });
    plugin.set ("clock", clockHalf);
    plugin.play (0.5, [] (int) { return 0.0f; });
    const auto out = plugin.play (1.0, [] (int) { return 0.0f; });

    // Frozen at 1x the taps read the held window round and round: a grid of the window rate,
    // at the half-Clock tick rate.
    const auto grid = timelooper::clockStepHz (8) / (static_cast<double> (WetSlip::windowFor (time)) - 2.0);
    const auto measured = peakFrequency (out, SlipPlugin::hostRate, 100.0, 1500.0);
    CAPTURE (measured, grid);
    CHECK (std::abs (measured - 220.0) <= grid);
}

TEST_CASE ("Slip 1x: the output is the input one window behind (windowFor - 1 ticks), one continuous playback", "[slip]")
{
    // Noise, so any second tap or echo would show.
    juce::Random random (17);
    std::vector<float> noise (100000);
    for (auto& x : noise)
        x = random.nextFloat() - 0.5f;
    constexpr float time = 0.6f;
    const auto run = runSlip (time, modifyFor (0, true), 0, static_cast<int> (noise.size()), [&] (int t) { return noise[static_cast<std::size_t> (t)]; });

    const auto delay = WetSlip::windowFor (time) - 1.0f;
    const auto whole = static_cast<int> (delay);
    const auto fraction = delay - static_cast<float> (whole);
    float worst = 0.0f;
    for (auto t = static_cast<std::size_t> (whole + 1); t < noise.size(); ++t)
    {
        const auto a = noise[t - static_cast<std::size_t> (whole)];
        const auto b = noise[t - static_cast<std::size_t> (whole) - 1];
        worst = std::max (worst, std::abs (run.out[t] - (a + fraction * (b - a))));
    }
    CAPTURE (delay, worst);
    CHECK (worst < 1.0e-5f);
}

TEST_CASE ("Slip 1x to +1 st and back: no jump beyond what reading 1 st faster gives", "[slip]")
{
    // Reading 2^(1/12) faster moves up to 2^(1/12) times as far a tick as the input does, so
    // that is the bound, with 1% to spare. A click would be far bigger.
    constexpr float time = 0.35f;
    WetSlip slip;
    slip.set (time, modifyFor (0, true), false);
    slip.reset();
    float l = 0.0f, r = 0.0f, previous = 0.0f, worst = 0.0f, inputWorst = 0.0f;
    for (int t = 0; t < 120000; ++t)
    {
        if (t == 30000)
            slip.set (time, modifyFor (1, true), false);
        if (t == 60000)
            slip.set (time, modifyFor (0, true), false);
        const auto x = sine440 (t);
        slip.tick (x, x, l, r);
        if (t > 10000)
        {
            worst = std::max (worst, std::abs (l - previous));
            inputWorst = std::max (inputWorst, std::abs (x - sine440 (t - 1)));
        }
        previous = l;
    }
    CAPTURE (worst, inputWorst);
    CHECK (worst <= inputWorst * std::exp2 (1.0f / 12.0f) * 1.01f);
}

TEST_CASE ("Slip crossfade: a steady sine at 1x keeps its level within 1 dB, with no jump bigger than the input's", "[slip]")
{
    const auto run = runSlip (0.35f, modifyFor (0, true), 20000, 62500, sine440);
    constexpr std::size_t block = 625;
    double low = 1.0e9, high = -1.0e9;
    for (std::size_t at = 0; at + block <= run.out.size(); at += block)
    {
        const auto db = rmsDb (run.out, at, block);
        low = std::min (low, db);
        high = std::max (high, db);
    }
    float inputJump = 0.0f, outputJump = 0.0f;
    for (std::size_t i = 1; i < run.out.size(); ++i)
    {
        inputJump = std::max (inputJump, std::abs (run.in[i] - run.in[i - 1]));
        outputJump = std::max (outputJump, std::abs (run.out[i] - run.out[i - 1]));
    }
    CAPTURE (low, high, inputJump, outputJump);
    CHECK (high - low < 1.0);
    CHECK (outputJump <= inputJump * 1.0001f);
}
