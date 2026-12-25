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

struct Slice
{
    int start = 0, end = 0;     // in the sample; no audio in here
    double beat = 0.0;          // where it sits in the groove
};

struct Loop
{
    std::shared_ptr<const Sample> sample;
    std::vector<Slice> slices;
    double bpm = 120.0;
    int beats = 4;              // the whole loop, always whole beats
    int length = 0;             // the same in source samples
    double section = standardSection;       // longer than asked for when a long loop would run out of keys
};

/** Whole beats in a recording, at least one. */
int beatsIn (int frames, double sampleRate, double bpm) noexcept;

/** Cuts the sample into sections, or at every hit. A section starts on the hit that is played on its line, early or late.
    recorded = frames in the file, without the silence the loader adds. */
std::shared_ptr<const Loop> makeLoop (std::shared_ptr<const Sample>, int recorded, double bpm, double section = standardSection);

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
