#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace timelooper
{
// A value typed into a knob's readout, in the readout's own terms ("2.5 s", "40 ms",
// "800 Hz", "1.2k", "FB 40%", "Rev 2x", "Open"), turned into a knob position.
//
// No per-knob maths: the knob is swept from end to end, each position is described as its
// readout would show it, and the position whose readout is nearest the typed value wins.
// So it works for every knob the plugin describes, and can't disagree with the readout.
//
// - Units are optional and convert: "2.5 s" = "2500 ms", "1.2 kHz" = "1200 Hz" = "1.2k".
//   A bare number is read in whichever unit the readout would show it in.
// - Words must match the readout's: "Loop -6" only looks at the Loop side of Balance,
//   "Rev 2x" at the reverse speeds. A name alone ("Open", "None", "Sine") picks that name.
// - Out of range goes to the nearest end.
// - A value the readout shows over a span of the knob lands in the middle of that span.
//
// Message thread only (builds strings).
namespace typed
{
struct Reading
{
    std::vector<std::string> words;
    bool hasNumber = false;
    double number = 0.0;      // as written
    std::string unit;         // as written, lower case ("ms", "khz", "%", "")
};

inline std::string lower (std::string_view text)
{
    std::string out (text);
    for (auto& c : out)
        c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
    return out;
}

inline bool isUnit (const std::string& word)
{
    for (const auto* unit : { "ms", "s", "sec", "hz", "khz", "k", "db", "db/pass", "%", "m", "st", "x" })
        if (word == unit)
            return true;
    return false;
}

// Splits "Slice 200 ms", "FB 40%", "~2.50 s", "Fwd +7 st", "Tape Rev 0.5x" into words,
// the first number and its unit.
inline Reading read (std::string_view text)
{
    Reading reading;
    std::vector<std::string> tokens;
    std::string token;
    for (const auto c : lower (text))
    {
        if (std::isspace (static_cast<unsigned char> (c)) || c == '~')
        {
            if (!token.empty())
                tokens.push_back (std::move (token));
            token.clear();
        }
        else
            token += c;
    }
    if (!token.empty())
        tokens.push_back (std::move (token));

    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        const auto& t = tokens[i];
        const auto startsNumber = std::isdigit (static_cast<unsigned char> (t[0])) || t[0] == '.'
                                  || ((t[0] == '+' || t[0] == '-') && t.size() > 1 && (std::isdigit (static_cast<unsigned char> (t[1])) || t[1] == '.'));
        if (!startsNumber || reading.hasNumber)
        {
            reading.words.push_back (t);
            continue;
        }
        char* end = nullptr;
        const auto number = std::strtod (t.c_str(), &end);
        if (end == t.c_str() || !std::isfinite (number))
        {
            reading.words.push_back (t);
            continue;
        }
        reading.hasNumber = true;
        reading.number = number;
        reading.unit = std::string (end);
        if (reading.unit.empty() && i + 1 < tokens.size() && isUnit (tokens[i + 1]))
            reading.unit = tokens[++i];
    }
    return reading;
}

// A unit and the factor to its base: ms -> s, kHz -> Hz.
struct Base
{
    std::string unit;
    double scale = 1.0;
};

inline Base base (const std::string& unit)
{
    if (unit == "ms")
        return { "s", 0.001 };
    if (unit == "sec")
        return { "s", 1.0 };
    if (unit == "khz" || unit == "k")
        return { "hz", 1000.0 };
    return { unit, 1.0 };
}

inline bool hasWords (const Reading& readout, const Reading& typed)
{
    return std::all_of (typed.words.begin(), typed.words.end(), [&] (const auto& w) {
        return std::find (readout.words.begin(), readout.words.end(), w) != readout.words.end();
    });
}

// The knob position (0..1) for `text`, or nothing if no readout matches it.
// `describeAt (position)` gives the readout at that position; `current` is where the knob
// is now (ties go to the reading in the unit it shows now, then the nearest position).
template <typename Describe>
std::optional<float> positionFor (std::string_view text, Describe&& describeAt, float current, int points = 2001)
{
    const auto want = read (text);
    if (!want.hasNumber && want.words.empty())
        return std::nullopt;
    const auto wantBase = base (want.unit);
    const auto shownUnit = base (read (describeAt (current)).unit).unit;

    struct Score
    {
        double error;
        std::size_t extraWords;
        int otherUnit;
        double distance;
        bool operator< (const Score& o) const
        {
            if (error < o.error || o.error < error)
                return error < o.error;
            if (extraWords != o.extraWords)
                return extraWords < o.extraWords;
            if (otherUnit != o.otherUnit)
                return otherUnit < o.otherUnit;
            return distance < o.distance;
        }
    };

    std::vector<std::string> shown (static_cast<std::size_t> (points));
    std::optional<Score> best;
    int bestIndex = -1;
    for (int i = 0; i < points; ++i)
    {
        const auto position = static_cast<float> (i) / static_cast<float> (points - 1);
        shown[static_cast<std::size_t> (i)] = describeAt (position);
        const auto got = read (shown[static_cast<std::size_t> (i)]);
        if (got.hasNumber != want.hasNumber || !hasWords (got, want))
            continue;
        const auto gotBase = base (got.unit);
        double error = 0.0;
        if (want.hasNumber)
        {
            if (!want.unit.empty())
            {
                if (gotBase.unit != wantBase.unit)
                    continue;
                // Relative where the unit can't go below zero (times, frequencies, sizes),
                // so 40 ms is as easy to hit as 4 s.
                const auto a = want.number * wantBase.scale, b = got.number * gotBase.scale;
                error = (a > 0.0 && b > 0.0) ? std::abs (std::log (a / b)) : std::abs (a - b);
            }
            else
                error = std::abs (want.number - got.number);   // a bare number, in the unit shown
        }
        const Score score { error, got.words.size() - want.words.size(), gotBase.unit == shownUnit ? 0 : 1,
                            std::abs (static_cast<double> (position - current)) };
        if (!best || score < *best)
        {
            best = score;
            bestIndex = i;
        }
    }
    if (bestIndex < 0)
        return std::nullopt;

    // The middle of the span showing the same readout.
    auto first = bestIndex, last = bestIndex;
    const auto& text0 = shown[static_cast<std::size_t> (bestIndex)];
    while (first > 0 && shown[static_cast<std::size_t> (first - 1)] == text0)
        --first;
    while (last < points - 1 && shown[static_cast<std::size_t> (last + 1)] == text0)
        ++last;
    // Ends stay ends, so "None" or "Off" sits fully at its end of the knob.
    if (first == 0)
        return 0.0f;
    if (last == points - 1)
        return 1.0f;
    return static_cast<float> (first + last) * 0.5f / static_cast<float> (points - 1);
}
}
}
