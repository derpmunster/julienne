/*
  ==============================================================================
    Tahdistin - Ends.h

    Where the playing in a recording begins, and where its last note has rung
    out. What lies outside of that is the wait before the first strum and the
    way to the stop button.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

namespace julienne::tahdistin
{

/** In frames. */
struct Ends
{
    int from = 0, to = 0;       // from a moment before the first sound, to where the last one can't be heard any more
    int fade = 0;               // at the end, so that the noise of the room doesn't stop all at once. 0 = nothing goes there
    int noiseFrom = 0, noiseTo = 0;     // the longest part outside with nothing but noise. Empty if there is hardly any noise
    bool unclear = false;       // nothing was found, though there is a steady sound at one of the ends that could be noise
};

/** When in doubt it keeps too much: a note must never lose its beginning or its ring. A sound that is nothing but the take's
    noise helps, if there is one: without a rest in the take, soft playing could be taken for noise. */
Ends findEnds (const AudioData&, const AudioData* noiseAlone = nullptr);

} // namespace julienne::tahdistin
