/*
  ==============================================================================
    Julienne - Takes.h

    A long recording in which the same thing was played again and again: where
    each take is, which ones are whole, and which one is played best.
  ==============================================================================
*/
#pragma once

#include "Beats.h"

#include <functional>

namespace julienne::guitar
{

struct FoundTake
{
    double from = 0.0, to = 0.0;        // seconds: from its first strum to its last one
    double until = 0.0;                 // when something else is played, or the recording ends
    int strums = 0;

    enum class Kind
    {
        whole,
        noStart,                        // the recording begins in the middle of it
        noEnd,                          // the recording ends in the middle of it
        brokenOff,                      // much shorter than the others: a false start
        tooLong                         // much longer: perhaps two takes without a pause between them
    } kind = Kind::whole;

    double unevenMs = 0.0;              // how far a strum usually is from where the ones around it want it
    double unlike = 1.0;                // how different its notes are from those of the other takes. 1 = as usual, 1.5 = half as much again
    double points = 0.0;                // 0 to 100, only to compare takes of one recording. 0 = it isn't whole
};

struct Takes
{
    std::vector<FoundTake> all;         // in time order
    int best = -1;                      // -1 when there is nothing to choose from
    double pause = 0.0;                 // seconds without a strum that end a take: as asked for, or as found
    double bpm = 0.0;                   // what most of the whole takes agree on. 0 = they don't, or nobody can tell
    int beatsInBar = 0;                 // the same
};

/** pause = 0: finds out by itself how long the player waits between two takes. bpm = the tempo, if it is known.
    A long recording takes a while. When stop says true the answer doesn't matter any more, and comes soon. */
Takes findTakes (const AudioData&, const std::vector<Strum>&, double pause = 0.0, double bpm = 0.0, const std::function<bool()>& stop = {});

} // namespace julienne::guitar
