/*
  ==============================================================================
    Tahdistin - Trace.h

    The take as an ECG. The squares of the paper are the beats of the corrected
    take, so one can see whether the strums are on them. What is selected with
    the mouse can be cut.
  ==============================================================================
*/
#pragma once

#include "Case.h"
#include "Session.h"

namespace julienne::tahdistin
{

class Trace final : public juce::Component
{
public:
    Trace (Session&, const CaseLook&);

    void refresh();                             // something about the take has changed
    void showPlaying();                         // often: the playhead, and what is being recorded

    Selection selection() const noexcept { return selected; }
    void select (Selection);
    void setCursor (double seconds) { place = seconds; repaint(); }
    double cursor() const noexcept { return place; }        // seconds: where listening begins

    /** Seconds of what is heard to pixels and back. */
    float xOf (double seconds) const { return (float) ((seconds - left) / perPixel); }
    double timeAt (float x) const { return left + x * perPixel; }
    void zoom (double factor, float aroundX);
    void showAll();
    /** From there on, so many seconds. */
    void show (double from, double seconds);
    bool showsAll() const noexcept { return wide; }
    double seconds() const { return getWidth() * perPixel; }        // that are in view

    std::function<void()> onSelect;
    std::function<void (int)> onTake;           // one of several takes was clicked, on the strip above the trace
    /** Which of them is looked at. */
    void setTake (int which) { if (take != which) { take = which; repaint(); } }
    std::function<void()> onClick;              // of the empty paper
    std::function<void (double)> onPlace;       // clicked somewhere: listen from there
    std::function<bool (const juce::KeyPress&)> onKey;

    void paint (juce::Graphics&) override;
    void resized() override { keepInside(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseMagnify (const juce::MouseEvent&, float) override;
    void mouseMove (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int ruler = 24, overview = 36, beside = 160, strip = 22;       // to the right of the overview there is room for buttons

private:
    juce::Rectangle<int> paperArea() const { return getLocalBounds().withTrimmedBottom (overview).withTrimmedTop (ruler); }
    juce::Rectangle<int> overviewArea() const { return getLocalBounds().removeFromBottom (overview).withTrimmedRight (beside); }
    /** Which end of the selection is there to be dragged: -1, 1, or 0 for none. */
    int handleAt (juce::Point<float>) const;
    /** Whose name on the strip is there, -1 = none. */
    int takeAt (juce::Point<float>) const;
    void drawTakes (juce::Graphics&) const;

    /** Something that was changed there, with its name on the paper if there is room for it. */
    struct Mark
    {
        Change change;
        float from = 0.0f, to = 0.0f;           // pixels
        juce::String name;
        juce::Rectangle<float> label;           // empty if there is no room
    };
    std::vector<Mark> marks() const;
    void drawMarks (juce::Graphics&, bool labels) const;
    juce::String aboutMark (const Mark&) const;
    void setHelp (const juce::String& ofMark);
    double lengthSeconds() const;               // of everything there is to see, from 0
    void keepInside();
    int snapped (float x, bool freely) const;   // frame of the take
    void drawPaper (juce::Graphics&, juce::Rectangle<int>) const;
    void drawTrace (juce::Graphics&, juce::Rectangle<int>, double from, double secondsPerPixel) const;
    void drawEmpty (juce::Graphics&) const;
    void drawRecording (juce::Graphics&) const;

    Session& session;
    const CaseLook& look;
    Selection selected;
    double left = 0.0, perPixel = 0.05, place = 0.0;
    bool wide = true;                           // everything is in view, and stays so
    float loudest = 1.0f;
    std::shared_ptr<const Source> source;
    double playhead = -1.0;
    std::vector<float> levels;                  // of the input while recording, 30 a second

    enum class Drag { none, select, overview, empty } drag = Drag::none;
    int anchor = 0, take = -1;
    juce::String help;                          // without anything special under the mouse
    bool moved = false;
};

} // namespace julienne::tahdistin
