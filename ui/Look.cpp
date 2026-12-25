#include "Look.h"
#include "FontData.h"

namespace julienne
{

Look::Look()
    : regular (juce::Typeface::createSystemTypefaceFor (fontdata::IBMPlexSansCondensedRegular_ttf, fontdata::IBMPlexSansCondensedRegular_ttfSize)),
      strong (juce::Typeface::createSystemTypefaceFor (fontdata::IBMPlexSansCondensedSemiBold_ttf, fontdata::IBMPlexSansCondensedSemiBold_ttfSize))
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::ground);
    setColour (juce::TextButton::buttonColourId, colours::field);
    setColour (juce::TextButton::buttonOnColourId, colours::field);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::TextButton::textColourOnId, colours::ground);
    setColour (juce::TextEditor::backgroundColourId, colours::ground);
    setColour (juce::TextEditor::textColourId, colours::text);
    setColour (juce::TextEditor::highlightColourId, colours::carrot.withAlpha (0.4f));
    setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TextEditor::focusedOutlineColourId, colours::carrot);
    setColour (juce::CaretComponent::caretColourId, colours::carrot);
    setColour (juce::Label::textColourId, colours::text);
    setColour (juce::Label::textWhenEditingColourId, colours::text);
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::carrot);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::ground);
}

juce::Font Look::font (float height, bool bold) const
{
    return juce::Font (juce::FontOptions (bold ? strong : regular).withHeight (height));
}

juce::Typeface::Ptr Look::getTypefaceForFont (const juce::Font& f)
{
    return f.isBold() ? strong : regular;       // whatever JUCE draws by itself uses our type too
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down)
{
    juce::Colour c = colour;
    if (! b.isEnabled())
        c = c.withAlpha (0.4f);
    else if (down)
        c = c.darker (0.2f);
    else if (over)
        c = c.brighter (0.12f);
    g.setColour (c);
    g.fillRoundedRectangle (b.getLocalBounds().toFloat(), 3.0f);

    if (b.getClickingTogglesState())            // a switch has a light
    {
        g.setColour (b.getToggleState() ? colours::carrot : colours::line);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 11.0f, (float) b.getHeight() * 0.5f }));
    }
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool onCarrot = b.findColour (juce::TextButton::buttonColourId) == colours::carrot;
    g.setColour ((onCarrot ? colours::ground : colours::text).withAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (b.getClickingTogglesState() ? 16 : 0).reduced (4, 0), juce::Justification::centred);
}

void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;
    juce::Path shape;
    shape.addRoundedRectangle (area, 3.0f);
    g.setColour (colours::field.brighter (s.isMouseOverOrDragging() ? 0.08f : 0.0f).withAlpha (alpha));
    g.fillPath (shape);

    // Amounts show how full they are; a BPM is just a number.
    if (s.getProperties()["amount"])
    {
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (shape);
        g.setColour (colours::carrot.withAlpha (0.38f * alpha));
        g.fillRect (area.withRight (position));
    }
    g.setColour (colours::quiet.withAlpha (alpha));
    g.setFont (font (13.0f));
    g.drawText (s.getName(), area.reduced (8.0f, 0.0f), juce::Justification::centredLeft);
}

juce::Label* Look::createSliderTextBox (juce::Slider& s)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (s);
    label->setJustificationType (juce::Justification::centredRight);
    label->setFont (font (16.0f, true));
    label->setBorderSize ({ 0, 8, 0, 8 });
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}

} // namespace julienne
