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

    double bpm() const noexcept
    {
        return beats.size() > 2 ? 60.0 * (double) (beats.size() - 1) / (beats.back() - beats.front()) : 0.0;
    }
};

/** songBpm = the tempo of the project, 0 when there is none to go by. Never empty, but a reading can be without beats.
    With the song's tempo, the first three suggestions are other places for the count, and then come double and half the
    tempo (in bars of four). Without it, they are one other count and two other tempos. Only the first can be sure. */
std::vector<Reading> findBeats (const AudioData&, const std::vector<Strum>&, double songBpm);

} // namespace julienne::guitar
