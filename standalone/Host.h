/*
  ==============================================================================
    Tahdistin - Host.h

    The app without its window: does for the take what FL Studio does for the
    plugin's. It brings the sound card and the latest take together with the
    same session and the same window that the plugin has.
  ==============================================================================
*/
#pragma once

#include "../tahdistin/Window.h"
#include "Keeper.h"
#include "SoundCard.h"

namespace julienne::tahdistin
{

class Host final
{
public:
    /** folder: for the latest take and the settings. */
    Host (std::unique_ptr<juce::AudioIODeviceType>, const juce::File& folder);
    ~Host();

    Session session;
    SoundCard card;

    /** What the window needs from here. */
    HostTools tools();
    /** Opens the latest take. */
    void start();
    /** A file that didn't come through the window, for example dropped on the app's icon. */
    void open (const juce::File&);
    /** Ends a recording and keeps it. Returns why the take can't be kept, or nothing: then the app may close. */
    juce::String finish();

    std::function<void()> onChange;                 // something the window shows

    /** A question with one button for each answer. The tests answer by themselves. */
    std::function<void (const juce::String& title, const juce::String& text, const juce::StringArray& buttons, std::function<void (int)> answer)> ask;

    juce::PropertiesFile& settings() noexcept { return remembered; }

private:
    void changed();
    /** Runs `go` at once, or after asking whether the take that is there may go. */
    void beforeReplacing (std::function<void()> go);
    void showSoundMenu (juce::Component& owner);
    void choose (const SoundCard::Choice&);

    juce::PropertiesFile remembered;
    Keeper keeper;
    std::shared_ptr<const Source> fromLastTime;     // the take that it opened with
    bool wasRecording = false, asking = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Host)
};

} // namespace julienne::tahdistin
