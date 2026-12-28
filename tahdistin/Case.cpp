#include "Case.h"

namespace julienne::tahdistin
{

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
    setColour (juce::PopupMenu::highlightedBackgroundColourId, ink::pace);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
}

static constexpr float corner = 6.0f;           // milled, not cut

/** A button in a colour of its own is the one that does something large. */
static bool isStrong (const juce::Colour& c) { return c == ink::pace || c == ink::record; }

void CaseLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down)
{
    const auto area = b.getLocalBounds().toFloat();
    const bool on = b.getToggleState();
    juce::Colour c = on ? ink::pace : colour;
    if (! b.isEnabled())
        c = c.withAlpha (on || isStrong (c) ? 0.35f : 0.4f);
    else if (down)
        c = c.darker (0.15f);
    else if (over)
        c = c.brighter (isStrong (c) ? 0.15f : 0.6f);
    g.setColour (c);
    g.fillRoundedRectangle (area, corner);
    if (b.getProperties()["asks"])
    {
        g.setColour (ink::pace);
        g.drawRoundedRectangle (area.reduced (1.0f), corner - 1.0f, 2.0f);
    }
}

void CaseLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool light = b.getToggleState() || isStrong (b.findColour (juce::TextButton::buttonColourId));
    g.setColour ((light ? juce::Colours::white : ink::text).withAlpha (b.isEnabled() ? 1.0f : 0.5f));
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawText (b.getButtonText(), b.getLocalBounds().reduced (3, 0), juce::Justification::centred);
}

static constexpr int trackHeight = 13;

static bool isAmount (const juce::Slider& s) { return s.getProperties()["amount"]; }

void CaseLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float alpha = s.isEnabled() ? 1.0f : 0.45f;
    g.setColour (ink::control.brighter (s.isMouseOverOrDragging() && s.isEnabled() ? 0.6f : 0.0f).withAlpha (alpha));
    g.fillRoundedRectangle (area, corner);

    auto text = area.reduced (9.0f, 0.0f);
    if (isAmount (s))
    {
        text.removeFromBottom (trackHeight - 2);
        const float from = area.getX() + 11.0f, to = area.getRight() - 11.0f, middle = area.getBottom() - 8.0f;
        const float at = from + (to - from) * (position - area.getX()) / juce::jmax (1.0f, area.getWidth());
        g.setColour (ink::edge.withAlpha (alpha));
        g.fillRoundedRectangle (from, middle - 1.5f, to - from, 3.0f, 1.5f);
        const juce::Colour c = s.getProperties()["pacing"] ? ink::pace : ink::quiet;
        g.setColour (c.withAlpha (alpha));
        g.fillRoundedRectangle (from, middle - 1.5f, at - from, 3.0f, 1.5f);
        const float size = s.isMouseOverOrDragging() ? 13.0f : 11.0f;
        g.setColour (s.isEnabled() ? c : ink::edge);
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre ({ at, middle }));
    }
    g.setColour (ink::quiet.withAlpha (alpha));
    g.setFont (font (14.0f));
    g.drawText (s.getName(), text, juce::Justification::centredLeft);
}

juce::Label* CaseLook::createSliderTextBox (juce::Slider& s)
{
    auto* const label = Look::createSliderTextBox (s);
    label->setColour (juce::TextEditor::textColourId, ink::text);
    label->setColour (juce::TextEditor::backgroundColourId, ink::paper);
    label->setColour (juce::TextEditor::highlightColourId, ink::pace.withAlpha (0.25f));
    label->setBorderSize ({ 0, 9, isAmount (s) ? trackHeight - 2 : 0, 9 });
    label->setFont (font (15.5f, true));
    return label;
}

} // namespace julienne::tahdistin
