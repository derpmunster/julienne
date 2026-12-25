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

static bool hasLight (const juce::Button& b)
{
    return b.getClickingTogglesState() && b.findColour (juce::TextButton::buttonOnColourId) != colours::carrot;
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

    if (hasLight (b))                           // a switch has a light
    {
        g.setColour (b.getToggleState() ? colours::carrot : colours::line);
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ 11.0f, (float) b.getHeight() * 0.5f }));
    }
}

void Look::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool onCarrot = b.findColour (b.getToggleState() ? juce::TextButton::buttonOnColourId : juce::TextButton::buttonColourId) == colours::carrot;
    g.setColour ((onCarrot ? colours::ground : colours::text).withAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (hasLight (b) ? 14 : 0).reduced (3, 0), juce::Justification::centred);
}

static constexpr int trackHeight = 13;

static bool isAmount (const juce::Slider& s)
{
    return s.getProperties()["amount"] || s.getProperties()["centred"];
}

void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;
    juce::Path shape;
    shape.addRoundedRectangle (area, 3.0f);
    g.setColour (colours::field.brighter (s.isMouseOverOrDragging() ? 0.08f : 0.0f).withAlpha (alpha));
    g.fillPath (shape);

    // Amounts have a track with a handle; a BPM is just a number. The whole field can be dragged.
    auto text = area.reduced (8.0f, 0.0f);
    if (isAmount (s))
    {
        text.removeFromBottom (trackHeight);
        const float from = area.getX() + 10.0f, to = area.getRight() - 10.0f, middle = area.getBottom() - 8.0f;
        const float at = from + (to - from) * (position - area.getX()) / juce::jmax (1.0f, area.getWidth());
        const float start = s.getProperties()["centred"] ? 0.5f * (from + to) : from;
        auto line = [&] (float a, float b, juce::Colour c)
        {
            g.setColour (c.withAlpha (alpha));
            g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (a, b), middle - 1.5f, juce::jmax (a, b), middle + 1.5f), 1.5f);
        };
        line (from, to, colours::line.brighter (0.25f));
        line (start, at, colours::carrot);
        const float size = s.isMouseOverOrDragging() ? 12.0f : 10.0f;
        g.setColour (s.isEnabled() ? colours::text : colours::line);
        g.fillEllipse (juce::Rectangle<float> (size, size).withCentre ({ at, middle }));
    }
    g.setColour (colours::quiet.withAlpha (alpha));
    g.setFont (font (13.0f));
    g.drawText (s.getName(), text, juce::Justification::centredLeft);
}

namespace
{

/** The first click of a double-click has already opened the editor, so the second one lands in there. */
class ValueLabel final : public juce::Label
{
public:
    explicit ValueLabel (juce::Slider& s) : slider (s) {}

private:
    void editorShown (juce::TextEditor* opened) override
    {
        shownAt = juce::Time::getMillisecondCounter();
        opened->addMouseListener (this, false);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.eventComponent == this)
            Label::mouseDown (e);
        else if (e.getNumberOfClicks() == 2 && slider.isDoubleClickReturnEnabled()
                 && juce::Time::getMillisecondCounter() - shownAt < (juce::uint32) juce::MouseEvent::getDoubleClickTimeout())
            juce::MessageManager::callAsync ([label = juce::Component::SafePointer<ValueLabel> (this)]
            {
                if (label == nullptr)
                    return;
                label->hideEditor (true);
                label->slider.setValue (label->slider.getDoubleClickReturnValue(), juce::sendNotificationSync);
            });
    }

    // The editor's clicks are not for the label.
    void mouseUp (const juce::MouseEvent& e) override { if (e.eventComponent == this) Label::mouseUp (e); }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (e.eventComponent == this) Label::mouseDoubleClick (e); }

    juce::Slider& slider;
    juce::uint32 shownAt = 0;
};

} // namespace

juce::Label* Look::createSliderTextBox (juce::Slider& s)
{
    auto* label = new ValueLabel (s);
    label->setColour (juce::Label::textColourId, s.findColour (juce::Slider::textBoxTextColourId));
    label->setColour (juce::TextEditor::textColourId, colours::text);
    label->setColour (juce::TextEditor::backgroundColourId, colours::ground);
    label->setColour (juce::TextEditor::highlightColourId, colours::carrot.withAlpha (0.4f));
    label->setJustificationType (juce::Justification::centredRight);
    label->setFont (font (16.0f, true));
    label->setBorderSize ({ 0, 8, isAmount (s) ? trackHeight : 0, 8 });
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}

} // namespace julienne
