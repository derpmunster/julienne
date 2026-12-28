/*
  ==============================================================================
    Tahdistin - Case.h

    How it looks: a pacemaker's flat titanium case with a clear block on top for
    the leads, and an ECG on paper. Blue is only for pacing, red only for
    recording. The type is National Park, made for
    engraving. Buttons are outlines etched into the metal, and an amount is a
    row of pulses that stand up as far as it goes.
  ==============================================================================
*/
#pragma once

#include "../ui/Look.h"

namespace julienne::tahdistin
{

namespace ink
{
    const juce::Colour around   { 0xff27343a };         // what the case lies on
    const juce::Colour titanium { 0xffc6cbce };
    const juce::Colour edge     { 0xff8b9499 };
    const juce::Colour etched   { 0xff5d686e };         // lines in the metal
    const juce::Colour resin    { 0xffc9dde1 };         // the clear block
    const juce::Colour bore     { 0xff5f737a };         // the holes in it for the leads
    const juce::Colour control  { 0xffedf0f1 };
    const juce::Colour text     { 0xff1c2327 };
    const juce::Colour quiet    { 0xff414b51 };
    const juce::Colour paper    { 0xfffdf6f1 };
    const juce::Colour square   { 0xfff7dfd7 };
    const juce::Colour beat     { 0xffefbfb2 };
    const juce::Colour bar      { 0xffd98a78 };
    const juce::Colour pace     { 0xff1660b8 };
    const juce::Colour record   { 0xffc02a1e };
}

/** The can: nearly straight at the header, round at the bottom. */
juce::Path can (juce::Rectangle<float> area);

/** One beat of an ECG, for the name and the empty paper. 0 to 1 across, the line in the middle. */
juce::Path heartbeat (juce::Rectangle<float> area);

class CaseLook final : public Look
{
public:
    CaseLook();

    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (14.0f, true); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

} // namespace julienne::tahdistin
