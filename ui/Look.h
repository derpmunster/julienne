/*
  ==============================================================================
    Julienne - Look.h

    Colours, type and the flat controls: fields you drag, scroll or type in,
    and buttons. No knobs and no pictures.
  ==============================================================================
*/
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace julienne
{

// Slate, warm off-white, and carrot: only for cuts, the selected slice and Send to Piano roll.
namespace colours
{
    const juce::Colour ground   { 0xff15171a };
    const juce::Colour panel    { 0xff1f2225 };
    const juce::Colour field    { 0xff2c3034 };
    const juce::Colour line     { 0xff565b62 };
    const juce::Colour text     { 0xfff8f2e6 };
    const juce::Colour quiet    { 0xffbfb9ae };
    const juce::Colour carrot   { 0xffff8a35 };
    const juce::Colour face     { 0xffffc08a };         // where it was just cut
    const juce::Colour plate    { 0xff33261d };         // under the large slice
    const juce::Colour wave     { 0xffe9e0cf };
    const juce::Colour ivory    { 0xffece3d2 };
}

/** Five even strips, and one cut at a knife's angle across them. */
juce::Path nameMark (juce::Rectangle<float> area);

/** A number. Click and type, or drag. Double-click brings its standard value back. Whatever a drag does is one step to undo. */
class Field final : public juce::Slider
{
public:
    std::function<void (bool)> onHold;
    bool dragsWholeNumbers = false;             // while others can still be typed
    double snapValue (double v, DragMode mode) override { return dragsWholeNumbers && mode != notDragging ? std::round (v) : v; }

private:
    void startedDragging() override { if (onHold) onHold (true); }
    void stoppedDragging() override { if (onHold) onHold (false); }
};

class Look : public juce::LookAndFeel_V4
{
public:
    Look();

    juce::Font font (float height, bool strong = false) const;

    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (15.0f, true); }
    juce::Font getPopupMenuFont() override { return font (15.0f); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

protected:
    Look (juce::Typeface::Ptr regular, juce::Typeface::Ptr strong);     // the same controls with another type

private:
    juce::Typeface::Ptr regular, strong;
};

} // namespace julienne
