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

inline bool flavor = false;      // PROTOTYPE: which of the two directions

namespace colours
{
    inline juce::Colour ground, panel, field, line, text, quiet, carrot, wave, ivory, plate, face;
}

inline void setFlavor (bool more)
{
    using namespace colours;
    using C = juce::Colour;
    flavor = more;
    ground = C (more ? 0xff15171a : 0xff14171a);
    panel  = C (more ? 0xff1f2225 : 0xff1d2125);
    field  = C (more ? 0xff2c3034 : 0xff2b3137);
    line   = C (more ? 0xff565b62 : 0xff515b65);
    text   = C (more ? 0xfff8f2e6 : 0xfff2f1ec);
    quiet  = C (more ? 0xffbfb9ae : 0xffb0b8be);
    carrot = C (more ? 0xffff8a35 : 0xffff8f3f);
    wave   = C (more ? 0xffe9e0cf : 0xffd3d8db);
    ivory  = C (more ? 0xffece3d2 : 0xffdcdfdf);
    plate  = C (more ? 0xff33261d : 0xff242a30);        // under the large slice
    face   = C (more ? 0xffffc08a : 0xffff8f3f);        // a fresh cut
}

/** Five even strips, and one cut at a knife's angle across them. */
juce::Path nameMark (juce::Rectangle<float> area);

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
