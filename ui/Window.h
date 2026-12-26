/*
  ==============================================================================
    Julienne - Window.h

    The whole window: the loop's own controls on top, the loop with its cuts, the
    selected slice large, what is done to it, the keys, and a line that explains
    whatever the mouse is on. It repaints only when something moves.
  ==============================================================================
*/
#pragma once

#include "OpenDialog.h"
#include "Slices.h"

namespace julienne
{

/** What only some hosts can do. Empty functions hide the control. */
struct HostTools
{
    std::function<void()> dump;                             // writes the pattern to the Piano roll
    std::function<bool()> dumpsByItself;                    // after the first drop on a new channel
    std::function<void (bool)> setDumpsByItself;
    std::function<void (juce::Component&)> punchMenu, tailsMenu;    // the host's own right-click entries
};

/** The keys with a slice on them, and the one that plays the whole loop. */
class KeyStrip final : public juce::Component
{
public:
    KeyStrip (Session&, const Look&, const Selection&);

    void showPlaying();
    std::function<void (int slice, bool more)> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int keyCount() const;                                   // with the whole-loop key
    int lastDrawn() const;                                  // the piano goes on for a while after the last slice
    juce::Rectangle<int> areaOf (int index) const;
    int indexAt (juce::Point<int>) const;
    void press (int index, bool more = false);

    Session& session;
    const Look& look;
    const Selection& selection;
    HeldNote note;
    std::array<bool, mostSlices + 1> lit {};
    int pressed = -1;
};

/** How thick the slices are cut, shown as what comes out. */
class Thickness final : public juce::Component
{
public:
    Thickness (Session&, const Look&);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> areaOf (int index) const;
    int indexAt (juce::Point<int>) const;

    Session& session;
    const Look& look;
    int pointed = -1;
};

/** How long the sound between the hits rings in a slower song. */
class TailChoice final : public juce::Component
{
public:
    TailChoice (Session&, const Look&);

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> areaOf (int index) const;
    int indexAt (juce::Point<int>) const;

    Session& session;
    const Look& look;
    int pointed = -1;
};

/** Before there is a loop: the one thing to do. */
class DropZone final : public juce::Component
{
public:
    DropZone (Session&, const Look&);
    std::function<void()> onClick;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    Session& session;
    const Look& look;
};

/** An arrow back, or forth. */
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
    void showPlaying();                                     // playheads and lit keys; a timer calls it
    void select (int slice, bool more = false);             // more: in addition to the others, or no longer
    void selectAll (bool);
    const Selection& selected() const noexcept { return selection; }
    const juce::String& explanation() const noexcept { return hint; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { setDropping (true); }
    void fileDragExit (const juce::StringArray&) override { setDropping (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

    static constexpr int width = 960, height = 560;

private:
    void timerCallback() override { showPlaying(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void explain (juce::Component* under);
    void setDropping (bool);
    void choose();
    void showShape();
    void follow (const Loop&);
    juce::Rectangle<int> hintLine() const { return getLocalBounds().removeFromBottom (26); }

    Session& session;
    HostTools host;
    Look look;
    Selection selection;                                    // what attack, decay and reverse work on

    juce::TextButton load { "Load" }, half { juce::String::fromUTF8 ("\xc2\xbd") }, twice { juce::String::fromUTF8 ("\xc3\x97" "2") },
                     dump { "Send to Piano roll" }, byItself { "Auto" }, all { "All" }, reverse { "Reverse" };
    ArrowButton undo { false }, redo { true };
    Field bpm, punch, attack, attackCurve, decay, decayCurve;
    Thickness thickness;
    TailChoice tails;
    Tails shownTails = Tails::soft;
    Board board;
    CloseUp closeUp;
    DropZone dropZone;
    KeyStrip keys;
    juce::Rectangle<int> fileArea, tempoName, shapeName;

    OpenDialog dialog;
    std::shared_ptr<const Sample> shown;
    std::vector<int> cuts;                                  // as they were at the last refresh
    juce::String hint;
    double songBpm = 0.0, section = 0.0;
    bool dropping = false;
};

} // namespace julienne
