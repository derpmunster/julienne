/*
  ==============================================================================
    Julienne - LoopFile.h

    Gets a loop out of an audio file, or out of a saved project, ready to play.
    Runs on the loader thread: decoding, finding the hits and splitting the
    layers all happen here, so the window and the audio never wait for it.
  ==============================================================================
*/
#pragma once

#include "Loop.h"
#include "TempoGuess.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

namespace julienne
{

constexpr double longestSeconds = 60.0;

struct LoopFile
{
    std::shared_ptr<const Sample> sample;       // empty if it didn't work
    juce::String error;                         // and why

    juce::String name, path;
    int recorded = 0;                           // frames in the file; the sample has some silence after them
    TempoGuess tempo;

    /** The sound as it goes into the project: FLAC, exactly what `sample` holds. Empty if it would be too large. */
    juce::MemoryBlock packed;
    float packedScale = 1.0f;                   // FLAC has no room above full scale

    static LoopFile fromDisk (const juce::File&, double songBpm);
    static LoopFile fromProject (const juce::ValueTree&);
    juce::ValueTree toProject() const;

    /** What the file dialog offers and a drop accepts. */
    static juce::String extensions() { return "*.wav;*.aif;*.aiff;*.mp3;*.flac;*.ogg"; }
};

} // namespace julienne
