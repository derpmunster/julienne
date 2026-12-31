/*
  ==============================================================================
    Julienne - OpenDialog.h

    The system's dialogs for choosing a loop, and for the name of a new file.

    On Windows this is not JUCE's. Until JUCE's dialog has come to its very end the
    plugin's window ignores every click and drop, and that end includes Windows
    taking down whatever other programs have added to the dialog. When one of those
    got stuck, so did the window, with the file chosen and nothing loaded. Here the
    file arrives as soon as it is chosen, and nothing ever waits for the rest.

    The dialog belongs to the host's window, so it can't end up behind it either.
  ==============================================================================
*/
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace julienne
{

class OpenDialog
{
public:
    OpenDialog() = default;
    ~OpenDialog() { close(); }

    /** Returns at once. `chosen` is called later on the message thread, and not at all if the dialog is cancelled.
        If a dialog is open already, that one comes to the front. filter: "*.wav;*.mp3" */
    void show (juce::Component& owner, const juce::String& title, const juce::String& filter, std::function<void (const juce::File&)> chosen);

    /** The same for a name to save under. It begins with the one suggested, and asks before another file is replaced.
        kinds: "WAV", "MP3", each with its ending in small letters. The name that arrives has one of them. */
    void showSave (juce::Component& owner, const juce::String& title, const juce::File& suggested, const juce::StringArray& kinds, std::function<void (const juce::File&)> chosen);

    /** Without choosing anything. */
    void close();

private:
   #if JUCE_WINDOWS
    struct State;
    void begin (juce::Component& owner, std::shared_ptr<State>);
    std::shared_ptr<State> state;
   #else
    std::unique_ptr<juce::FileChooser> chooser;
   #endif

    JUCE_DECLARE_NON_COPYABLE (OpenDialog)
};

} // namespace julienne
