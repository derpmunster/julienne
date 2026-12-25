#include "TempoGuess.h"

#include <cctype>
#include <cstdlib>

namespace julienne
{

namespace
{

/** 0 = every hit sits on a 1/16 line, 0.25 = they fall anywhere. */
double misfit (const std::vector<Hit>& hits, double sampleRate, double bpm)
{
    const double step = sampleRate * 15.0 / bpm;
    double sum = 0.0, weight = 0.0;
    for (const Hit& h : hits)
    {
        const double x = h.position / step;
        sum += h.strength * std::abs (x - std::round (x));
        weight += h.strength;
    }
    return weight > 0.0 ? sum / weight : 0.0;
}

/** A stated tempo is often rounded, "133" for 133.33. When the length says nearly the same, the length is exact. */
double refine (double stated, int frames, double sampleRate, const std::vector<Hit>& hits)
{
    const double beats = std::round (frames / sampleRate * stated / 60.0);
    if (beats < 1.0)
        return stated;

    const double exact = beats * 60.0 * sampleRate / frames;
    if (std::abs (exact - stated) > 0.51)
        return stated;                   // a tail after the last beat, not a rounded number

    return misfit (hits, sampleRate, exact) <= misfit (hits, sampleRate, stated) + 0.01 ? exact : stated;
}

} // namespace

double tempoInName (const std::string& name)
{
    struct Number { double value; size_t begin, end; };
    std::vector<Number> numbers;
    for (size_t i = 0; i < name.size();)
    {
        if (! std::isdigit ((unsigned char) name[i]))
        {
            ++i;
            continue;
        }
        size_t end = i;
        while (end < name.size() && std::isdigit ((unsigned char) name[end]))
            ++end;
        if (end + 1 < name.size() && name[end] == '.' && std::isdigit ((unsigned char) name[end + 1]))
            for (++end; end < name.size() && std::isdigit ((unsigned char) name[end]);)
                ++end;

        double value = 0.0, unit = 1.0;                  // not strtod: it follows the system's decimal comma
        bool fraction = false;
        for (size_t k = i; k < end; ++k)
        {
            if (name[k] == '.')
                fraction = true;
            else if (fraction)
                value += (name[k] - '0') * (unit *= 0.1);
            else
                value = value * 10.0 + (name[k] - '0');
        }
        numbers.push_back ({ value, i, end });
        i = end;
    }

    auto isSpace = [&] (size_t i) { return name[i] == ' ' || name[i] == '_' || name[i] == '-'; };
    auto bpmAt = [&] (size_t i)
    {
        return i + 3 <= name.size() && std::tolower ((unsigned char) name[i]) == 'b'
            && std::tolower ((unsigned char) name[i + 1]) == 'p' && std::tolower ((unsigned char) name[i + 2]) == 'm';
    };

    // "140bpm", "140 BPM", "bpm140": sure.
    for (const Number& n : numbers)
    {
        size_t after = n.end;
        while (after < name.size() && isSpace (after))
            ++after;
        if (bpmAt (after) && n.value >= 40.0 && n.value <= 300.0)
            return n.value;
    }
    for (const Number& n : numbers)
    {
        size_t before = n.begin;
        while (before > 0 && isSpace (before - 1))
            --before;
        if (before >= 3 && bpmAt (before - 3) && n.value >= 40.0 && n.value <= 300.0)
            return n.value;
    }

    // A lone number such as "drums_140_03.wav" or "174 amen": only as a word of its own and in the usual range.
    double found = 0.0;
    for (const Number& n : numbers)
    {
        const bool alone = (n.begin == 0 || isSpace (n.begin - 1) || name[n.begin - 1] == '(' || name[n.begin - 1] == '[')
                        && (n.end == name.size() || isSpace (n.end) || name[n.end] == '.' || name[n.end] == ')' || name[n.end] == ']');
        if (! alone || n.value < 60.0 || n.value > 200.0)
            continue;
        if (found != 0.0)
            return 0.0;                  // two candidates are none
        found = n.value;
    }
    return found;
}

TempoGuess guessTempo (int frames, double sampleRate, const std::vector<Hit>& hits, const TempoHints& hints)
{
    using From = TempoGuess::From;
    if (frames <= 0)
        return { hints.songBpm, From::Song };

    const double seconds = frames / sampleRate;
    if (hints.fileBpm >= 40.0 && hints.fileBpm <= 300.0)
        return { refine (hints.fileBpm, frames, sampleRate, hits), From::File };
    if (hints.fileBeats > 0)
        if (const double bpm = hints.fileBeats * 60.0 / seconds; bpm >= 40.0 && bpm <= 300.0)
            return { bpm, From::File };

    if (const double named = tempoInName (hints.name); named > 0.0)
        return { refine (named, frames, sampleRate, hits), From::Name };

    struct Candidate { double bpm, misfit; };
    std::vector<Candidate> candidates;
    for (int bars : { 1, 2, 4, 8, 16 })
        if (const double bpm = bars * 240.0 / seconds; bpm >= 70.0 && bpm <= 180.0)
            candidates.push_back ({ bpm, misfit (hits, sampleRate, bpm) });
    if (candidates.empty())
        return { hints.songBpm, From::Song };

    double best = 1.0;
    for (const Candidate& c : candidates)
        best = std::min (best, c.misfit);

    auto away = [&] (double bpm) { return std::abs (std::log2 (bpm / hints.songBpm)); };
    const Candidate* chosen = nullptr;
    for (const Candidate& c : candidates)
        if (c.misfit <= best + 0.04 && (chosen == nullptr || away (c.bpm) < away (chosen->bpm)))
            chosen = &c;
    return { chosen->bpm, From::Length };
}

} // namespace julienne
