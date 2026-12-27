/*
  ==============================================================================
    Julienne - Strums.h

    The strums of a recorded guitar: when each one begins and how hard it was
    played. This list is all that finding the strums and finding the beat have
    in common, so either can be improved without waiting for the other.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

namespace julienne::guitar
{

/** One movement of the hand. The strings of a chord sound one after the other, and all of them are one strum. */
struct Strum
{
    double seconds = 0.0;       // where its first string begins, from the start of the recording
    double strength = 0.0;      // how loud it begins. 1 = a loud strum of this take (80 of 100 are softer); 0.15 to 1.3
    double bass = 0.0;          // how much low sound (below about 130 Hz) it adds. 1 = as much as the strums with the most; 0 to 1.3
};

/** All strums, in time order. */
std::vector<Strum> findStrums (const AudioData&);

/** Strength and bass for strums whose beginnings are already known. */
std::vector<Strum> measureStrums (const AudioData&, const std::vector<double>& seconds);

} // namespace julienne::guitar
