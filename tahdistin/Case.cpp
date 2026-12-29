#include "Case.h"
#include "TahdistinFontData.h"

namespace julienne::tahdistin
{

juce::Path can (juce::Rectangle<float> a)
{
    const float top = 34.0f, bottom = 92.0f, k = 0.45f;         // how round; how far a corner's curve reaches towards its tip
    juce::Path p;
    p.startNewSubPath (a.getX() + top, a.getY());
    p.lineTo (a.getRight() - top, a.getY());
    p.cubicTo (a.getRight() - top * k, a.getY(), a.getRight(), a.getY() + top * k, a.getRight(), a.getY() + top);
    p.lineTo (a.getRight(), a.getBottom() - bottom);
    p.cubicTo (a.getRight(), a.getBottom() - bottom * k, a.getRight() - bottom * k, a.getBottom(), a.getRight() - bottom, a.getBottom());
    p.lineTo (a.getX() + bottom, a.getBottom());
    p.cubicTo (a.getX() + bottom * k, a.getBottom(), a.getX(), a.getBottom() - bottom * k, a.getX(), a.getBottom() - bottom);
    p.lineTo (a.getX(), a.getY() + top);
    p.cubicTo (a.getX(), a.getY() + top * k, a.getX() + top * k, a.getY(), a.getX() + top, a.getY());
    p.closeSubPath();
    return p;
}

juce::Path heartbeat (juce::Rectangle<float> a)
{
    // P, QRS and T, as on every ECG.
    static constexpr std::pair<float, float> points[] { { 0.0f, 0.0f }, { 0.16f, 0.0f }, { 0.21f, 0.14f }, { 0.26f, 0.0f }, { 0.36f, 0.0f }, { 0.39f, -0.16f },
                                                        { 0.44f, 1.0f }, { 0.49f, -0.42f }, { 0.53f, 0.0f }, { 0.64f, 0.02f }, { 0.71f, 0.24f }, { 0.79f, 0.0f }, { 1.0f, 0.0f } };
    juce::Path p;
    const float line = a.getY() + a.getHeight() * 0.7f, up = a.getHeight() * 0.7f;
    for (const auto& [x, y] : points)
    {
        const juce::Point<float> at (a.getX() + x * a.getWidth(), line - y * up);
        if (x <= 0.0f)
            p.startNewSubPath (at);
        else
            p.lineTo (at);
    }
    return p;
}

CaseLook::CaseLook()
    : Look (juce::Typeface::createSystemTypefaceFor (tahdistinfontdata::NationalParkMedium_ttf, tahdistinfontdata::NationalParkMedium_ttfSize),
            juce::Typeface::createSystemTypefaceFor (tahdistinfontdata::NationalParkBold_ttf, tahdistinfontdata::NationalParkBold_ttfSize))
{
    setColour (juce::ResizableWindow::backgroundColourId, ink::titanium);
    setColour (juce::TextButton::buttonColourId, ink::control);
    setColour (juce::TextButton::buttonOnColourId, ink::control);
    setColour (juce::TextButton::textColourOffId, ink::text);
    setColour (juce::TextButton::textColourOnId, ink::text);
    setColour (juce::TextEditor::backgroundColourId, ink::paper);
    setColour (juce::TextEditor::textColourId, ink::text);
    setColour (juce::TextEditor::highlightColourId, ink::pace.withAlpha (0.25f));
    setColour (juce::TextEditor::highlightedTextColourId, ink::text);
    setColour (juce::TextEditor::focusedOutlineColourId, ink::pace);
    setColour (juce::CaretComponent::caretColourId, ink::text);
    setColour (juce::Label::textColourId, ink::text);
    setColour (juce::Label::textWhenEditingColourId, ink::text);
    setColour (juce::Slider::textBoxTextColourId, ink::text);
    setColour (juce::PopupMenu::backgroundColourId, ink::control);
    setColour (juce::PopupMenu::textColourId, ink::text);
    setColour (juce::PopupMenu::headerTextColourId, ink::quiet);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ink::pace);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

/** A button in a colour of its own is the one that does something large. */
static bool isStrong (const juce::Colour& c) { return c == ink::pace || c == ink::record; }

void CaseLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down)
{
    const auto area = b.getLocalBounds().toFloat().reduced (0.75f);
    const float round = area.getHeight() * 0.5f, alpha = b.isEnabled() ? 1.0f : 0.35f;
    if (b.getToggleState() || isStrong (colour))
    {
        const juce::Colour c = b.getToggleState() ? ink::pace : colour;
        g.setColour (! b.isEnabled() ? c.withAlpha (alpha) : down ? c.darker (0.2f) : over ? c.brighter (0.15f) : c);
        g.fillRoundedRectangle (area.expanded (0.75f), round + 0.75f);
        return;
    }
    if (b.isEnabled() && (over || down))
    {
        g.setColour (ink::control.withAlpha (down ? 1.0f : 0.6f));
        g.fillRoundedRectangle (area, round);
    }
    const bool asks = b.getProperties()["asks"];
    g.setColour ((asks ? ink::pace : ink::etched).withAlpha (alpha));
    g.drawRoundedRectangle (asks ? area.reduced (0.5f) : area, round, asks ? 2.5f : 1.5f);
}

void CaseLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool light = b.getToggleState() || isStrong (b.findColour (juce::TextButton::buttonColourId));
    g.setColour ((light ? juce::Colours::white : ink::text).withAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (3, 0), juce::Justification::centred);
}

static constexpr int trackHeight = 17;

static bool isAmount (const juce::Slider& s) { return s.getProperties()["amount"]; }

void CaseLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;
    const bool over = s.isMouseOverOrDragging() && s.isEnabled();
    auto text = area;
    if (isAmount (s))
    {
        text.removeFromBottom ((float) trackHeight);
        const float from = area.getX() + 2.0f, to = area.getRight() - 2.0f, line = area.getBottom() - 1.0f;
        const float at = from + (to - from) * (position - area.getX()) / juce::jmax (1.0f, area.getWidth());
        const juce::Colour c = s.getProperties()["pacing"] ? ink::pace : ink::text;
        constexpr int pulses = 25;
        for (int i = 0; i < pulses; ++i)
        {
            const float px = from + (to - from) * (float) i / (float) (pulses - 1);
            const bool up = px < at - 3.0f;
            if (! up && px < at + 3.0f)
                continue;                                       // the handle stands here
            g.setColour ((up ? c : ink::etched).withAlpha (alpha));
            g.fillRect (px - 0.75f, line - (up ? 10.0f : 4.0f), 1.5f, up ? 10.0f : 4.0f);
        }
        g.setColour ((s.isEnabled() ? c : ink::etched).withAlpha (alpha));
        g.fillRoundedRectangle (juce::jlimit (area.getX(), area.getRight() - 5.0f, at - 2.5f), line - (over ? 16.0f : 14.0f), 5.0f, over ? 16.0f : 14.0f, 2.0f);
    }
    else
    {
        g.setColour ((over ? ink::pace : ink::etched).withAlpha (alpha));
        g.fillRect (area.getX(), area.getBottom() - 1.5f, area.getWidth(), 1.5f);     // a line to write on
    }
    g.setColour (ink::text.withAlpha (alpha));
    g.setFont (font (14.0f));
    g.drawText (s.getName(), text, juce::Justification::centredLeft);
}

juce::Label* CaseLook::createSliderTextBox (juce::Slider& s)
{
    auto* const label = Look::createSliderTextBox (s);
    label->setColour (juce::TextEditor::textColourId, ink::text);
    label->setColour (juce::TextEditor::backgroundColourId, ink::paper);
    label->setColour (juce::TextEditor::highlightColourId, ink::pace.withAlpha (0.25f));
    label->setBorderSize ({ 0, 0, isAmount (s) ? trackHeight : 0, 0 });
    label->setFont (font (15.5f, true));
    return label;
}

} // namespace julienne::tahdistin
