/*
  ==============================================================================
    Julienne - WashPlayer.h

    Plays loops that are one long wash: big drums in a big room, a hit on every
    sixteenth, and never a quiet moment in between. Whatever fills a slower bar
    there, stretched or repeated, is heard as a flutter at every hit.

    So every chop plays once, at its recorded speed and at its full level, for
    nearly all of its length. Then the room rings on, see RoomTail, and hands
    over to the last moments before the next hit, which lead into it exactly as
    they were recorded. At the loop's own tempo, and faster, it is the recording.
  ==============================================================================
*/
#pragma once

#include "Clock.h"
#include "RoomTail.h"

namespace julienne
{

class Kernel;

class WashPlayer
{
public:
    /** From `position`, a moment before the attack. first and last: the slice; before it comes its own end if it repeats. */
    void restart (const AudioData&, const RoomTails&, double position, double attack, int next, int first, int last, bool repeats) noexcept;

    /** Whether it is at this place in the recording and plays nothing else. */
    bool reaches (double position) const noexcept { return std::abs ((crossed >= 1.0 ? late : at) - position) < 0.01 && (crossed <= 0.0 || crossed >= 1.0); }

    /** Adds n samples, a few dozen at most, with a gain that runs in a straight line. clock.due: when the next hit begins. */
    void render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept;

private:
    enum class Part { recording, early, late };         // early: up to the split and on. late: from before the split
    void read (Part, double position, const Kernel&, float& l, float& r) const noexcept;

    const AudioData* audio = nullptr;
    const RoomTails* tails = nullptr;
    const RoomTails::Gap* gap = nullptr;
    int next = 0, first = 0, last = 0;
    bool repeating = false;

    double at = 0.0;                // where the first part is
    double late = 0.0;              // and the second
    double crossed = 0.0;           // 0..1 from one to the other
    double crossing = 1.0;          // source samples that takes
    float likeness = 0.0f;
    bool rings = false;             // the first part goes on with the room, not with the recording
};

} // namespace julienne
