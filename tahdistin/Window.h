/*
  ==============================================================================
    Tahdistin - Window.h

    The whole window. Above: the leads, whose take this is, loading, recording
    and undo. Then a line that answers what was done last, the take on paper,
    and what one listens with. Below: four large buttons in the order of the
    work, Clean, Find the beat, Quantize and Save, and one panel that belongs to
    the one pressed last. Before any of them it asks what the recording is for.

    Exactly one thing is filled with blue: what to do next. The last line
    explains whatever the mouse rests on. It repaints only when something moves.
  ==============================================================================
*/
#pragma once

#include "../ui/OpenDialog.h"
#include "Purposes.h"
#include "Trace.h"

namespace julienne::tahdistin
{

/** What only some hosts can do. Empty functions hide the control. */
struct HostTools
{
    std::function<bool (const juce::File&)> toPlaylist;
    std::function<void (Setting, juce::Component&)> menu;   // the host's own right-click entries
    juce::File preferences;                                 // empty: nothing is remembered

    // The app's: it has a sound card instead of a mixer slot, and no song.
    std::function<juce::String (bool toRecord)> openSound;  // called before recording or listening. Returns why it can't, or nothing
    std::function<void (juce::Component& button)> chooseSound;
    std::function<juce::String (bool on)> watchInput;       // keeps the input open to show how loud it is. Returns why it can't, or nothing
    std::function<bool()> watchesInput;                     // it is open right now
    std::function<void (double bpm)> songTempo;             // was typed. 0 = none
    std::function<void (std::function<void()> go)> beforeReplacing;     // calls it at once, or after asking about the take that is there
    bool isApp() const noexcept { return openSound != nullptr; }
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
    /** Asks for the name of a purpose that is made of the amounts as they are now. */
    void nameOwn();
    /** What Save As does once the name is chosen. Save goes on with that file. */
    void saveAsFile (const juce::File&);
    juce::String message() const;                           // the line above the paper: what came of it, and what is next
    juce::String explanation() const;                       // the line at the bottom: what is under the mouse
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

    static constexpr int width = 1100, height = 764;
    /** Smaller, when it would not be seen whole there. Before it goes on the desktop, and only where nobody else scales it. */
    void fitInto (juce::Rectangle<float> area);
    float getDesktopScaleFactor() const override;

private:
    /** Whose amounts the panel shows. */
    enum class Panel { purposes, clean, find, quantize, save, takes };
    /** What was done last. The line above the paper tells what came of it, until something else is done. */
    enum class Event { nothing, words, selected, loading, recorded, purpose, cleaned, uncleaned, trimmed, found, picked, tempo, quantized, unquantized, same, deleted, saved, takes, take };
    /** What to do next. */
    enum class Next { nothing, purpose, same, keep, clean, find, count, quantize, save };

    void timerCallback() override { showPlaying(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    juce::TextButton& button (juce::TextButton&, const char* id, const juce::String& help, std::function<void()>);
    void field (Field&, const char* id, const char* name, double from, double to, const juce::String& help);
    void amount (Field&, Setting, const char* id, const char* name, const juce::String& help);
    void explain (juce::Component* under);
    void setDropping (bool);
    void choose();
    bool startListening (double from, double to = 0.0);
    void playOrStop();
    void cutOut();
    void trimEnds();
    void lookForTakes();
    /** To listen to it, or instead of the one that is kept. */
    void chooseTake (int);
    void keepTake();
    juce::String aboutTake() const;
    void pressRecord();
    void replaceTake (std::function<void()>);
    void save();
    juce::String write (const juce::File&);
    juce::File target() const;
    bool saveTo (const juce::File&, const juce::String& text);
    void pressLevel();
    void followLevel();
    void pressClean();
    void findBeat();
    void pressQuantize();
    void pickCount (int);
    void moveBar (int);
    void tap();
    void takeTaps();
    void typeTempo (const juce::String&);
    void showBars();
    /** What is being typed counts as soon as anything else is pressed. */
    void takeTyped();
    void choosePurpose (const Purpose&);
    void showOwn();
    void saveOwn (const juce::String& name);
    void turn (Field&, Setting);
    void toggle (Setting, bool on);
    void reported (Setting);
    void chooseName();
    void chooseKind (bool asMp3);
    void travel (bool back);

    void open (Panel);
    void tell (Event e, const juce::String& what = {}, bool isBad = false);
    Next next() const;
    const Purpose* purposeNamed (const juce::String&, std::vector<Purpose>& own) const;
    bool isIdle() const;                                    // there is a take, and nobody records
    bool isCounted() const;                                 // it has a count, perhaps only a suggested one
    bool isSaved() const;                                   // as it is now
    bool isBusyCounting() const;
    juce::String nameOf (int reading) const;
    juce::String levelMessage() const;
    juce::String answer() const;
    juce::String standing() const;                          // how the take is doing, when nothing was done just now
    juce::String habitName() const;
    bool isBad() const;
    void layOut();
    void showPanel();
    void paintPanel (juce::Graphics&);
    void repaintLines();
    bool detailed() const noexcept { return details[(size_t) panel]; }

    static juce::Rectangle<int> answerLine() { return { 20, 92, 1060, 44 }; }
    static juce::Rectangle<int> hintLine() { return { 26, 728, 660, 22 }; }
    static juce::Rectangle<int> panelArea() { return { 20, 544, 1060, 172 }; }
    static juce::Rectangle<int> leads() { return { 0, 14, 152, 52 }; }

    Session& session;
    HostTools host;
    Preferences preferences;
    CaseLook look;

    juce::TextButton load { "Load" }, record { "Record" }, cancel { "Cancel" }, undo { "Undo" }, redo;
    Trace trace;
    juce::TextButton closer { "+" }, wider, everything { "All" };
    juce::TextButton play, metronome { "Metronome" }, before { "Before" }, after { "After" }, trim { "Trim ends" }, findTakes { "Find takes" }, purposeChip;

    struct Backing final : juce::Component { void paint (juce::Graphics&) override; } selectionBar;
    juce::TextButton remove { "Delete" }, silence { "Silence" }, fadeIn { "Fade in" }, fadeOut { "Fade out" }, keep { "Keep only this" }, noiseHere { "This is only noise" }, leave { "Leave as played" };

    // The four, and what stands below each
    juce::TextButton clean { "Clean" }, find { "Find the beat" }, quantize { "Quantize" }, send { "Save" }, saveAs { "Save As" };
    juce::TextButton cleanMore, quantizeMore, sendMore, tapButton { "Tap" };
    juce::Label bpm;

    // The panel
    juce::TextButton detailsButton;
    std::array<juce::TextButton, 4> purposes;
    juce::TextButton same, own;
    juce::Label ownName;
    Field noise, clicks, peaks;
    juce::TextButton ends { "Cut the empty ends" }, fromRecording { "The recording" }, fromSelection { "Selection" };
    std::array<juce::TextButton, 6> counts;
    Field inBar, songTempo;
    juce::TextButton earlier, later, exactly { "Match it exactly" };
    juce::TextButton feel { "My usual feel" }, grid { "The grid" };
    Field timing, loudness;
    std::array<juce::TextButton, 4> gridSteps;
    juce::TextButton wav { "WAV" }, mp3 { "MP3" }, showFile { "Show the file" }, withSongInstead { "Play with song instead" };

    std::array<juce::TextButton, 40> takeButtons;           // the paper has all of them
    juce::TextButton keepOne, keepAtOnce { "Keep the best at once" };
    Field pause;

    // The last line
    juce::TextButton sound { "Sound card" }, level { "Check my input" }, withSong { "Play with song" };
    Field startBar;

    OpenDialog dialog;
    Panel panel = Panel::purposes;
    std::array<bool, 6> details {};
    Purpose purpose;                                        // without a name: none was chosen
    Event event = Event::nothing;
    juce::String said;
    bool bad = false;
    juce::String hint, shownAdvice;
    double cutSeconds = 0.0;                                // by the last Delete
    std::shared_ptr<const Source> source;                   // the take that the window knows about
    juce::File file;                                        // that was written last
    struct Written { juce::File file; int edition; };
    std::vector<Written> writes;                            // all of this take that were
    std::shared_ptr<const Outcome> zoomedFor;
    int take = -1;                                          // the one that is looked at
    const FoundTakes* takesSeen = nullptr;                  // only to notice new ones
    float fit = 1.0f;
    juce::uint32 pressedAt = 0;
    const juce::Component* pressed = nullptr;
    int savedEdition = -1;
    std::vector<double> taps;                               // ms
    Field* turning = nullptr;                               // the amount whose turn isn't over
    juce::uint32 turnedAt = 0;
    double songBpm = 0.0;
    float shownLevel = 0.0f;
    float loudest = 0.0f;                                   // of the last seconds
    juce::uint32 loudestAt = 0, levelSince = 0;
    bool dropping = false, dragsOut = false, played = false, quantizeWhenCounted = false, keepsAtOnce = false, keepWhenFound = false, isMp3 = false, recorded = false, listened = false;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Window)
};

} // namespace julienne::tahdistin
