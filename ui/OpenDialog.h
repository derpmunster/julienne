/*
  ==============================================================================
    Julienne - OpenDialog.h

    The system's dialog for choosing a loop.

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

    /** Without choosing anything. */
    void close();

private:
   #if JUCE_WINDOWS
    struct State;
    std::shared_ptr<State> state;
   #else
    std::unique_ptr<juce::FileChooser> chooser;
   #endif

    JUCE_DECLARE_NON_COPYABLE (OpenDialog)
};

} // namespace julienne
