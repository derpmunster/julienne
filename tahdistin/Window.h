/*
  ==============================================================================
    Tahdistin - Window.h

    The whole window: the clear block with the leads, the take, the take on
    paper, what is done to a selection, and below it the four groups Rate,
    Pacing, Cleaning and Song. A line at the bottom explains whatever the mouse
    is on. It repaints only when something moves.
  ==============================================================================
*/
#pragma once

#include "../ui/OpenDialog.h"
#include "Trace.h"

namespace julienne::tahdistin
{

/** What only some hosts can do. Empty functions hide the control. */
struct HostTools
{
    std::function<bool (const juce::File&)> toPlaylist;
    std::function<void (Setting, juce::Component&)> menu;   // the host's own right-click entries

    // The app's: it has a sound card instead of a mixer slot, and no song.
    std::function<juce::String (bool toRecord)> openSound;  // called before recording or listening. Returns why it can't, or nothing
    std::function<void (juce::Component& button)> chooseSound;
    std::function<juce::String (bool on)> watchInput;       // keeps the input open to show how loud it is. Returns why it can't, or nothing
    std::function<bool()> watchesInput;                     // it is open right now
    std::function<void (double bpm)> songTempo;             // was typed. 0 = none
    std::function<void (std::function<void()> go)> beforeReplacing;     // calls it at once, or after asking about the take that is there
    bool isApp() const noexcept { return openSound != nullptr; }
};

class ArrowButton final : public juce::Button
{
public:
    explicit ArrowButton (bool forwards);
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    bool forwards;
};

class Window final : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     private juce::Timer
{
public:
    Window (Session&, HostTools);
    ~Window() override;

    void refresh();                                         // call when the session says that something changed
    void showPlaying();                                     // a timer calls it
    std::function<void (Setting)> onSetting;                // changed here, by hand
    juce::String message() const;                           // the line at the bottom
    Trace& paper() noexcept { return trace; }
    /** The plugin gets only the keys that are pressed on the paper, the app all of them. */
    bool key (const juce::KeyPress&);

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { setDropping (true); }
    void fileDragExit (const juce::StringArray&) override { setDropping (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

    static constexpr int width = 980, height = 612;

private:
    void timerCallback() override { showPlaying(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void explain (juce::Component* under);
    void setDropping (bool);
    void choose();
    void playOrStop();
    void cutOut();
    void trimEnds();
    void pressRecord();
    void replaceTake (std::function<void()>);
    void send();
    void pressLevel();
    void followLevel();
    juce::String levelMessage() const;
    void showSelection();
    juce::Rectangle<int> hintLine() const { return { 34, height - 42, width - 68, 24 }; }

    Session& session;
    HostTools host;
    CaseLook look;

    juce::TextButton load { "Load" }, record { "Record" }, toPlaylist { "Send to Playlist" };
    ArrowButton undo { false }, redo { true };
    Trace trace;
    juce::TextButton play { "Play" }, click { "Click" }, compare { "As recorded" };
    juce::TextButton remove { "Delete" }, silence { "Silence" }, fadeIn { "Fade in" }, fadeOut { "Fade out" }, keep { "Keep only this" }, noiseHere { "Use as noise" }, trim { "Trim ends" };

    juce::Label bpm;
    std::array<juce::TextButton, 6> counts;
    juce::TextButton detect { "Detect" }, fit, earlier { "< Bar" }, later { "Bar >" };
    Field inBar;

    juce::TextButton on { "Quantize" }, extreme { "Extreme" };
    Field timing, loudness, noise, clicks, peaks, startBar;
    juce::TextButton withSong { "Play with song" }, sound { "Sound card" }, level { "Level" };
    Field songTempo;

    OpenDialog dialog;
    juce::String hint, sent;
    juce::Component* answers = nullptr;             // the button that was just pressed, while the mouse is still on it
    double songBpm = 0.0;
    float shownLevel = 0.0f;
    float loudest = 0.0f;                                   // of the last seconds, only followed in the app
    juce::uint32 loudestAt = 0, levelSince = 0;
    juce::String shownAdvice;
    bool dropping = false, dragsOut = false, played = false;
};

} // namespace julienne::tahdistin
