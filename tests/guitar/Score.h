/*
  ==============================================================================
    Julienne - Score.h

    How well the strums and the beats of a take were found.
  ==============================================================================
*/
#pragma once

#include "Take.h"

#include "../../guitar/Beats.h"

namespace julienne::tests
{

enum class Beats { right, halfOff, halfOrDouble, wrong };

/** How much two lists of moments have in common, 0 to 1 (the F-measure): both missing and additional ones count. */
inline double agreement (const std::vector<double>& a, const std::vector<double>& b, double tolerance = 0.07)
{
    if (a.empty() || b.empty())
        return 0.0;
    int same = 0;
    size_t j = 0;
    for (const double x : a)
    {
        while (j < b.size() && b[j] < x - tolerance)
            ++j;
        if (j < b.size() && b[j] <= x + tolerance)
        {
            ++same;
            ++j;
        }
    }
    return 2.0 * same / (double) (a.size() + b.size());
}

constexpr double enough = 0.8;      // of the beats have to be right

/** What is wrong with these beats. The half beats, or only every second beat, are the mistakes that one click repairs. */
inline Beats judge (const std::vector<double>& found, const std::vector<double>& truth)
{
    std::vector<double> between, doubled, even, odd;
    for (size_t i = 0; i < truth.size(); ++i)
    {
        (i % 2 == 0 ? even : odd).push_back (truth[i]);
        if (i + 1 < truth.size())
        {
            between.push_back (0.5 * (truth[i] + truth[i + 1]));
            doubled.push_back (truth[i]);
            doubled.push_back (between.back());
        }
    }
    if (agreement (found, truth) > enough)
        return Beats::right;
    if (agreement (found, between) > enough)
        return Beats::halfOff;
    if (std::max ({ agreement (found, doubled), agreement (found, even), agreement (found, odd) }) > enough)
        return Beats::halfOrDouble;
    return Beats::wrong;
}

inline std::vector<double> barStarts (const std::vector<double>& beats, int firstBar, int beatsInBar)
{
    std::vector<double> out;
    for (size_t i = (size_t) std::max (0, firstBar); i < beats.size(); i += (size_t) std::max (1, beatsInBar))
        out.push_back (beats[i]);
    return out;
}

inline double median (std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    return values[(values.size() - 1) / 2];
}

/** Where the strums end up when each one is pulled onto the nearest sixteenth or triplet of these beats, compared with
    where they were meant to be: the distance of the middle strum, in ms. It needs the right tempo but not the right
    count, because sixteenths look the same from every half beat. */
inline double distanceAfterSnapping (const Take& take, const std::vector<guitar::Strum>& strums, const std::vector<double>& beats, Beats verdict)
{
    const double length = (beats.back() - beats.front()) / (double) (beats.size() - 1), lead = std::max (0.0, beats.front());
    auto beatAt = [&] (double t)
    {
        const size_t i = std::clamp<size_t> ((size_t) (std::upper_bound (beats.begin(), beats.end(), t) - beats.begin()), 1, beats.size() - 1);
        return (double) (i - 1) + (t - beats[i - 1]) / (beats[i] - beats[i - 1]);
    };

    std::vector<double> from { 0.0 }, to { 0.0 };
    for (const guitar::Strum& s : strums)
    {
        const double at = beatAt (s.seconds), triplet = std::round (3.0 * at) / 3.0;
        double place = std::round (4.0 * at) / 4.0;
        if (std::abs (at - triplet) * length + 0.02 < std::abs (at - place) * length && std::abs (triplet - std::round (triplet)) > 0.1)
            place = triplet;
        if (std::abs (at - place) * length > 0.38 * length / 4.0 + 0.012)
            place = at;                                                         // too far from any of them
        if (s.seconds < from.back() + 0.03)
            continue;
        double moved = lead + place * length;
        if (moved < to.back() + 0.03)
            moved = to.back() + s.seconds - from.back();
        from.push_back (s.seconds);
        to.push_back (moved);
    }
    from.push_back (take.seconds());
    to.push_back (std::max (lead + beatAt (take.seconds()) * length, to.back() + 0.05));
    const TimeMap map = moveStrums (from, to);

    // At half or double the tempo the strums can still be in time, only the counting is different.
    double counted = 1.0;
    if (verdict == Beats::halfOrDouble)
        counted = length < take.beatLength() / 1.4 ? 2.0 : 0.5;

    std::vector<double> off;
    for (const TrueStrum& s : take.strums)
        off.push_back (map.at (s.seconds) - s.beat * counted * length);
    const double start = median (off);
    for (double& x : off)
        x = 1000.0 * std::abs (x - start);
    return median (off);
}

constexpr double tight = 12.0;              // ms, for the middle strum
constexpr int suggestions = 3;              // other readings that the window has room to offer

struct Score
{
    std::string name;
    Beats beats = Beats::wrong;
    bool oneClick = false;                  // the first answer is right, or one of the suggestions is
    bool sure = true;
    bool barRight = false;                  // the beats are right, and so are the length and the start of the bar
    double trueBpm = 0.0, bpm = 0.0;
    double before = 0.0, after = 0.0;       // ms, how far the middle strum is off its place, as played and after snapping
    int strums = 0, found = 0, split = 0, extra = 0;
};

inline Score score (const Take& take, const std::vector<guitar::Strum>& strums, const std::vector<guitar::Reading>& readings)
{
    const guitar::Reading& first = readings.front();
    Score out;
    out.name = take.name;
    out.trueBpm = 60.0 / take.beatLength();
    out.bpm = first.bpm();
    out.sure = first.sure;
    out.beats = judge (first.beats, take.beats);
    for (size_t i = 0; i < readings.size() && i <= (size_t) suggestions; ++i)
        out.oneClick = out.oneClick || judge (readings[i].beats, take.beats) == Beats::right;
    out.barRight = out.beats == Beats::right && first.beatsInBar == take.beatsInBar
                   && agreement (barStarts (first.beats, first.firstBar, first.beatsInBar), barStarts (take.beats, take.firstBar, take.beatsInBar)) > enough;

    std::vector<double> off;
    for (const TrueStrum& s : take.strums)
        off.push_back (1000.0 * std::abs (s.seconds - take.timeOf (s.beat)));
    out.before = median (off);
    out.after = first.beats.size() < 4 ? 1.0e6 : distanceAfterSnapping (take, strums, first.beats, out.beats);

    // Each strum may be found once. What else was found within its reach means that it was split.
    constexpr double reach = 0.05;
    out.strums = (int) take.strums.size();
    std::vector<char> used (strums.size(), 0);
    for (const TrueStrum& s : take.strums)
    {
        int best = -1;
        for (int i = 0; i < (int) strums.size(); ++i)
        {
            const double distance = std::abs (strums[(size_t) i].seconds - s.seconds);
            if (! used[(size_t) i] && distance <= reach && (best < 0 || distance < std::abs (strums[(size_t) best].seconds - s.seconds)))
                best = i;
        }
        if (best >= 0)
        {
            used[(size_t) best] = 1;
            ++out.found;
        }
    }
    for (size_t i = 0; i < strums.size(); ++i)
        if (! used[i])
        {
            const bool close = std::any_of (take.strums.begin(), take.strums.end(), [&] (const TrueStrum& s) { return std::abs (strums[i].seconds - s.seconds) <= reach; });
            ++(close ? out.split : out.extra);
        }
    return out;
}

} // namespace julienne::tests
