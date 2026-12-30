/*
  ==============================================================================
    Tahdistin - Purposes.h

    What a recording is for. A purpose only sets where the amounts start and
    which button comes next; nothing happens to the take by it. Four come with
    Tahdistin, and others can be saved by name. Those and what the window
    remembers lie in one file that the app and every plugin share.
  ==============================================================================
*/
#pragma once

#include "Session.h"

namespace julienne::tahdistin
{

struct Purpose
{
    juce::String name, about;
    std::vector<std::pair<Setting, float>> amounts;
    bool quantizes = true;                          // or it is done once it is clean
    bool exactly = false;                           // at the song's tempo, when that is close
};

/** The four. */
const std::vector<Purpose>& standardPurposes();

class Preferences
{
public:
    /** Without a file nothing outlives this. */
    explicit Preferences (const juce::File&);

    /** The same file for the app and the plugin. */
    static juce::File standardFile();

    std::vector<Purpose> own() const;
    /** Takes the place of another one with this name. False if it can't be written. */
    bool save (const Purpose&);
    void forget (const juce::String& name);

    bool get (const juce::String& what, bool otherwise = false) const { return state.getProperty (what, otherwise); }
    double number (const juce::String& what, double otherwise) const { return state.getProperty (what, otherwise); }
    bool set (const juce::String& what, const juce::var&);

private:
    void read();
    bool write() const;

    juce::File file;
    juce::ValueTree state { "Preferences" };
};

} // namespace julienne::tahdistin
