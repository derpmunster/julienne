/*
  ==============================================================================
    Julienne - WashPlayer.h

    Plays loops that are one long wash: big drums in a big room, a hit on every
    sixteenth, and never a quiet moment in between. Whatever fills a slower bar
    there, stretched or repeated, is heard as a flutter at every hit.

    So nothing fills it. Every chop plays once, at its recorded speed, and dies
    away before its sound runs out: the level falls and a low-pass closes with
    it, as in a drier room. The more the song slows down, the earlier that
    begins. At the loop's own tempo, and faster, nothing happens at all.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"
#include "Clock.h"

namespace julienne
{

class WashPlayer
{
public:
    /** From `position`, a moment before the attack. first and last: the slice; before it comes its own end if it repeats. */
    void restart (const AudioData&, double position, double attack, int next, int first, int last, bool repeats) noexcept;

    /** Whether it is at this place in the recording and has not begun to fade. */
    bool reaches (double position) const noexcept { return level > 0.9999f && std::abs (at - position) < 0.01; }

    /** Adds n samples, a few dozen at most, with a gain that runs in a straight line. */
    void render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept;

private:
    /** How far the fade has come at this place, 0..1, and what that means for the level. */
    double faded (double position, const Clock&) const noexcept;
    static float levelAt (double faded) noexcept;

    const AudioData* audio = nullptr;
    int next = 0, first = 0, last = 0;
    bool repeating = false;
    double attack = 0.0, at = 0.0;              // at: the read position
    float level = 1.0f;
    float open = 1.0f;                          // the low-pass, 1: not there
    float lowLeft[2] = {}, lowRight[2] = {};    // two poles for each side
};

} // namespace julienne
