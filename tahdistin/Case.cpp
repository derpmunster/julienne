#include "Case.h"
#include "TahdistinFontData.h"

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

//==============================================================================
juce::Font CaseLook::type (float size, bool isStrong) const { return font (size, isStrong).withPointHeight (size); }

namespace
{

constexpr juce::juce_wchar playSign = 0x25b6, stopSign = 0x25a0, undoSign = 0x21b6, redoSign = 0x21b7, downSign = 0x25be, onSign = 0x25b8, backSign = 0x25c2;

bool isPicture (juce::juce_wchar c) { return c == playSign || c == stopSign || c == undoSign || c == redoSign || c == downSign || c == onSign || c == backSign; }

float widthOfPicture (juce::juce_wchar c, float size) { return size * (c == undoSign || c == redoSign ? 0.85f : c == playSign || c == stopSign ? 0.75f : 0.62f); }

void drawPicture (juce::Graphics& g, juce::juce_wchar c, juce::Rectangle<float> a, float size)
{
    const auto m = a.getCentre();
    juce::Path p;
    if (c == playSign)
        p.addTriangle (m.x - 0.3f * size, m.y - 0.36f * size, m.x - 0.3f * size, m.y + 0.36f * size, m.x + 0.34f * size, m.y);
    else if (c == stopSign)
        p.addRectangle (m.x - 0.29f * size, m.y - 0.29f * size, 0.58f * size, 0.58f * size);
    else if (c == downSign)
        p.addTriangle (m.x - 0.25f * size, m.y - 0.14f * size, m.x + 0.25f * size, m.y - 0.14f * size, m.x, m.y + 0.24f * size);
    else if (c == onSign)
        p.addTriangle (m.x - 0.17f * size, m.y - 0.25f * size, m.x - 0.17f * size, m.y + 0.25f * size, m.x + 0.23f * size, m.y);
    else if (c == backSign)
        p.addTriangle (m.x + 0.17f * size, m.y - 0.25f * size, m.x + 0.17f * size, m.y + 0.25f * size, m.x - 0.23f * size, m.y);
    else
    {
        p.startNewSubPath (-6.0f, -2.0f);
        p.lineTo (2.0f, -2.0f);
        p.addCentredArc (2.0f, 2.0f, 4.0f, 4.0f, 0.0f, 0.0f, juce::MathConstants<float>::pi);
        p.lineTo (-2.0f, 6.0f);
        p.startNewSubPath (-2.0f, -6.0f);
        p.lineTo (-6.0f, -2.0f);
        p.lineTo (-2.0f, 2.0f);
        const float scale = size / 16.0f;
        g.strokePath (p, juce::PathStrokeType (2.0f), juce::AffineTransform::scale (c == redoSign ? -scale : scale, scale).translated (m));
        return;
    }
    g.fillPath (p);
}

/** A disk, and a pen on it where a name is to be written. */
void drawDisk (juce::Graphics& g, juce::Rectangle<float> a, bool pen)
{
    const auto to = juce::AffineTransform::scale (a.getWidth() / 24.0f).translated (a.getPosition());
    juce::Path body, corner;
    body.startNewSubPath (3.0f, 3.0f);
    body.lineTo (16.0f, 3.0f);
    body.lineTo (21.0f, 8.0f);
    if (pen)
        body.lineTo (21.0f, 10.0f);
    else
    {
        body.lineTo (21.0f, 21.0f);
        body.lineTo (3.0f, 21.0f);
        body.closeSubPath();
        body.startNewSubPath (7.0f, 21.0f);
        body.lineTo (7.0f, 13.5f);
        body.lineTo (17.0f, 13.5f);
        body.lineTo (17.0f, 21.0f);
    }
    if (pen)
    {
        body.startNewSubPath (3.0f, 3.0f);
        body.lineTo (3.0f, 21.0f);
        body.lineTo (10.0f, 21.0f);
        body.startNewSubPath (7.0f, 21.0f);
        body.lineTo (7.0f, 13.5f);
        body.lineTo (14.0f, 13.5f);
        // The pen, pointing down to the left
        body.startNewSubPath (13.0f, 22.0f);
        body.lineTo (13.8f, 18.4f);
        body.lineTo (20.6f, 11.6f);
        body.lineTo (23.4f, 14.4f);
        body.lineTo (16.6f, 21.2f);
        body.closeSubPath();
    }
    g.strokePath (body, juce::PathStrokeType (2.0f, juce::PathStrokeType::mitered), to);
    corner.addRectangle (7.0f, 3.0f, 7.5f, 5.5f);
    g.fillPath (corner, to);
}

template <typename Each> void eachPart (const juce::Font& font, const juce::String& text, Each&& each)
{
    juce::String words;
    const auto flush = [&]
    {
        if (words.isNotEmpty())
            each (0, words, juce::GlyphArrangement::getStringWidth (font, words));
        words.clear();
    };
    for (const juce::juce_wchar c : text)
        if (isPicture (c))
        {
            flush();
            each (c, {}, widthOfPicture (c, font.getHeightInPoints()));
        }
        else
            words << juce::String::charToString (c);
    flush();
}

} // namespace

float CaseLook::widthOf (const juce::Font& font, const juce::String& text)
{
    float sum = 0.0f;
    eachPart (font, text, [&] (juce::juce_wchar, const juce::String&, float w) { sum += w; });
    return sum;
}

void CaseLook::write (juce::Graphics& g, const juce::Font& font, const juce::String& text, juce::Rectangle<float> area, juce::Justification where)
{
    g.setFont (font);
    const float wide = widthOf (font, text);
    float x = where.testFlags (juce::Justification::horizontallyCentred) ? area.getCentreX() - 0.5f * wide : where.testFlags (juce::Justification::right) ? area.getRight() - wide : area.getX();
    x = juce::jmax (x, area.getX());
    eachPart (font, text, [&] (juce::juce_wchar c, const juce::String& words, float w)
    {
        const juce::Rectangle<float> here (x, area.getY(), w, area.getHeight());
        if (c != 0)
            drawPicture (g, c, here, font.getHeightInPoints());
        else
            g.drawText (words, here.withRight (juce::jmin (area.getRight() + 1.0f, here.getRight() + 2.0f)), juce::Justification::centredLeft, here.getRight() > area.getRight() + 1.0f);
        x += w;
    });
}

void CaseLook::tick (juce::Graphics& g, juce::Point<float> m, float size, juce::Colour c)
{
    juce::Path p;
    p.startNewSubPath (m.x - 0.23f * size, m.y + 0.02f * size);
    p.lineTo (m.x - 0.06f * size, m.y + 0.19f * size);
    p.lineTo (m.x + 0.25f * size, m.y - 0.17f * size);
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (0.12f * size));
}

//==============================================================================
juce::Font CaseLook::getTextButtonFont (juce::TextButton& b, int)
{
    const float size = b.getProperties().getWithDefault ("size", 18.0f);
    const bool plain = b.getProperties()["plain"];
    return type (size, ! plain && ! b.getProperties()["tick"]);
}

/** A button in a colour of its own is the one that does something large. */
static bool isFilled (const juce::Button& b)
{
    return b.isEnabled() && (b.getProperties()["next"] || b.findColour (juce::TextButton::buttonColourId) == ink::record);
}

void CaseLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down)
{
    const auto& is = b.getProperties();
    if (is["plain"] || is["tick"])
        return;
    const auto whole = b.getLocalBounds().toFloat();
    const bool card = is.contains ("card");
    juce::Path shape;
    if (is.contains ("segment"))
    {
        // Neighbours share the line between them, so they don't draw it twice.
        const int which = is["segment"];
        const auto a = whole.reduced (0.0f, 0.9f).withTrimmedLeft (which == 0 ? 0.9f : 0.0f).withTrimmedRight (which == 2 ? 0.9f : 0.0f);
        const float round = a.getHeight() * 0.5f;
        shape.addRoundedRectangle (a.getX(), a.getY(), a.getWidth(), a.getHeight(), round, round, which == 0, which == 2, which == 0, which == 2);
    }
    else
    {
        const auto a = whole.reduced (0.9f);
        shape.addRoundedRectangle (a, card ? 14.0f : a.getHeight() * 0.5f);
    }

    if (isFilled (b))
    {
        const juce::Colour c = is["next"] ? ink::pace : colour;
        g.setColour (down ? c.darker (0.2f) : over ? c.brighter (0.15f) : c);
        g.fillPath (shape);
        return;
    }
    if (b.isEnabled() && (over || down || b.getToggleState()))
    {
        g.setColour (b.getToggleState() ? (card ? ink::paper : ink::lit) : ink::control.withAlpha (down ? 1.0f : 0.6f));
        g.fillPath (shape);
    }
    if (! b.isEnabled() || (is["faded"] && ! b.getToggleState()))
    {
        juce::Path dashed;
        const float dashes[] { 4.0f, 3.5f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, shape, dashes, 2);
        g.setColour (ink::dashes);
        g.fillPath (dashed);
        return;
    }
    if (is["asks"] || (is["chip"] && b.getToggleState()))
    {
        shape.clear();
        const auto a = whole.reduced (1.5f);
        shape.addRoundedRectangle (a, card ? 13.5f : a.getHeight() * 0.5f);
        g.setColour (ink::pace);
        g.strokePath (shape, juce::PathStrokeType (3.0f));
        return;
    }
    g.setColour (ink::etched);
    g.strokePath (shape, juce::PathStrokeType (1.8f));
}

void CaseLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool)
{
    const auto& is = b.getProperties();
    const bool filled = isFilled (b), on = b.getToggleState();
    const juce::Colour words = filled ? juce::Colours::white : ! b.isEnabled() ? ink::faint : is["plain"] ? (over ? ink::text : ink::quiet) : ink::text;
    auto area = b.getLocalBounds().toFloat();
    juce::Font f = getTextButtonFont (b, b.getHeight());
    if (is["tick"])
    {
        const auto box = area.removeFromLeft (24.0f).withSizeKeepingCentre (24.0f, 24.0f);
        g.setColour (on && b.isEnabled() ? ink::pace : on ? ink::faint : ink::paper);
        g.fillRoundedRectangle (box.reduced (1.0f), 5.0f);
        if (on)
            tick (g, box.getCentre(), 24.0f, juce::Colours::white);
        g.setColour (! b.isEnabled() ? ink::dashes : on || over ? ink::pace : ink::etched);
        g.drawRoundedRectangle (box.reduced (1.0f), 5.0f, 2.0f);
        g.setColour (words);
        write (g, f, b.getButtonText(), area.withTrimmedLeft (10.0f), juce::Justification::centredLeft);
        return;
    }
    if (is.contains ("card"))
    {
        area = area.reduced (14.0f, 9.0f);
        g.setColour (words);
        auto first = area.removeFromTop (23.0f);
        if (on)
        {
            g.setColour (ink::pace);
            const auto lamp = first.removeFromLeft (19.0f).withSizeKeepingCentre (18.0f, 18.0f);
            g.fillEllipse (lamp);
            tick (g, lamp.getCentre(), 18.0f, juce::Colours::white);
            first.removeFromLeft (7.0f);
            g.setColour (words);
        }
        write (g, type (19.0f, true), b.getButtonText(), first, juce::Justification::centredLeft);
        write (g, type (16.0f), is["card"].toString(), area, juce::Justification::centredLeft);
        return;
    }

    // What is on carries a lamp with a tick before its name.
    const bool star = is["best"], ticked = on && ! filled && ! is["plain"] && ! is["chip"], disk = is.contains ("disk") && ! ticked;
    const float size = f.getHeightInPoints(), lamp = star ? 12.0f : disk ? size + 4.0f : ticked ? juce::jmin (22.0f, size + 1.0f) : 0.0f;
    const float gap = star ? 3.0f : lamp > 0.0f ? 8.0f : 0.0f;
    area = area.reduced (is["plain"] ? 0.0f : is["chip"] ? 3.0f : 6.0f, 0.0f);
    float wide = widthOf (f, b.getButtonText());
    if (wide + lamp + gap > area.getWidth() && size > 16.0f)
    {
        f = type (16.0f, f.isBold() || ! is["plain"]);
        wide = widthOf (f, b.getButtonText());
    }
    auto line = is["plain"] && is["right"] ? area : area.withSizeKeepingCentre (juce::jmin (area.getWidth(), wide + lamp + gap + 1.0f), area.getHeight());
    if (star)
    {
        const auto middle = line.removeFromLeft (lamp).getCentre();
        juce::Path p;
        p.addStar ({ middle.x, middle.y + 0.5f }, 5, 0.22f * lamp, 0.54f * lamp);
        g.setColour (ink::pace);
        g.fillPath (p);
        line.removeFromLeft (gap);
    }
    else if (disk)
    {
        g.setColour (words);
        drawDisk (g, line.removeFromLeft (lamp).withSizeKeepingCentre (lamp, lamp), is["disk"].toString() == "as");
        line.removeFromLeft (gap);
    }
    else if (lamp > 0.0f)
    {
        const auto round = line.removeFromLeft (lamp).withSizeKeepingCentre (lamp, lamp);
        g.setColour (b.isEnabled() ? ink::pace : ink::faint);
        g.fillEllipse (round);
        tick (g, round.getCentre(), lamp, juce::Colours::white);
        line.removeFromLeft (gap);
    }
    g.setColour (words);
    write (g, f, b.getButtonText(), line, is["right"] ? juce::Justification::centredRight : juce::Justification::centredLeft);
}

//==============================================================================
static constexpr int trackHeight = 20;

static bool isAmount (const juce::Slider& s) { return s.getProperties()["amount"]; }

void CaseLook::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float position, float, float, juce::Slider::SliderStyle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const bool over = s.isMouseOverOrDragging() && s.isEnabled();
    auto text = area;
    if (isAmount (s))
    {
        text.removeFromBottom ((float) trackHeight);
        const float from = area.getX() + 2.0f, to = area.getRight() - 2.0f, line = area.getBottom() - 1.0f;
        const float at = from + (to - from) * (position - area.getX()) / juce::jmax (1.0f, area.getWidth());
        const juce::Colour c = ! s.getProperties()["live"] ? ink::waiting : s.getProperties()["pacing"] ? ink::pace : ink::text;
        constexpr int pulses = 25;
        for (int i = 0; i < pulses; ++i)
        {
            const float px = from + (to - from) * (float) i / (float) (pulses - 1);
            const bool up = px < at - 4.5f;
            if (! up && px < at + 4.5f)
                continue;                                       // the handle stands here
            g.setColour (up ? c : ink::etched);
            g.fillRect (px - 1.0f, line - (up ? 14.0f : 6.0f), 2.0f, up ? 14.0f : 6.0f);
        }
        g.setColour (c);
        g.fillRoundedRectangle (juce::jlimit (area.getX(), area.getRight() - 7.0f, at - 3.5f), line - (over ? 19.0f : 18.0f), 7.0f, over ? 19.0f : 18.0f, 3.0f);
    }
    else
    {
        g.setColour (over ? ink::pace : ink::etched);
        g.fillRect (area.getX(), area.getBottom() - 2.0f, area.getWidth(), 2.0f);     // a line to write on
    }
    g.setColour (s.isEnabled() ? ink::text : ink::faint);
    g.setFont (type (18.0f));
    g.drawText (s.getName(), text, juce::Justification::centredLeft);
}

juce::Label* CaseLook::createSliderTextBox (juce::Slider& s)
{
    auto* const label = Look::createSliderTextBox (s);
    label->setColour (juce::TextEditor::textColourId, ink::text);
    label->setColour (juce::TextEditor::backgroundColourId, ink::paper);
    label->setColour (juce::TextEditor::highlightColourId, ink::pace.withAlpha (0.25f));
    label->setBorderSize ({ 0, 0, isAmount (s) ? trackHeight : 0, 0 });
    label->setFont (type (18.0f, true));
    return label;
}

} // namespace julienne::tahdistin
