/*
  ==============================================================================
    Julienne - Loop.h

    What the producer works on: one sample, its tempo and its slices.

    A Loop never changes. Every edit builds a new one and hands it to the
    Instrument, so the audio thread can read it without a lock. That is cheap:
    the sound itself is shared, only the small table of slices is new.
  ==============================================================================
*/
#pragma once

#include "SliceVoice.h"

#include <memory>

namespace julienne
{

/** The slices sit on the keys upwards from C5 in FL's naming; the key below plays the whole loop. */
constexpr int firstSliceKey = 60, wholeLoopKey = 59, mostSlices = 64;

constexpr double slowestBpm = 20.0, fastestBpm = 400.0;

/** How long a slice is, in beats. A drum loop is played in sections, so one beat is the standard. */
constexpr double everyHit = 0.0, standardSection = 1.0;
constexpr double sections[] = { 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, everyHit };

/** What the producer does to a single slice. The times are real time, whatever the tempo: a short hit stays short. */
struct Shape
{
    static constexpr float longestAttack = 1.0f, shortestDecay = 0.01f, longestDecay = 5.0f;

    float attack = 0.0f;        // seconds from silence to full level
    float decay = 0.0f;         // seconds from there back to silence; 0 = it stays
    bool reverse = false;

    /** A straight line up, then a fall that is fast at first, as a struck sound's, and really arrives at zero. */
    double gainAt (double seconds) const noexcept
    {
        if (seconds < attack)
            return seconds / attack;
        if (decay <= 0.0f)
            return 1.0;
        const double rest = std::exp (-steepness);
        return std::max (0.0, (std::exp (-steepness * (seconds - attack) / decay) - rest) / (1.0 - rest));
    }
    static constexpr double steepness = 5.0;

    bool operator== (const Shape&) const = default;
};

/** A slice played backwards, as a small recording of its own: the stretcher then treats it like any other sound,
    and only slices that are reversed take memory. */
struct Reversed
{
    Sample sample;
    int from, to;               // which part of the loop
    int start;                  // where it begins in here, after a little of what comes before

    /** Backwards, a hit is a swell, and what makes it one is the last moment before it stops. */
    struct Swell { int start, peak; };
    std::vector<Swell> swells;  // the last one peaks at the end
};

/** As slow as loading that much sound, so not for the audio thread and not for the window's either. */
std::shared_ptr<const Reversed> reverse (const Sample&, int from, int to);

struct Slice
{
    int start = 0, end = 0;     // in the sample; no audio in here
    double beat = 0.0;          // where it sits in the groove
    Shape shape {};
    const Reversed* reversed = nullptr;     // the loop owns it. Until it is ready a reversed slice plays forwards
};

struct Loop
{
    std::shared_ptr<const Sample> sample;
    std::vector<Slice> slices;
    double bpm = 120.0;
    int beats = 4;              // the whole loop, always whole beats
    int length = 0;             // the same in source samples
    std::vector<std::shared_ptr<const Reversed>> reversed;
    double section = standardSection;       // longer than asked for when a long loop would run out of keys
};

/** Whole beats in a recording, at least one. */
int beatsIn (int frames, double sampleRate, double bpm) noexcept;

/** Cuts the sample into sections, or at every hit. A section starts on the hit that is played on its line, early or late.
    recorded = frames in the file, without the silence the loader adds. */
std::shared_ptr<Loop> makeLoop (std::shared_ptr<const Sample>, int recorded, double bpm, double section = standardSection);

/** The slice, or the whole loop, on a key. start == end when there is none. */
Slice onKey (const Loop&, int key) noexcept;

struct PatternNote
{
    int key = firstSliceKey;
    double beat = 0.0, length = 0.0;     // in beats
};

/** The original groove as notes, one per slice. */
std::vector<PatternNote> patternOf (const Loop&);

} // namespace julienne
