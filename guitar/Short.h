/*
  ==============================================================================
    Julienne - Short.h

    A lick of a few seconds. There is too little of it to follow a tempo or to
    learn where this player usually plays, so the beats are even, and the strict
    grid is the goal.
  ==============================================================================
*/
#pragma once

#include "Correction.h"

namespace julienne::guitar
{

/** The beats of a lick at about this tempo, the likeliest place for the count first. Without a tempo (0) they are guesses
    from the distances between the strums. Never sure, and empty when there are fewer than two strums. */
std::vector<Reading> countShort (const std::vector<Strum>&, double bpm);

/** Every strum onto sixteenths or triplets of such a reading, or to `grid` places in a beat. The loudness is findCorrection's work. */
Correction correctShort (const std::vector<Strum>&, const Reading&, double songBpm, int grid = 0);

} // namespace julienne::guitar
