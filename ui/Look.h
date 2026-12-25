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

namespace colours
{
    const juce::Colour ground   { 0xff16181b };
    const juce::Colour panel    { 0xff1f2226 };
    const juce::Colour field    { 0xff2a2e33 };
    const juce::Colour line     { 0xff3a4047 };
    const juce::Colour text     { 0xffeceff1 };
    const juce::Colour quiet    { 0xffa3acb5 };
    const juce::Colour carrot   { 0xffff8f3f };
    const juce::Colour wave     { 0xffc9d0d6 };
    const juce::Colour ivory    { 0xffd9dde0 };
}

/** A number. Click and type, or drag. Double-click brings its standard value back. Whatever a drag does is one step to undo. */
class Field final : public juce::Slider
{
public:
    std::function<void (bool)> onHold;

private:
    void startedDragging() override { if (onHold) onHold (true); }
    void stoppedDragging() override { if (onHold) onHold (false); }
};

class Look final : public juce::LookAndFeel_V4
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

private:
    juce::Typeface::Ptr regular, strong;
};

} // namespace julienne
