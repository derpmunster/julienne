/*
  ==============================================================================
    Julienne - Bridge.h

    Moves strums apart or together by stretching what rings between them.

    Around every strum the result is the recording itself. In between a phase
    vocoder plays the recording a little slower or faster. A usual one arrives at
    the next strum with waves that don't fit the recording there, and joining the
    two is heard as a thump in every note that rings on. This one looks ahead:
    it knows how far off each partial will be when it arrives, and turns it there
    little by little on the way. So nothing has to be faded over.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

namespace julienne::guitar
{

/** A strum that starts at sample `from` of the recording, and at `to` in the result. */
struct Anchor
{
    long from = 0, to = 0;
};

/** The strums have to be in order in both, and there has to be one at least. What comes before the first one and after the last one
    keeps its length. Where neighbors move equally far, the result is the recording, sample by sample. */
AudioData bridge (const AudioData&, const std::vector<Anchor>&, long frames);

} // namespace julienne::guitar
