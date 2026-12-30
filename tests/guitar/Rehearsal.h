/*
  ==============================================================================
    Julienne - Rehearsal.h

    One long recording of the same piece played again and again, as somebody
    makes it who hopes that one of them is good: it begins in the middle of a
    take and ends in the middle of another, some are broken off, one has a wrong
    chord, and they are played more or less evenly. The truth is known.
  ==============================================================================
*/
#pragma once

#include "MadeUp.h"

#include <functional>

namespace julienne::tests
{

struct Rehearsal
{
    struct Piece { double from = 0.0, to = 0.0, jitter = 0.0; bool whole = true, wrong = false; };       // first and last strum
    AudioData audio;
    std::vector<Piece> takes;
    int best = 0;
    double bpm = 0.0;
    int beatsInBar = 4;
};

/** play (i, wrong): somebody plays it for the i-th time, evenly, and with a wrong chord if asked to.
    least, most: seconds between two takes. Unless canBeWrong is false, one of them is even, but with that chord. */
inline Rehearsal rehearse (const std::function<Take (int, bool)>& play, unsigned seed, int count, double least, double most, bool canBeWrong = true)
{
    Gauss random (seed);
    Rehearsal out;
    const int best = 1 + (int) (random.uniform() * (count - 2)), wrong = canBeWrong ? 1 + (best + 1) % (count - 2) : -1;
    out.best = best;
    std::vector<float> sound;
    const double rate = 44100.0;
    const auto wait = [&] (double seconds)
    {
        for (int i = (int) (seconds * rate); --i >= 0;)
            sound.push_back ((float) (0.0005 * (2.0 * random.uniform() - 1.0)));
    };
    for (int i = 0; i < count; ++i)
    {
        const bool noStart = i == 0, noEnd = i == count - 1, broken = ! noStart && ! noEnd && i != best && i != wrong && random.uniform() < 0.3;
        Rehearsal::Piece p;
        p.jitter = i == best ? 0.006 : i == wrong ? 0.005 : 0.016 + 0.014 * random.uniform();
        p.wrong = i == wrong;
        p.whole = ! noStart && ! noEnd && ! broken;
        Take t = loosen (play (i, p.wrong), p.jitter, 0.01, seed * 77 + (unsigned) i);
        const size_t strums = t.strums.size(), some = (size_t) ((0.25 + 0.4 * random.uniform()) * (double) strums);
        double from = t.strums.front().seconds - 0.05, to = t.seconds();
        size_t first = 0, last = strums - 1;
        if (noStart)
        {
            first = some;
            from = t.strums[some].seconds + 0.03;                       // even its first strum has no beginning
        }
        else if (noEnd || broken)
        {
            last = some;
            to = t.strums[some].seconds + (noEnd ? 0.15 : 0.5);
        }
        if (! noStart)
            wait (least + (most - least) * random.uniform());
        const double begins = (double) sound.size() / rate - from, gain = 0.6 + 0.4 * random.uniform();
        const int start = (int) (from * rate), end = std::min (t.audio.frames, (int) (to * rate)), fade = noEnd ? 1 : (int) (0.05 * rate);
        for (int n = start; n < end; ++n)
            sound.push_back ((float) (gain * t.audio.at (0, n) * std::min (1.0, (double) (end - n) / fade)));
        p.from = t.strums[first].seconds + begins;
        p.to = t.strums[last].seconds + begins;
        out.takes.push_back (p);
    }
    out.audio.sampleRate = rate;
    out.audio.frames = (int) sound.size();
    out.audio.pcmFloat = std::move (sound);
    return out;
}

inline Rehearsal rehearse (const Pattern& pattern, double bpm, unsigned seed, int count, double length = 20.0, double least = 2.0, double most = 6.0)
{
    Gauss random (seed + 7);
    const int song = (int) (4.0 * random.uniform());
    Rehearsal out = rehearse ([&] (int i, bool wrong) { return makeUp (pattern, bpm * (1.0 + 0.01 * random.uniform()), seed * 100 + (unsigned) i, length, song, wrong ? 3 : -1); }, seed, count, least, most);
    out.bpm = bpm;
    out.beatsInBar = pattern.beatsInBar;
    return out;
}

} // namespace julienne::tests
