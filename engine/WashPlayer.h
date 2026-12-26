/*
  ==============================================================================
    Julienne - WashPlayer.h

    Plays loops that are one long wash: big drums in a big room, a hit on every
    sixteenth, and never a quiet moment in between. Taken apart into layers and
    stretched, their lows begin to hum and the room turns grainy, many times a
    second. So nothing is stretched here. The recording itself is played, and
    when a slower song leaves a gap before the next hit, the player goes back
    once, by just the time that is missing, from and to where the sound matches
    best. It does so late, long after the attack, and never plays an attack twice.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"
#include "Clock.h"
#include "Layers.h"

namespace julienne
{

class WashPlayer
{
public:
    /** Plays on to `next` without a break, if nothing changes. */
    bool reaches (double position) const noexcept { return level > 0.9999f && fadeLength <= 0.0 && std::abs (at - position) < 0.01; }

    /** From `position`, a moment before the attack. first and last: the slice; before it comes its own end if it repeats. */
    void restart (const AudioData&, const Wash&, double position, double attack, int next, int first, int last, bool repeats) noexcept;

    /** Adds n samples with a gain that runs in a straight line. clock.due is when `next` has to begin. */
    void render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept;

private:
    /** How much recording is missing until the next hit, if it goes on like this. */
    double missing (const Clock&) const noexcept;
    void look (const Clock&) noexcept;
    void read (double position, const Kernel&, float& l, float& r) const noexcept;

    const AudioData* audio = nullptr;
    const Wash* wash = nullptr;
    int next = 0, first = 0, last = 0;
    bool repeating = false;
    double attack = 0.0;
    double at = 0.0;                // read position
    float level = 1.0f;
    int jumps = 0;                  // since the hit

    struct Plan
    {
        double from = -1.0;         // where to go back, negative while that is not known
        double back = 0.0, fade = 0.0;
        float gain = 1.0f, likeness = 0.0f;
    };
    Plan plan;

    double older = 0.0;             // read position of what fades out
    float olderLevel = 1.0f, likeness = 0.0f;
    double fadeAt = 0.0, fadeLength = 0.0;      // source samples; 0: not fading
};

} // namespace julienne
