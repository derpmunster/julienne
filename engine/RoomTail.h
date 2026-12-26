/*
  ==============================================================================
    Julienne - RoomTail.h

    How the sound between two hits would have gone on. When a song is slower
    than the loop, the recording runs out before the next hit comes. Silence is
    heard as a pause, and stretching or repeating what is there as a flutter.

    A room doesn't know what comes next either: it rings on in the colour it
    has. So shortly before the next hit the recording is split, and from there
    it is carried on in both directions, forward from the first part and
    backward from the second. Each goes on in the tones that ring at that moment
    and lets them die away, over soft new noise of the same colour. Between
    those two the player fades, however long it takes.

    Made once, on the loader thread. Only for loops that are played by
    WashPlayer: some 6 MB for four bars.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"

#include <cstddef>
#include <vector>

namespace julienne
{

struct Anchor;

struct RoomTails
{
    struct Gap
    {
        int start = 0, next = 0;       // from one hit to the next, source samples
        int split = 0;
        int count = 0;                 // how long each of the two is
        size_t offset = 0;             // the forward one; the backward one follows
    };

    int channels = 1;
    std::vector<Gap> gaps;
    std::vector<float> data;           // interleaved. The backward ones begin at the split, too, and run towards the hit before

    /** The gap that this place is in, if it ends where it should. */
    const Gap* find (double position, int next, int tolerance) const noexcept
    {
        for (const Gap& g : gaps)
            if (position >= g.start - tolerance && position < g.next - tolerance)
                return next >= g.next - tolerance && next <= g.next + tolerance ? &g : nullptr;
        return nullptr;
    }

    const float* forward (const Gap& g, int i) const noexcept  { return data.data() + g.offset + (size_t) i * (size_t) channels; }
    const float* backward (const Gap& g, int i) const noexcept { return forward (g, g.count + i); }
};

/** Between all strokes. Runs on the loader thread. */
RoomTails makeRoomTails (const AudioData&, const std::vector<Anchor>&);

} // namespace julienne
