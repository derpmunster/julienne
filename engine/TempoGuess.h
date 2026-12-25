/*
  ==============================================================================
    Julienne - TempoGuess.h

    Which tempo does a loop have?  The first of these that answers:

      1. What the file says about itself (ACID or Apple Loops data).
      2. A tempo in its name, such as "break_140bpm.wav".
      3. Its length: a loop is 1, 2, 4, 8 or 16 bars long, so only a few tempos
         are possible. The one whose 1/16 grid fits the hits best wins.

    Wrong by half or double is the usual mistake, and the usual cause is that
    both are right. The window has buttons for that.
  ==============================================================================
*/
#pragma once

#include "HitDetector.h"

#include <string>

namespace julienne
{

struct TempoHints
{
    double fileBpm = 0.0;       // 0 = the file doesn't say
    int fileBeats = 0;
    std::string name;           // file name without its folder
    double songBpm = 120.0;     // settles a tie
};

struct TempoGuess
{
    enum class From { File, Name, Length, Song };     // Song: too short to be a loop, plays at its own speed

    double bpm = 120.0;
    From from = From::Song;
};

TempoGuess guessTempo (int frames, double sampleRate, const std::vector<Hit>&, const TempoHints&);

/** The tempo in a file name; 0 if there is none. */
double tempoInName (const std::string& name);

} // namespace julienne
