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
    const juce::Colour around   { 0xff27343a };         // the case, at another shape than the window's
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
    const juce::Colour line     { 0xffe9b3a4 };         // of paper without a count
    const juce::Colour beat     { 0xffcf8a78 };
    const juce::Colour bar      { 0xffa84a36 };
    const juce::Colour panel    { 0xffe3e7e9 };
    const juce::Colour lit      { 0xfff4f6f7 };         // what is on
    const juce::Colour faint    { 0xff535c61 };         // what can't be used now, still readable
    const juce::Colour dashes   { 0xff7f898e };
    const juce::Colour waiting  { 0xff6b757a };         // an amount that isn't used yet
    const juce::Colour pace     { 0xff1660b8 };
    const juce::Colour changed  { 0xff146b55 };         // where something was changed. A word or a shape says so too
    const juce::Colour record   { 0xffc02a1e };
}

/** One beat of an ECG, for the name and the empty paper. 0 to 1 across, the line in the middle. */
juce::Path heartbeat (juce::Rectangle<float> area);

/** The look of a control is said by these properties of it:
      size     of its letters, 18 without it
      next     filled with blue: the one thing to do next
      asks     a blue outline: one of these is to be chosen
      segment  0, 1, 2: the first, a middle or the last part of a row that belongs together
      faded    a dashed line around it, though it can be pressed
      card     a line of explanation under its name
      tick     a box with a tick, and the name behind it
      plain    only words
      chip     a small one in a crowd; best: with a star
      disk     a disk before its name; with a pen if it says "as"
      amount   a slider as a row of pulses; live: it does something now; pacing: in blue
    What is on has a tick as well, so nothing is said by colour alone. */
class CaseLook final : public Look
{
public:
    CaseLook();

    /** Letters as wide as a square of this size: as tall as they are said to be on the drawings. */
    juce::Font type (float size, bool strong = false) const;
    /** Words with small pictures in them: \u25b6 play, \u25a0 stop, \u21b6 undo, \u21b7 redo, \u25be \u25b8 \u25c2 arrows. */
    static void write (juce::Graphics&, const juce::Font&, const juce::String&, juce::Rectangle<float>, juce::Justification);
    static float widthOf (const juce::Font&, const juce::String&);
    static void tick (juce::Graphics&, juce::Point<float> middle, float size, juce::Colour);

    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getPopupMenuFont() override { return type (17.0f); }
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

} // namespace julienne::tahdistin
