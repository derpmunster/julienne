/*
  ==============================================================================
    Tahdistin - Clean.h

    Takes out of a recording what the player didn't play: steady noise (hiss,
    static, the hum of an amplifier), clicks and pops, and strokes that stick
    out far above all others.

    All of it happens before anything is played, so it may look at the whole
    recording at once. Nothing is moved: every sample stays at its place.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

namespace julienne::clean
{

/** How strongly, each from 0 (as recorded) to 1. */
struct Amounts
{
    float noise = 0.0f;
    float clicks = 0.0f;
    float peaks = 0.0f;

    bool any() const noexcept { return noise > 0.0f || clicks > 0.0f || peaks > 0.0f; }
    bool operator== (const Amounts&) const = default;
};

/** A part of the recording with nothing but noise, in frames. Empty: the noise is found by itself. */
struct Silence
{
    int from = 0, to = 0;

    bool known() const noexcept { return to > from; }
    bool operator== (const Silence&) const = default;
};

/** What was found, for the window. */
struct Report
{
    int clicks = 0;             // repaired
    int humHz = 0;              // 50 or 60, 0 = none found
    double noiseLevel = -120.0; // dB
};

/** In this order: clicks, hum and noise, peaks. The result is float. */
AudioData cleaned (const AudioData&, const Amounts&, const Silence& = {}, Report* = nullptr);

} // namespace julienne::clean
