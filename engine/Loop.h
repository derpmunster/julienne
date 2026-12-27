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

/** How many slices the producer can ask for. A drum loop is played in parts, so the standard is not a slice for every hit. */
constexpr int fewestSlices = 2, mostAskedFor = 32, standardSlices = 8, everyHit = mostSlices;

/** What the producer does to a single slice. The times are real time, whatever the tempo: a short hit stays short. */
struct Shape
{
    static constexpr float longestAttack = 1.0f, shortestDecay = 0.01f, longestDecay = 5.0f;

    float attack = 0.0f;        // seconds from silence to full level
    float decay = 0.0f;         // seconds from there back to silence; 0 = it stays
    bool reverse = false;

    /** -1..1. 0 is a straight line; above it the change is fast at first, below it fast at the end.
        The standard decay falls as a struck sound does. */
    float attackCurve = 0.0f, decayCurve = 0.5f;

    /** Starts at silence and really arrives there again. */
    double gainAt (double seconds) const noexcept
    {
        if (seconds < attack)
            return bend (seconds / attack, attackCurve);
        if (decay <= 0.0f)
            return 1.0;
        return 1.0 - bend (std::min (1.0, (seconds - attack) / decay), decayCurve);
    }

    /** From 0 to 1 as x does. */
    static double bend (double x, double curve) noexcept
    {
        const double k = 10.0 * curve;
        return std::abs (k) < 1.0e-3 ? x : std::expm1 (-k * x) / std::expm1 (-k);
    }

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
    int most = 1;               // slices that can be asked for: a loop with ten hits has no more than ten
};

/** Whole beats in a recording, at least one. */
int beatsIn (int frames, double sampleRate, double bpm) noexcept;

/** Cuts the sample into `count` slices, or as many as it has hits for. Every slice starts where something is played, on
    the beat or off it.
    recorded = frames in the file, without the silence the loader adds.
    cuts = where the producer wants them, from 0 up; empty for the ones found here. */
std::shared_ptr<Loop> makeLoop (std::shared_ptr<const Sample>, int recorded, double bpm, int count = standardSlices, const std::vector<int>& cuts = {});

/** Where projects from before 0.0.8 have their cuts: one for every `section` beats, 0 for every hit. They have to sound the same. */
constexpr double oldSections[] = { 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.0 };
std::vector<int> oldCuts (const Sample&, int recorded, double bpm, double section);

/** The same for projects from 0.0.8, which also cut at hits that hardly stand out. */
std::vector<int> firstCuts (const Sample&, int recorded, double bpm, int count);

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
