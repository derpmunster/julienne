/*
  ==============================================================================
    Tahdistin - PhoneFile.h

    Recordings as phones make them (.m4a). JUCE can't read them, but Windows
    can: Media Foundation has the decoder, so none has to come with Tahdistin. It writes MP3s too.
  ==============================================================================
*/
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace julienne::tahdistin
{

/** What a dialog lists besides LoopFile::extensions(), such as ";*.m4a". Empty where there is no decoder. */
juce::String phoneExtensions();

/** The whole sound, decoded. nullptr if it can't be read, and then `problem` may say why. What is longer than mostSeconds
    is read only until just after that. Any thread that isn't the message thread, because it takes a while. */
std::unique_ptr<juce::AudioFormatReader> readPhoneFile (const juce::File&, double mostSeconds, juce::String& problem);

/** Windows has the encoder as well. */
bool canWriteMp3();
/** 256 kbit/s, or the best that there is below it. Empty when it worked. Otherwise what didn't, for whoever has to find out,
    and then no file is left behind. */
juce::String writeMp3 (const juce::File& wav, const juce::File& mp3);

} // namespace julienne::tahdistin
