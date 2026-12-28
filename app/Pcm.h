/*
  ==============================================================================
    Julienne - Pcm.h

    Audio files as whole numbers, and the same packed as FLAC for the project.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace julienne
{

/** Decoded sound as whole numbers, the way FLAC stores it. What is analysed, played and saved is the same
    to the last bit, so a project opens with the very slices it was saved with. */
struct Pcm
{
    double sampleRate = 44100.0;
    int channels = 1, frames = 0, bits = 16;
    float scale = 1.0f;
    std::vector<int> data;                  // interleaved
};

/** Everything the reader has, in one or two channels. */
Pcm decode (juce::AudioFormatReader&);

/** The same as sound to play, with some silence after it. 16 bits stay 16 bits. */
AudioData toAudio (const Pcm&, int silentFrames = 0);

/** FLAC, without losing anything. Empty if it would be larger than that. */
juce::MemoryBlock pack (const Pcm&, size_t mostBytes);

/** No frames in it if the data is damaged. */
Pcm unpack (const juce::MemoryBlock& packed, double sampleRate, float scale, juce::int64 mostFrames);

} // namespace julienne
