/*
  ==============================================================================
    Julienne - Corrected.h

    The take with its strums moved and leveled, as strongly as wanted. Nothing is
    stretched: to make a gap longer, a piece of the ringing comes twice, where it
    matches itself best. To make it shorter, the ringing ends right before the
    next attack, which hides that.
  ==============================================================================
*/
#pragma once

#include "Correction.h"

namespace julienne::guitar
{

/** timing and loudness go from 0, as played, to 1, corrected. Both at 0 give the recording back. */
AudioData corrected (const AudioData&, const Correction&, double timing, double loudness);

} // namespace julienne::guitar
