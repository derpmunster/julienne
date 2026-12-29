/*
  ==============================================================================
    Tahdistin - WindowsSound.h

    Windows' own sound (WASAPI, shared), so other programs can be heard at the
    same time: JUCE's outputs, and an input of our own. Nobody hears what comes
    in while it is recorded, so the input may take its time. Windows keeps up to
    a second for it, and nothing is lost when the computer is busy for a moment.
    JUCE's input has room for about 20 ms.
  ==============================================================================
*/
#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

namespace julienne::tahdistin
{

/** Nothing if this isn't Windows. */
std::unique_ptr<juce::AudioIODeviceType> windowsSound();

} // namespace julienne::tahdistin
