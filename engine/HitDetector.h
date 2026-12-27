/*
  ==============================================================================
    Julienne - HitDetector.h

    Finds the hits in a loop, once, on the loader thread.

    Two steps, because one number cannot be both sensitive and exact:

      1. Where is something new?  Rise in level per frequency band (spectral
         flux on a log scale), so a quiet hat over a loud kick tail still counts.
      2. On which sample does it start?  The steepest rise in short-time energy
         near that spot, walked back to where the hit leaves the background.

    The result keeps every hit with its strength. The sensitivity only
    filters this list, so turning it never re-analyses anything. The stretcher
    uses the full list: it needs to know about ghost notes that the producer
    does not want as slices.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"

namespace julienne
{

struct Hit
{
    int position = 0;        // first sample of the attack
    float strength = 0.0f;   // 0..1, how clearly it stands out
};

/** All hits in time order, including very soft ones. */
std::vector<Hit> findHits (const AudioData&);

/** Where the hits are that stand out enough. sensitivity 0..1, from only the loudest to nearly all; the loop start is always a slice. */
std::vector<int> pickSlices (const std::vector<Hit>&, float sensitivity);

/** How much louder it gets at this place, in dB: in the whole sound or in its highs, whichever shows it better. */
double riseAt (const AudioData&, int position) noexcept;

/** Below this many dB a place is in the middle of a sound, and nothing is hit there that would hide a sudden start. */
constexpr double clearRise = 6.0;

} // namespace julienne
