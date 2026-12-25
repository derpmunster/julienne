/*
  ==============================================================================
    Julienne - Clock.h

    Two clocks run through every voice, both counted in samples of the loaded loop:

      musical time   where the song is in the loop. Advances with the host's tempo.
      the stream     how much sound has been played. Advances with pitch only.

    At the loop's own tempo they run side by side and the recording plays as it
    is. When they part, the layers fetch their sound from a third place, the
    source position, which starts on the stream at the end of an attack and is
    steered so that it reaches the next hit exactly when musical time does.
    A short sound stays on the stream until it has faded; what comes after it
    then has to fill the time that is left.
    A grace note, or the pick on the string, belongs to its hit: only the hit
    is on musical time, and the distance between them stays as recorded.
    Tempo may change at any moment: the next step is always aimed from where
    things stand now, so nothing has to be planned ahead or triggered again.
  ==============================================================================
*/
#pragma once

#include <algorithm>

namespace julienne
{

struct Clock
{
    double now = 0.0;       // musical time at the first sample of this block
    double rate = 1.0;      // musical time per output sample (tempo)
    double step = 1.0;      // stream per output sample (pitch)
    double target = 0.0;    // the next sound, for the layer that asks: where it begins in the recording...
    double due = 0.0;       // ...and when it has to begin, in musical time

    /** Musical time when the stream will have advanced by this much. */
    double after (double streamDistance) const noexcept { return now + streamDistance * rate / step; }

    /** Musical time at which the sound at `position` begins. beat: the hit that it goes with. */
    double timeOf (int position, int beat) const noexcept { return beat + (position - beat) * rate / step; }

    struct Step
    {
        double source;      // the new source position
        double behind;      // how much further a sound that keeps its length would have got
    };

    /** The source position for musical time `to`, coming from `source` at musical time `from`.
        Up to `lasting` it moves with the stream, unless a fast song leaves too little time for the rest.
        punch 1: at full speed, 0: evenly to the next sound, and anything in between. */
    Step steer (double source, double from, double to, double lasting, double punch) const noexcept
    {
        const double left = due - from, time = to - from, recorded = step / rate;
        if (left < 1.0 || to >= due)
        {
            const double next = std::max (target, source) + std::max (0.0, to - std::max (from, due));
            return { next, punch * (time * recorded - (next - source)) };
        }

        const double pace = std::clamp ((target - source) / left, 0.0, 8.0), kept = pace + punch * (recorded - pace);
        double next = source + time * pace;
        if (source < lasting && pace < 3.0 * recorded)
            next = source + std::max (std::min (time * kept, lasting - source), time * std::min (pace, kept));
        return { next, time * kept - (next - source) };
    }
};

} // namespace julienne
