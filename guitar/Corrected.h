/*
  ==============================================================================
    Julienne - Corrected.h

    The take with its strums moved and leveled, as strongly as wanted.

    Nothing is stretched. The result is the recording itself, played on from
    another place now and then: a little further back to make a gap longer,
    further on to make it shorter. Where that happens is chosen by how much of it
    would be heard: best where the ringing matches itself, or right before an
    attack that hides it.

    Only the extreme setting is different. It moves strums so far that the time
    between them is stretched, see Bridge.h. The attacks still come from the
    recording. Up to 0.6.0 Julienne's own stretcher did that, as it does for
    slices, and projects from then still use it.
  ==============================================================================
*/
#pragma once

#include "Bridge.h"
#include "Correction.h"

#include "../engine/SliceVoice.h"

#include <memory>

namespace julienne::guitar
{

/** From here on the result plays another part of the recording. */
struct Join
{
    long at = 0;                    // sample of the result where the crossfade begins
    long fade = 0;                  // samples
    long shift = 0;                 // from here on, sample n of the result is sample n + shift of the recording
    float low = 0.0f, high = 0.0f;  // how alike the two sides are below and above splitHz. 1 = the same, 0 = not at all, below 0 = they cancel
};

/** From here on the result has another loudness. */
struct Level
{
    long at = 0;                    // sample of the result where it begins to change
    float gain = 1.0f;
};

/** Everything that makes the result, apart from the recording. */
struct Plan
{
    long frames = 0;
    std::vector<Join> joins;        // in time order, and no crossfade reaches into the next one
    std::vector<Level> levels;
    std::vector<long> strums;       // for every move, the sample of the result where its strum begins
    float loudest = 0.0f;           // no sample gets louder than this. 0 = as it comes, up to 0.6.0
};

/** Listens to the recording once. After that a plan for other strengths takes next to no time. */
class Splicer
{
public:
    Splicer (const AudioData&, const Correction&, Rules = Rules::now);

    /** timing and loudness go from 0, as played, to 1, corrected. */
    Plan plan (double timing, double loudness) const;

private:
    /** The recording in little: every step-th sample, in a low and a high part. */
    struct Small
    {
        int step = 1;
        std::vector<float> low, high;
        std::vector<double> lowPower, highPower, topPower;      // sums of everything before this place
        std::vector<int> attacks;                               // how many places with an attack come before this one
        double usual = 0.0;                                     // power of the take where it sounds
    };

    /** A place where a piece could go on from elsewhere in itself. */
    struct Choice
    {
        long at = 0, back = 0, fade = 0;    // samples of the recording. back below 0 skips forward
        double heard = 0.0;                 // how much of it one would hear, 0 = nothing
    };

    /** From one strum to the next. */
    struct Piece
    {
        long from = 0, end = 0;             // samples of the recording
        double masked = 1.0;                // how much of a cut right before its end is still heard behind the next attack
        std::vector<Choice> choices;
    };

    Small shrink() const;
    double heard (long at, long back, long fade) const;
    void findChoices (Piece&, double longer) const;

    const AudioData& audio;                 // has to outlive this
    Correction correction;
    float loudest = 0.0f;
    Small small;
    std::vector<Piece> pieces;
    std::vector<int> strumOf;               // for every piece, the move whose strum it begins with. -1 = none
};

/** The sound of a plan. */
AudioData render (const AudioData&, const Plan&);

/** The extreme setting: every strum on the grid and evenly loud. */
class Stretcher
{
public:
    Stretcher (const AudioData&, const Correction&, Rules = Rules::now);       // the recording has to outlive this

    /** timing and loudness go from 0, as played, to 1, exactly on the grid and even. */
    AudioData render (double timing, double loudness) const;

private:
    AudioData asBefore (const std::vector<Anchor>&, long frames) const;

    const AudioData& audio;
    Correction correction;
    float loudest = 0.0f;
    std::unique_ptr<const Sample> sample;       // only up to 0.6.0: the recording prepared as Julienne does with a loop
};

/** All of it at once. Both at 0 give the recording back. */
AudioData corrected (const AudioData&, const Correction&, double timing, double loudness, bool extreme = false, Rules = Rules::now);

} // namespace julienne::guitar
