/*
  ==============================================================================
    Julienne - Slices.h

    The two pictures of the loop: the board, where it lies cut into strips, and
    the close-up of the selected strip with its envelope. Both repaint only when
    something moves.
  ==============================================================================
*/
#pragma once

#include "Look.h"
#include "Session.h"

namespace julienne
{

/** What the producer works on: one slice, several, or all of them. One of them is always in the close-up. */
struct Selection
{
    std::vector<int> slices { 0 };          // never empty, in order
    int focus = 0;
    bool all = false;

    bool has (int slice) const { return all || std::binary_search (slices.begin(), slices.end(), slice); }
    Session::Slices target() const { return all ? Session::Slices (Session::allSlices) : Session::Slices (slices); }
};

/** Plays a key for as long as the mouse holds it. */
class HeldNote
{
public:
    explicit HeldNote (Session& s) : session (s) {}
    void play (int key);
    void stop();

private:
    Session& session;
    int note = Instrument::none;
};

/** A stretch of the loop as an image, so that the playheads over it cost next to nothing. */
class WaveImage
{
public:
    /** Draws only if something is different from the last time. The colour comes when it is painted. */
    void prepare (const Loop&, int from, int to, juce::Rectangle<float> area, float pixels);
    /** All of it, or only the part inside `clip`. */
    void paint (juce::Graphics&, juce::Rectangle<float> area, juce::Colour) const;

private:
    juce::Image image;
    std::shared_ptr<const Sample> sample;
    std::vector<std::pair<int, int>> backwards;
    int from = 0, to = 0;
};

class SliceView : public juce::Component
{
public:
    SliceView (Session&, const Look&, const Selection&);

    std::function<void (int slice, bool more)> onSelect;    // more: Shift, so in addition to the others
    std::function<void()> onHint;                           // the help text is another

    void showPlayheads();
    void mouseUp (const juce::MouseEvent&) override;

protected:
    virtual int xOfPlayhead (int frame) const = 0;          // -1 = not in here
    void drawPlayheads (juce::Graphics&, juce::Rectangle<float> area) const;
    void hint (const juce::String&);
    void addCutAt (int frame, int reach);

    Session& session;
    const Look& look;
    const Selection& selection;
    HeldNote note;

private:
    std::array<int, Instrument::slots> heads {};            // where each playhead was drawn, -1 = nowhere
};

/** The whole loop. Here its cuts are moved, added and removed. */
class Board final : public SliceView,
                    private juce::Timer
{
public:
    Board (Session&, const Look&, const Selection&);

    /** Where a slice lies, in this component. */
    juce::Range<float> stripOf (int slice) const;

    /** Lets the strips come apart, right after the knife. Only a picture: the mouse finds them where they will be. */
    void part();
    bool isParting() const { return isTimerRunning(); }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    int xOfPlayhead (int frame) const override { return (int) xOf (frame); }
    float xOf (double frame) const;
    int frameAt (float x) const;
    int cutAt (float x) const;                              // the slice that starts there, or -1
    int sliceAt (float x) const;
    juce::Rectangle<float> strips() const { return getLocalBounds().toFloat().reduced (6.0f, 0.0f).withTrimmedTop (22.0f).withTrimmedBottom (6.0f); }
    void point (int cut);
    void timerCallback() override;
    float openness() const;

    double parted = 0.0;                                    // when
    WaveImage wave;
    int pointed = -1, dragged = -1;                         // cuts
};

/** One slice, large, between its neighbours. Its attack and decay are handles, and the line between them bends. */
class CloseUp final : public SliceView
{
public:
    CloseUp (Session&, const Look&, const Selection&);

    juce::Rectangle<float> middle() const;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    enum class Grip { none, attack, attackCurve, decay, decayCurve };
    /** Where a grip is, for the tests and for drawing. Curves have one only while there is something to bend. */
    std::optional<juce::Point<float>> placeOf (Grip) const;

private:
    int xOfPlayhead (int frame) const override;
    juce::Rectangle<float> envelopeArea() const { return middle().reduced (10.0f, 16.0f); }
    juce::Rectangle<float> side (int which) const;
    const Slice* slice (const Loop*, int offset = 0) const;
    Shape shape() const { return session.shapeOf (selection.all ? Session::allSlices : selection.focus); }
    double seconds() const;                                 // the slice at the loop's own tempo
    Grip gripAt (juce::Point<float>) const;
    void point (Grip);
    void change (Grip, juce::Point<float>);

    std::array<WaveImage, 3> waves;
    Grip pointed = Grip::none, dragged = Grip::none;
    juce::Point<float> offset;                              // from the mouse to the middle of the handle
    double along = 0.5;                                     // where on the line it was grabbed, 0..1
};

/** "C5" for 60, as FL writes it. */
juce::String keyName (int key);

} // namespace julienne
