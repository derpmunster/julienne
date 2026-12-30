/*
  ==============================================================================
    Julienne - Beats.h

    Where the beats of a take are when nobody played to a click.

    The answer is a list of complete readings of the take, the likeliest first.
    The others are what the window offers for one click when the first is wrong.
  ==============================================================================
*/
#pragma once

#include "Strums.h"

namespace julienne::guitar
{

struct Reading
{
    std::vector<double> beats;      // seconds, over the whole take. In 6/8 a beat is three eighths long
    int beatsInBar = 4;             // 3/4 has 3, 6/8 has 2
    int firstBar = 0;               // which of the beats is the first one of a bar
    bool sure = true;               // false: the take is not understood and stays as it was played
    bool isShort = false;           // a lick of a few beats, see Short.h

    /** Between two attempts nobody plays, so the beats there are only filled in: from the last one of the first attempt to
        the first one of the next. They aren't as long as the others. */
    struct Pause { int from = 0, to = 0; bool operator== (const Pause&) const = default; };
    std::vector<Pause> pauses {};

    double bpm() const noexcept
    {
        if (beats.size() < 3)
            return 0.0;
        double count = (double) (beats.size() - 1), seconds = beats.back() - beats.front();
        for (const Pause& p : pauses)
        {
            count -= p.to - p.from;
            seconds -= beats[(size_t) p.to] - beats[(size_t) p.from];
        }
        return seconds > 0.0 ? 60.0 * count / seconds : 0.0;
    }
};

/** songBpm = the tempo of the project, 0 when there is none to go by. Never empty, but a reading can be without beats.
    With the song's tempo, the first three suggestions are other places for the count, and then come double and half the
    tempo (in bars of four). Without it, they are one other count and two other tempos. Only the first can be sure. */
std::vector<Reading> findBeats (const AudioData&, const std::vector<Strum>&, double songBpm);

/** The same, but a take that breaks off and begins again after a pause is counted attempt by attempt: nobody comes in on
    the beat of the one before. Each gets its own beat 1, and the pause gets as many beats as make the bars go on. */
std::vector<Reading> findBeatsOfAttempts (const AudioData&, const std::vector<Strum>&, double songBpm);

} // namespace julienne::guitar
