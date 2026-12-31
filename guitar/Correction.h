/*
  ==============================================================================
    Julienne - Correction.h

    Which strums of a take stray from what the player keeps doing, in time or in
    loudness, and where they belong.

    The player's own pattern is the goal, not a strict grid: a strum that always
    comes a little late stays late. What has no clear place, such as a fill, a
    muted stroke or a scratch, goes along with the strums around it.

    The extreme setting is for when that isn't tight enough. There the strict grid
    is the goal: every strum goes onto it, and all strums of a place get equally
    loud.

    The take is analyzed once. How strongly it is corrected is decided
    afterwards, when the result is used.
  ==============================================================================
*/
#pragma once

#include "Beats.h"

namespace julienne::guitar
{

/** A place in the bar that the player keeps coming back to. */
struct Place
{
    double beat = 0.0;          // where it is written: beats from the start of the bar
    double late = 0.0;          // seconds, how much later than that the player usually is. Early is below 0
    double level = 0.0;         // dB, how loud the player usually is there
    int strums = 0;             // how many of them say so
};

struct Move
{
    double from = 0.0;          // seconds: where the strum begins in the recording
    double to = 0.0;            // and where it belongs, at 100%
    double gain = 0.0;          // dB, what brings it to its usual loudness, at 100%
    int place = -1;             // in Correction::places. -1 = it has no clear place and follows the others

    double grid = 0.0;          // seconds and dB, the same for the extreme setting
    double gridGain = 0.0;

    double at (double timing) const noexcept { return from + timing * (to - from); }
    double onGrid (double timing) const noexcept { return from + timing * (grid - from); }
};

struct Correction
{
    double bpm = 0.0;               // of the corrected take. It is steady
    double firstBar = 0.0;          // seconds: a bar of the corrected take begins here, and all others whole bars away
    double beatsInBar = 4.0;
    std::vector<Place> places;
    std::vector<Move> moves;        // one for every strum, in time order. Empty when there is nothing to count
    bool clear = false;             // the strums keep to this count. Otherwise only a person can say that it is right
    bool loudness = false;          // false: the bars are too different to tell what is too loud, so every gain is 0. gridGain is always there
};

/** Projects keep the sound that they were finished with. So whoever opens an old one asks for the rules of its time. */
enum class Rules
{
    upTo031,        // no answer to a count that the strums don't keep to, and on the grid the nearest place wins
    upTo060,        // loose sixteenths were often taken for sixths of a beat, and a strum whose place on the grid was taken had none
    now
};

/** songBpm = the tempo that the take has to fit, 0 for its own. Whether to trust a reading that isn't sure is up to
    whoever asks; a click on it is a yes. So there is an answer to every count, also to one that the strums don't keep to:
    then they stay where they are between the beats, and only the tempo gets even.
    grid = how many strict places a beat has, 2, 3 or 4; 0 = whatever this player uses. */
Correction findCorrection (const AudioData&, const std::vector<Strum>&, const Reading&, double songBpm = 0.0, Rules = Rules::now, int grid = 0);

/** The strums in there keep the timing and the loudness that they were played with, among themselves. As a whole they go along
    with the first of them, so that what comes after still fits. Seconds. */
void leaveAsPlayed (Correction&, const std::vector<std::pair<double, double>>&);

} // namespace julienne::guitar
