/*
  ==============================================================================
    Julienne - Window.h

    The whole window: controls on top, the loop with its cuts in the middle, the
    keys that play them below. It repaints only when something moves.
  ==============================================================================
*/
#pragma once

#include "Look.h"
#include "Session.h"

namespace julienne
{

/** What only some hosts can do. Empty functions hide the control. */
struct HostTools
{
    std::function<void()> dump;                             // writes the pattern to the Piano roll
    std::function<bool()> dumpsByItself;                    // after the first drop on a new channel
    std::function<void (bool)> setDumpsByItself;
    std::function<void (juce::Component&)> punchMenu;       // the host's own right-click entries
};

/** The loop: waveform, cuts, envelopes, playheads. Click a slice to hear it and to work on it. */
class WaveView final : public juce::Component
{
public:
    WaveView (Session&, const Look&);

    void refresh();             // another loop or other cuts
    void showPlayheads();
    void setDropping (bool);
    void select (int slice);    // or Session::allSlices
    std::function<void (int slice)> onSelect;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    float xOf (double frame) const noexcept;
    juce::Rectangle<int> waveArea() const { return getLocalBounds().withTrimmedTop (22); }
    void drawWave (const Loop&);
    void drawEnvelope (juce::Graphics&, const Loop&, const Slice&) const;

    Session& session;
    const Look& look;
    juce::Image wave;
    std::shared_ptr<const Sample> drawn;                    // what the image shows
    std::vector<std::pair<int, int>> drawnBackwards;
    int drawnLength = 0, selected = Session::allSlices;
    std::array<int, Instrument::slots> heads {};            // where each playhead was drawn, -1 = nowhere
    int note = Instrument::none;
    bool dropping = false;
};

/** The keys with a slice on them, and the one that plays the whole loop. */
class KeyStrip final : public juce::Component
{
public:
    KeyStrip (Session&, const Look&);

    void showPlaying();
    void select (int slice);    // or Session::allSlices
    std::function<void (int slice)> onSelect;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int keyCount() const;                                   // with the whole-loop key
    int lastDrawn() const;                                  // the piano goes on for a while after the last slice
    juce::Rectangle<int> areaOf (int index) const;
    int indexAt (juce::Point<int>) const;
    void press (int index);

    Session& session;
    const Look& look;
    std::array<bool, mostSlices + 1> lit {};
    int note = Instrument::none, pressed = -1, selected = Session::allSlices;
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
    void select (int slice);                                // or Session::allSlices

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { view.setDropping (true); }
    void fileDragExit (const juce::StringArray&) override { view.setDropping (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

    static constexpr int width = 900, height = 452;

private:
    void timerCallback() override { showPlaying(); }
    void mouseDown (const juce::MouseEvent&) override;
    void choose();
    void showShape();

    Session& session;
    HostTools host;
    Look look;

    juce::TextButton load { "Load" }, half { juce::String::fromUTF8 ("\xc2\xbd") }, twice { juce::String::fromUTF8 ("\xc3\x97" "2") },
                     dump { "Dump to Piano roll" }, byItself { "Auto-dump" }, reverse { "Reverse" };
    juce::Slider bpm, punch, slices, attack, attackCurve, decay, decayCurve;
    juce::Rectangle<int> shapeName;
    int selected = Session::allSlices;                      // what attack, decay and reverse work on
    WaveView view;
    KeyStrip keys;
    std::unique_ptr<juce::FileChooser> chooser;
    double songBpm = 0.0;
};

/** "C5" for 60, as FL writes it. */
juce::String keyName (int key);

} // namespace julienne
