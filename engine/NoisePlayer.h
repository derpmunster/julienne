/*
  ==============================================================================
    Julienne - NoisePlayer.h

    Stretches the noise layer: sticks, snares, hats, air.

    What the ear follows in noise is its loudness, and what it hates is hearing
    the same noise twice. So the two are played separately. The loudness curve
    is stretched as a curve. Under it runs noise of constant loudness, made of
    pieces of the recording from around the source position, forwards or
    backwards, picked to repeat as little as possible of what was just heard.
    The pieces have no loudness of their own, so there is no pumping, and no
    pattern in them, so there is no stutter, at any tempo.

    Attacks are played as recorded, and a missed ghost note turns into a soft
    swell at the right time instead of a double click. A snare or a closed hat
    fades as fast as it was recorded, a cymbal as slowly as the song needs.
  ==============================================================================
*/
#pragma once

#include "Clock.h"
#include "Kernel.h"
#include "Layers.h"

namespace julienne
{

class NoisePlayer
{
public:
    /** Plays as recorded from `position`, at least until `attackEnd` (source samples).
        punch 0..1: how much of their own length short sounds keep. */
    void restart (const Layers&, int anchor, int loopEnd, double position, double attackEnd, double sampleRate, float punch) noexcept;

    /** True while the next n output samples are still as recorded. */
    bool plan (int n, const Clock&) noexcept;

    /** Adds the planned samples, scaled by a gain ramp. */
    void render (float* left, float* right, int n, const Clock&, float gain, float gainStep) noexcept;

    void skip (int n, const Clock& c) noexcept
    {
        stream += n * c.step;
        current.position += n * c.step;
    }

private:
    struct Grain
    {
        double position = 0.0, direction = 1.0;
        float polarity = 1.0f;
        bool verbatim = true;
    };

    struct LevelRun;

    /** An attack keeps its speed at any Punch. */
    Clock::Step steer (const Clock& clock, double at, double from, double to) const noexcept
    {
        return clock.steer (at, from, to, lasting, at < attackEnd ? 1.0 : (double) punch);
    }

    void startGrain (const Clock&) noexcept;
    float loudness() const noexcept;
    void play (Grain&, float* left, float* right, int n, const Clock&, const Kernel&,
               float curve, float curveStep, float gain, float gainStep) const noexcept;

    const Layers* layers = nullptr;
    int anchor = 0;
    double begin = 0.0, end = 0.0;      // from this hit to the next, in source samples

    double stream = 0.0;
    double nextGrain = 0.0;             // stream position where the next piece starts to fade in
    double hop = 512.0;                 // length of one fade, source samples
    double fadeStart = 0.0;
    double spread = 1764.0;             // how far around the source position pieces may come from
    double attackLength = 265.0;        // the first milliseconds of a hit never come back in its tail
    bool fading = false;
    float likeness = 0.0f;              // correlation of the two pieces in the fade
    Grain current, previous;

    struct Heard
    {
        double position = 0.0, direction = 1.0, stream = 0.0;
    };
    Heard heard[4];                     // the latest pieces, to avoid hearing them again

    double source = -1.0;               // where the loudness curve is read; negative while as recorded
    double attackEnd = 0.0, lasting = 0.0;      // up to where the attack and the whole sound keep their recorded speed
    double lastLevel = 0.0;             // the curve is good up to here: then the next hit begins to show
    double behind = 0.0;                // how much longer than its recording it has been fading by itself...
    float fall = 0.0f, ground = 0.0f;   // ...how fast, natural log per source sample, and down to where
    float punch = 1.0f;
    uint32_t random = 1;
};

} // namespace julienne
