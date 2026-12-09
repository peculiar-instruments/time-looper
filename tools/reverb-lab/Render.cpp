#include "Reverb.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace reverb_lab;
namespace fs = std::filesystem;

namespace
{
constexpr int rate = 48000;
constexpr double tau = 2.0 * std::numbers::pi;
using Audio = std::vector<Stereo>;

void writeLE (std::ostream& stream, std::uint32_t value, unsigned bytes)
{
    for (unsigned i = 0; i < bytes; ++i)
    {
        stream.put (static_cast<char> (value & 255u));
        value >>= 8;
    }
}

std::uint32_t readLE (std::istream& stream, unsigned bytes)
{
    std::uint32_t value = 0;
    for (unsigned i = 0; i < bytes; ++i)
    {
        const auto byte = stream.get();
        if (byte == EOF)
            throw std::runtime_error ("Truncated WAV");
        value |= static_cast<std::uint32_t> (byte) << (8u * i);
    }
    return value;
}

std::string chunkName (std::istream& stream)
{
    std::string name (4, '\0');
    stream.read (name.data(), 4);
    if (!stream)
        throw std::runtime_error ("Truncated WAV chunk");
    return name;
}

Audio readWave (const fs::path& file)
{
    std::ifstream in (file, std::ios::binary);
    if (!in || chunkName (in) != "RIFF")
        throw std::runtime_error ("Expected a RIFF WAV input");
    static_cast<void> (readLE (in, 4));
    if (chunkName (in) != "WAVE")
        throw std::runtime_error ("Expected a WAVE file");

    unsigned channels = 0, bits = 0;
    while (in.peek() != EOF)
    {
        const auto name = chunkName (in);
        const auto length = readLE (in, 4);
        const auto start = in.tellg();
        if (name == "fmt ")
        {
            if (length < 16 || readLE (in, 2) != 1)
                throw std::runtime_error ("Input must use integer PCM");
            channels = readLE (in, 2);
            if ((channels != 1 && channels != 2) || readLE (in, 4) != rate)
                throw std::runtime_error ("Input must be mono or stereo at 48 kHz");
            static_cast<void> (readLE (in, 4));
            const auto align = readLE (in, 2);
            bits = readLE (in, 2);
            if ((bits != 16 && bits != 24) || align != channels * bits / 8)
                throw std::runtime_error ("Input must use packed PCM16 or PCM24");
        }
        else if (name == "data")
        {
            const auto bytes = bits / 8;
            const auto frame = channels * bytes;
            if (frame == 0 || length % frame != 0 || length / frame > 300u * rate)
                throw std::runtime_error ("Invalid WAV data or input exceeds five minutes");
            Audio audio (length / frame);
            const auto midpoint = static_cast<std::int32_t> (1u << (bits - 1));
            const auto readSample = [&] {
                const auto value = static_cast<std::int32_t> (readLE (in, bytes));
                const auto signedValue = value < midpoint ? value : value - 2 * midpoint;
                return static_cast<float> (signedValue) / static_cast<float> (midpoint);
            };
            for (auto& sample : audio)
            {
                sample.left = readSample();
                sample.right = channels == 2 ? readSample() : sample.left;
            }
            return audio;
        }
        in.seekg (start + static_cast<std::streamoff> (length) + static_cast<std::streamoff> (length & 1u));
    }
    throw std::runtime_error ("Missing WAV audio data");
}

void writeWave (const fs::path& file, const Audio& audio, float gain = 1.0f)
{
    std::ofstream out (file, std::ios::binary);
    const auto bytes = static_cast<std::uint32_t> (audio.size() * 6);
    out << "RIFF";
    writeLE (out, 36 + bytes, 4);
    out << "WAVEfmt ";
    writeLE (out, 16, 4);
    writeLE (out, 1, 2);
    writeLE (out, 2, 2);
    writeLE (out, rate, 4);
    writeLE (out, rate * 6, 4);
    writeLE (out, 6, 2);
    writeLE (out, 24, 2);
    out << "data";
    writeLE (out, bytes, 4);
    for (const auto [left, right] : audio)
        for (const auto sample : { left, right })
        {
            const auto pcm = std::lround (std::clamp (sample * gain, -1.0f, 1.0f) * 8388608.0f);
            writeLE (out, static_cast<std::uint32_t> (std::min (pcm, 8388607L)), 3);
        }
    if (!out)
        throw std::runtime_error ("Could not write " + file.string());
}

Audio dryOscillator()
{
    Audio audio (2 * rate);
    for (std::size_t i = 0; i < audio.size(); ++i)
    {
        const auto t = static_cast<double> (i) / rate;
        const auto envelope = std::clamp (std::min (t, 2.0 - t) * 100.0, 0.0, 1.0);
        const auto sample = static_cast<float> (0.18 * envelope * std::sin (tau * 220.0 * t));
        audio[i] = { sample, sample };
    }
    return audio;
}

Audio dryPhrase()
{
    // Original two-bar sequence, with separate pluck and low percussion envelopes.
    constexpr std::array notes { 57, 64, 67, 71, 60, 64, 69, 67, 53, 60, 64, 67, 55, 62, 65, 71 };
    constexpr auto beatSlice = rate / 4;
    Audio audio (notes.size() * beatSlice);
    for (std::size_t i = 0; i < audio.size(); ++i)
    {
        const auto step = i / beatSlice;
        const auto t = static_cast<double> (i % beatSlice) / rate;
        const auto hz = 440.0 * std::exp2 ((notes[step] - 69.0) / 12.0);
        const auto envelope = std::min (1.0, t * 750.0) * std::min (1.0, (0.25 - t) * 100.0) * std::exp (-16.0 * t);
        const auto pluck = envelope * (0.15 * std::sin (tau * hz * t) + 0.04 * std::sin (tau * 2.0 * hz * t));
        const auto percussion = step % 4 == 0 ? 0.11 * envelope * std::sin (tau * (48.0 * t + 23.0 * t / (1.0 + 25.0 * t))) : 0.0;
        const auto sample = static_cast<float> (pluck + percussion);
        audio[i] = { sample, sample };
    }
    return audio;
}

struct Metrics
{
    double peak = 0.0, rms = 0.0, correlation = 0.0, monoDb = 0.0, step = 0.0;
    std::size_t first = 0;
};

Metrics measure (const Audio& audio)
{
    double leftPower = 0.0, rightPower = 0.0, cross = 0.0;
    Metrics result { .first = audio.size() };
    Stereo previous {};
    for (std::size_t i = 0; i < audio.size(); ++i)
    {
        const auto [l, r] = audio[i];
        if (!std::isfinite (l) || !std::isfinite (r))
            throw std::runtime_error ("Render produced non-finite output");
        const double left = l, right = r;
        leftPower += left * left;
        rightPower += right * right;
        cross += left * right;
        result.peak = std::max ({ result.peak, std::abs (left), std::abs (right) });
        result.step = std::max ({ result.step, std::abs (left - previous.left), std::abs (right - previous.right) });
        if (std::max (std::abs (left), std::abs (right)) > 1.0e-6)
            result.first = std::min (result.first, i);
        previous = audio[i];
    }
    const auto power = leftPower + rightPower;
    result.rms = std::sqrt (power / (2.0 * static_cast<double> (audio.size())));
    if (leftPower > 0.0 && rightPower > 0.0)
        result.correlation = cross / std::sqrt (leftPower * rightPower);
    if (power > 0.0)
        result.monoDb = 10.0 * std::log10 (std::max (1.0e-20, 0.5 + cross / power));
    return result;
}

struct Event { std::size_t frame; Settings settings; };
struct Rendered { Audio audio; double milliseconds; double worstBlockFraction; };

void settingsRow (std::ostream& log, std::string_view name, Event event, Projection projection)
{
    const auto [time, smear, damping, modulation, spread, feedback, freeze, mix] = event.settings;
    log << name << ',' << event.frame << ',' << time << ',' << smear << ',' << damping << ','
        << modulation << ',' << spread << ',' << feedback << ',' << freeze << ',' << mix << ','
        << (projection == Projection::signedField ? "signed" : "positive") << '\n';
}

Rendered render (const Audio& dry, std::size_t frames, Settings settings, Projection projection,
                 const std::vector<Event>& events = {}, std::size_t block = 64)
{
    Audio input = dry;
    input.resize (frames);
    Audio output (frames);
    Reverb engine;
    engine.prepare (rate, settings, projection);
    std::size_t event = 0;
    double milliseconds = 0.0, worstBlock = 0.0;
    for (std::size_t frame = 0; frame < frames;)
    {
        if (event < events.size() && frame == events[event].frame)
            engine.setSettings (events[event++].settings);
        const auto next = event < events.size() ? events[event].frame : frames;
        const auto count = std::min (block, std::min (frames, next) - frame);
        const auto start = std::chrono::steady_clock::now();
        engine.process (input.data() + frame, output.data() + frame, count);
        const auto time = std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count();
        milliseconds += time * 1000.0;
        if (count == block)
            worstBlock = std::max (worstBlock, time * rate / static_cast<double> (count));
        frame += count;
    }
    return { std::move (output), milliseconds, worstBlock };
}

void row (std::ostream& report, std::string_view name, const Audio& audio, float scale = 1.0f,
          double milliseconds = 0.0, double worstBlock = 0.0)
{
    const auto [peak, rms, correlation, monoDb, step, first] = measure (audio);
    report << name << ',' << audio.size() << ',' << peak << ',' << rms << ',' << correlation
           << ',' << monoDb << ',' << step << ',' << first << ',' << scale << ',' << milliseconds << ',' << worstBlock << '\n';
}

struct Decay { double seconds; double energy; };

Decay estimateDecay (const Audio& audio, unsigned band)
{
    std::vector<double> energy (audio.size());
    Stereo low {}, mid {};
    const auto filter = [] (float hz) { return 1.0f - std::exp (-static_cast<float> (tau) * hz / rate); };
    const auto bass = filter (250.0f), treble = filter (3000.0f);
    for (std::size_t i = 0; i < audio.size(); ++i)
    {
        const auto [l, r] = audio[i];
        low.left += bass * (l - low.left);
        low.right += bass * (r - low.right);
        mid.left += treble * (l - mid.left);
        mid.right += treble * (r - mid.right);
        const auto left = std::array { l, low.left, mid.left - low.left, l - mid.left }[band];
        const auto right = std::array { r, low.right, mid.right - low.right, r - mid.right }[band];
        energy[i] = static_cast<double> (left) * left + static_cast<double> (right) * right;
    }
    for (std::size_t i = energy.size() - 1; i > 0; --i)
        energy[i - 1] += energy[i];

    const auto total = energy.front();
    if (total <= 0.0)
        return { 0.0, 0.0 };

    double n = 0.0, x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;
    for (std::size_t i = 0; i < energy.size() && energy[i] > 0.0; i += 48)
    {
        const auto db = 10.0 * std::log10 (energy[i] / total);
        if (db <= -5.0 && db >= -35.0)
        {
            const auto t = static_cast<double> (i) / rate;
            n += 1.0;
            x += t;
            y += db;
            xx += t * t;
            xy += t * db;
        }
    }
    const auto slope = n >= 10 ? (n * xy - x * y) / (n * xx - x * x) : 0.0;
    return { slope < 0.0 ? -60.0 / slope : 0.0, total };
}

void testRenderer (const fs::path& directory)
{
    const auto dry = dryOscillator();
    const auto first = render (dry, dry.size(), {}, Projection::signedField, {}, 64);
    const auto second = render (dry, dry.size(), {}, Projection::signedField, {}, 512);
    if (!std::equal (first.audio.begin(), first.audio.end(), second.audio.begin(), [] (Stereo a, Stereo b) {
            return a.left == b.left && a.right == b.right;
        }))
        throw std::runtime_error ("Render changed with block size");
    const auto file = directory / "roundtrip.wav";
    writeWave (file, first.audio);
    const auto restored = readWave (file);
    if (restored.size() != first.audio.size()
        || !std::equal (restored.begin(), restored.end(), first.audio.begin(), [] (Stereo a, Stereo b) {
            return std::abs (a.left - b.left) < 1.2e-7f && std::abs (a.right - b.right) < 1.2e-7f;
        }))
        throw std::runtime_error ("PCM24 WAV roundtrip failed");
}
}

int main (int argc, char** argv)
try
{
    if (argc != 2 && argc != 3)
        throw std::runtime_error ("Usage: reverb-render OUTPUT_DIR [--test | DRY_48K_PCM.wav]");
    const fs::path directory = argv[1];
    fs::create_directories (directory);
    if (argc == 3 && std::string_view (argv[2]) == "--test")
    {
        testRenderer (directory);
        return 0;
    }

    std::ofstream report (directory / "metrics.csv");
    std::ofstream decay (directory / "decay.csv");
    std::ofstream freeze (directory / "freeze.csv");
    std::ofstream settings (directory / "settings.csv");
    if (!report || !decay || !freeze || !settings)
        throw std::runtime_error ("Could not create measurement reports");
    report << "render,frames,peak,rms,lr_uncentred_correlation,mono_fold_db,max_sample_step,first_above_1e-6,matched_gain,offline_ms,worst_full_block_fraction\n";
    decay << "render,broadband_rt60_s,low_rt60_s,mid_rt60_s,high_rt60_s,low_energy_vs_broadband_db,mid_energy_vs_broadband_db,high_energy_vs_broadband_db,echo_occupancy_100_to_500ms\n";
    freeze << "second,rms,peak\n";
    settings << "render,frame,time_s,smear,damping,modulation,spread,feedback,freeze,mix,projection\n";
    report << std::setprecision (9);

    struct Variant { const char* name; Settings settings; Projection projection; };
    constexpr std::array variants {
        Variant { "sparse", { .time = 1.1f, .smear = 0.02f, .damping = 0.25f, .modulation = 0.0f, .mix = 1.0f }, Projection::positiveTaps },
        Variant { "lush", { .mix = 1.0f }, Projection::signedField },
        Variant { "lush-positive", { .mix = 1.0f }, Projection::positiveTaps },
        Variant { "experimental", { .time = 7.0f, .smear = 0.34f, .damping = 0.08f, .modulation = 1.0f, .spread = 1.0f, .mix = 1.0f }, Projection::signedField }
    };

    const Audio impulse { { 0.5f, 0.5f } };
    for (const auto& variant : variants)
    {
        const auto name = std::string ("impulse-") + variant.name;
        const auto wet = render (impulse, 12 * rate, variant.settings, variant.projection);
        settingsRow (settings, name, { 0, variant.settings }, variant.projection);
        writeWave (directory / (name + ".wav"), wet.audio);
        row (report, name, wet.audio, 1.0f, wet.milliseconds, wet.worstBlockFraction);
        const auto begin = wet.audio.begin() + rate / 10;
        const auto end = wet.audio.begin() + rate / 2;
        const auto occupied = std::count_if (begin, end, [] (Stereo s) {
            return std::max (std::abs (s.left), std::abs (s.right)) > 1.0e-6f;
        });
        const std::array bands { estimateDecay (wet.audio, 0), estimateDecay (wet.audio, 1),
                                 estimateDecay (wet.audio, 2), estimateDecay (wet.audio, 3) };
        decay << name;
        for (const auto band : bands)
            decay << ',' << band.seconds;
        for (std::size_t band = 1; band < bands.size(); ++band)
            decay << ',' << 10.0 * std::log10 (std::max (1.0e-20, bands[band].energy / bands[0].energy));
        decay << ',' << static_cast<double> (occupied) / static_cast<double> (end - begin) << '\n';
    }

    const std::array sources { argc == 3 ? std::string ("studio") : std::string ("oscillator"), std::string ("phrase") };
    const std::array stimuli { argc == 3 ? readWave (argv[2]) : dryOscillator(), dryPhrase() };
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto& source = sources[i];
        const auto& dry = stimuli[i];
        if (dry.empty())
            throw std::runtime_error ("Empty listening source");
        const auto total = dry.size() + 20 * rate;
        writeWave (directory / (source + "-dry.wav"), dry);
        row (report, source + "-dry", dry);
        std::array<Rendered, variants.size()> comparisons;
        double matchedRms = 1.0;
        for (std::size_t j = 0; j < variants.size(); ++j)
        {
            const auto& variant = variants[j];
            comparisons[j] = render (dry, total, variant.settings, variant.projection);
            matchedRms = std::min (matchedRms, measure (comparisons[j].audio).rms);
        }
        for (std::size_t j = 0; j < variants.size(); ++j)
        {
            const auto name = source + '-' + variants[j].name;
            const auto& wet = comparisons[j];
            const auto rms = measure (wet.audio).rms;
            const auto match = rms > 0.0 ? static_cast<float> (matchedRms / rms) : 1.0f;
            writeWave (directory / (name + "-wet.wav"), wet.audio);
            writeWave (directory / (name + "-matched.wav"), wet.audio, match);
            row (report, name + "-wet", wet.audio, match, wet.milliseconds, wet.worstBlockFraction);
            settingsRow (settings, name + "-wet", { 0, variants[j].settings }, variants[j].projection);
            auto mixedSettings = variants[j].settings;
            mixedSettings.mix = 0.35f;
            const auto mixed = render (dry, total, mixedSettings, variants[j].projection, {}, 256);
            writeWave (directory / (name + "-mix.wav"), mixed.audio);
            row (report, name + "-mix", mixed.audio, 1.0f, mixed.milliseconds, mixed.worstBlockFraction);
            settingsRow (settings, name + "-mix", { 0, mixedSettings }, variants[j].projection);
        }
    }

    const auto phrase = dryPhrase();
    for (const auto block : { 64u, 256u, 512u })
    {
        const auto name = "timing-lush-" + std::to_string (block);
        const auto timed = render (phrase, 8 * rate, variants[1].settings, variants[1].projection, {}, block);
        row (report, name, timed.audio, 1.0f, timed.milliseconds, timed.worstBlockFraction);
        settingsRow (settings, name, { 0, variants[1].settings }, variants[1].projection);
    }

    auto initial = Settings { .time = 7.0f, .smear = 0.12f, .modulation = 0.15f, .mix = 1.0f };
    auto held = initial;
    held.freeze = 1.0f;
    auto lush = held;
    lush.smear = 0.82f;
    auto experimental = held;
    experimental.smear = 0.38f;
    experimental.modulation = 1.0f;
    auto released = initial;
    released.time = 2.0f;
    const std::vector<Event> events { { rate * 3 / 2, held }, { 12 * rate, lush }, { 35 * rate, experimental },
                                      { 52 * rate, lush }, { 64 * rate, released } };
    const auto texture = render (dryOscillator(), 70 * rate, initial, Projection::signedField, events, 512);
    writeWave (directory / "oscillator-freeze-texture.wav", texture.audio);
    row (report, "oscillator-freeze-texture", texture.audio, 1.0f, texture.milliseconds, texture.worstBlockFraction);
    settingsRow (settings, "oscillator-freeze-texture", { 0, initial }, Projection::signedField);
    for (const auto event : events)
        settingsRow (settings, "oscillator-freeze-texture", event, Projection::signedField);

    const std::vector<Event> rhythmEvents { { rate * 15 / 4, held }, { 8 * rate, lush },
                                            { 16 * rate, experimental }, { 22 * rate, released } };
    const auto rhythm = render (phrase, 32 * rate, initial, Projection::positiveTaps, rhythmEvents, 256);
    writeWave (directory / "phrase-freeze-texture.wav", rhythm.audio);
    row (report, "phrase-freeze-texture", rhythm.audio, 1.0f, rhythm.milliseconds, rhythm.worstBlockFraction);
    settingsRow (settings, "phrase-freeze-texture", { 0, initial }, Projection::positiveTaps);
    for (const auto event : rhythmEvents)
        settingsRow (settings, "phrase-freeze-texture", event, Projection::positiveTaps);
    for (std::size_t second = 0; second < 70; ++second)
    {
        const auto first = texture.audio.begin() + static_cast<std::ptrdiff_t> (second * rate);
        const auto metrics = measure (Audio (first, first + rate));
        freeze << second << ',' << metrics.rms << ',' << metrics.peak << '\n';
    }
    return report && decay && freeze && settings ? 0 : 1;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
