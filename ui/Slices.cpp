#include "Slices.h"

namespace julienne
{

namespace
{
constexpr float clickLevel = 0.8f;          // how loud a slice is when it is clicked
constexpr float snapPixels = 6.0f;          // how near a hit has to be for a cut to jump to it
constexpr double partingMs = 160.0;
constexpr float gripReach = 12.0f, lineReach = 8.0f;
}

juce::String keyName (int key)
{
    return juce::MidiMessage::getMidiNoteName (key, true, true, 5);
}

void HeldNote::play (int key)
{
    stop();
    note = session.instrument.noteOn (key, { clickLevel, clickLevel, 0.0f }, false);
}

void HeldNote::stop()
{
    session.instrument.noteOff (note);
    note = Instrument::none;
}

//==============================================================================
void WaveImage::prepare (const Loop& loop, int first, int last, juce::Rectangle<float> area, float pixels)
{
    const int w = juce::roundToInt (area.getWidth() * pixels), h = juce::roundToInt (area.getHeight() * pixels);
    std::vector<std::pair<int, int>> turned;
    for (const Slice& s : loop.slices)
        if (s.shape.reverse && s.end > first && s.start < last)
            turned.push_back ({ s.start, s.end });
    if (w <= 0 || h <= 0 || last <= first)
    {
        image = {};
        return;
    }
    if (image.getWidth() == w && image.getHeight() == h && sample == loop.sample && from == first && to == last && backwards == turned)
        return;
    sample = loop.sample;
    from = first;
    to = last;
    backwards = std::move (turned);
    image = juce::Image (juce::Image::ARGB, w, h, true);

    const AudioData& audio = sample->audio;
    std::vector<float> low ((size_t) w), high ((size_t) w);
    float peak = 1.0e-4f;
    auto turn = backwards.begin();
    for (int x = 0; x < w; ++x)
    {
        const auto frame = [&] (int column) { return first + (int) ((juce::int64) column * (last - first) / w); };
        int a = frame (x), b = juce::jmax (a + 1, frame (x + 1));
        while (turn != backwards.end() && a >= turn->second)
            ++turn;
        if (turn != backwards.end() && a >= turn->first)
        {
            const int sum = turn->first + turn->second, end = b;
            b = sum - a;
            a = juce::jmax (turn->first, sum - end);
        }
        float lo = 0.0f, hi = 0.0f;
        for (int i = a; i < b; ++i)
            for (int c = 0; c < audio.channels; ++c)
            {
                lo = juce::jmin (lo, audio.at (c, i));
                hi = juce::jmax (hi, audio.at (c, i));
            }
        low[(size_t) x] = lo;
        high[(size_t) x] = hi;
        peak = juce::jmax (peak, hi, -lo);
    }

    juce::Graphics g (image);
    const float middle = (float) h * 0.5f, size = (float) h * 0.45f / peak;
    juce::RectangleList<float> columns;
    for (int x = 0; x < w; ++x)
    {
        const float top = middle - high[(size_t) x] * size, bottom = middle - low[(size_t) x] * size;
        columns.addWithoutMerging ({ (float) x, top, 1.0f, juce::jmax (pixels, bottom - top) });
    }
    g.setColour (juce::Colours::white);
    g.fillRectList (columns);
}

void WaveImage::paint (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) const
{
    if (image.isNull())
        return;
    g.setColour (colour);
    g.drawImage (image, area, juce::RectanglePlacement::stretchToFit, true);
}

//==============================================================================
SliceView::SliceView (Session& s, const Look& l, const Selection& what) : session (s), look (l), selection (what), note (s)
{
    heads.fill (-1);
    setOpaque (true);
}

void SliceView::hint (const juce::String& text)
{
    if (getHelpText() != text)
    {
        setHelpText (text);
        if (onHint)
            onHint();
    }
}

void SliceView::addCutAt (int frame, int reach)
{
    note.stop();
    if (const int added = session.addCut (frame, reach); added >= 0 && onSelect)
        onSelect (added, false);
}

void SliceView::mouseUp (const juce::MouseEvent&)
{
    note.stop();
}

void SliceView::showPlayheads()
{
    for (int i = 0; i < Instrument::slots; ++i)
    {
        const Instrument::Playing p = session.instrument.playing (i);
        const int x = p.key == Instrument::none ? -1 : xOfPlayhead ((int) p.position);
        int& was = heads[(size_t) i];
        if (x == was)
            continue;
        for (int at : { was, x })
            if (at >= 0)
                repaint (at - 1, 0, 4, getHeight());
        was = x;
    }
}

void SliceView::drawPlayheads (juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setColour (colours::text);
    for (int x : heads)
        if (x >= 0)
            g.fillRect ((float) x, area.getY(), 2.0f, area.getHeight());
}

//==============================================================================
Board::Board (Session& s, const Look& l, const Selection& what) : SliceView (s, l, what)
{
    setComponentID ("board");
}

float Board::xOf (double frame) const
{
    const auto l = session.loop();
    const auto area = strips();
    return l != nullptr && l->length > 0 ? area.getX() + (float) (frame / l->length) * area.getWidth() : area.getX();
}

int Board::frameAt (float x) const
{
    const auto l = session.loop();
    const auto area = strips();
    return l != nullptr ? juce::roundToInt ((x - area.getX()) / area.getWidth() * (float) l->length) : 0;
}

int Board::sliceAt (float x) const
{
    int index = 0;
    if (const auto l = session.loop())
        for (size_t i = 0; i < l->slices.size(); ++i)
            if (xOf (l->slices[i].start) <= x)
                index = (int) i;
    return index;
}

int Board::cutAt (float x) const
{
    const auto l = session.loop();
    if (l == nullptr)
        return -1;
    int best = -1;
    float off = 100.0f;
    for (size_t i = 1; i < l->slices.size(); ++i)
    {
        // Thin strips must leave room to click them.
        const float at = xOf (l->slices[i].start);
        const float thinner = juce::jmin (at - xOf (l->slices[i - 1].start), xOf (l->slices[i].end) - at);
        if (const float d = std::abs (x - at); d <= juce::jlimit (2.0f, 5.0f, thinner * 0.3f) && d < off)
        {
            best = (int) i;
            off = d;
        }
    }
    return best;
}

juce::Range<float> Board::stripOf (int slice) const
{
    const auto l = session.loop();
    if (l == nullptr || slice < 0 || slice >= (int) l->slices.size())
        return {};
    const float gap = l->slices.size() > 32 ? 1.0f : 1.5f;
    const float from = xOf (l->slices[(size_t) slice].start) + gap;
    return { from, juce::jmax (from + 1.0f, xOf (l->slices[(size_t) slice].end) - gap) };
}

void Board::part()
{
    parted = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);
}

void Board::timerCallback()
{
    if (openness() >= 1.0f)
        stopTimer();
    repaint();
}

/** 0: still in one piece, 1: every strip where it belongs. */
float Board::openness() const
{
    const double left = 1.0 - juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - parted) / partingMs);
    return (float) (1.0 - left * left * left);
}

void Board::paint (juce::Graphics& g)
{
    g.fillAll (colours::ground);
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f);
    const auto l = session.loop();
    if (l == nullptr)
        return;

    const auto area = strips();
    wave.prepare (*l, 0, l->length, area, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int count = (int) l->slices.size();

    // The strips first, then the sound on all of them, then the knife's gaps through both.
    const float open = isTimerRunning() ? openness() : 1.0f;
    auto from = [&] (int i) { const float cut = xOf (l->slices[(size_t) i].start); return cut + open * (stripOf (i).getStart() - cut); };
    auto to = [&] (int i) { const float cut = xOf (l->slices[(size_t) i].end); return cut + open * (stripOf (i).getEnd() - cut); };
    auto strip = [&] (int i) { return juce::Rectangle<float>::leftTopRightBottom (from (i), area.getY(), juce::jmax (from (i) + 1.0f, to (i)), area.getBottom()); };
    auto isLifted = [&] (int i) { return ! selection.all && selection.has (i); };
    for (int i = 0; i < count; ++i)
        if (! isLifted (i))
        {
            g.setColour (selection.all ? colours::plate.brighter (0.06f) : colours::field);
            g.fillRect (strip (i));
        }
    wave.paint (g, area, selection.all ? colours::carrot : colours::wave);
    g.setColour (colours::panel);
    for (int i = 1; i < count; ++i)
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (strip (i - 1).getRight(), area.getY(), strip (i).getX(), area.getBottom()));

    // Selected strips lift off the board.
    for (int i = 0; i < count; ++i)
        if (isLifted (i))
        {
            constexpr float lift = 4.0f;
            g.setColour (colours::panel);
            g.fillRect (strip (i));
            const auto up = strip (i).translated (0.0f, -lift);
            g.setColour (colours::carrot);
            g.fillRect (up);
            g.setColour (colours::face);
            g.fillRect (up.withHeight (3.0f));
            const juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (up.toNearestInt());
            wave.paint (g, area.translated (0.0f, -lift), colours::ground);
        }

    if (const int cut = dragged >= 0 ? dragged : pointed; cut > 0 && cut < count)
    {
        // Ground on one side only, like a good slicing knife: the hit to the right of the cut stays in full view.
        const float x = xOf (l->slices[(size_t) cut].start), bottom = area.getBottom() + 3.0f;
        juce::Path blade;
        blade.startNewSubPath (x + 1.0f, 0.0f);
        blade.lineTo (x + 1.0f, bottom);
        blade.lineTo (x - 0.5f, bottom);
        blade.lineTo (x - 1.0f, area.getY() + 3.0f);
        blade.lineTo (x - 7.0f, 0.0f);
        blade.closeSubPath();
        g.setColour (colours::carrot);
        g.fillPath (blade);
    }

    g.setFont (look.font (13.0f));
    float free = -1.0f;
    for (int i = 0; i < count; ++i)
    {
        const auto x = stripOf (i);
        const bool on = isLifted (i) && x.getStart() + 3.0f >= free;
        if (x.getStart() < free && ! on)                    // names only where they fit
            continue;
        const juce::String name = keyName (firstSliceKey + i);
        const float width = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), name);
        g.setColour (isLifted (i) ? colours::carrot : colours::quiet);
        g.drawText (name, juce::Rectangle<float> (x.getStart() + 1.0f, 0.0f, width + 4.0f, 17.0f), juce::Justification::centredLeft, false);
        free = x.getStart() + width + 7.0f;
        if (l->slices[(size_t) i].shape.reverse && x.getEnd() - free >= 9.0f)
        {
            juce::Path arrow;
            arrow.addTriangle (free, 8.5f, free + 7.0f, 4.5f, free + 7.0f, 12.5f);
            g.fillPath (arrow);
            free += 12.0f;
        }
    }
    drawPlayheads (g, area);
}

void Board::point (int cut)
{
    if (pointed != cut)
    {
        pointed = cut;
        setMouseCursor (cut >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    hint (cut >= 0 ? "Drag to move this cut. It jumps to hits, unless you hold Alt. Double-click to remove it."
                   : "Click to hear and select a slice. Shift-click to select several. Double-click to cut here.");
}

void Board::mouseMove (const juce::MouseEvent& e)
{
    point (cutAt (e.position.x));
}

void Board::mouseExit (const juce::MouseEvent&)
{
    if (dragged < 0)
        point (-1);
}

void Board::mouseDown (const juce::MouseEvent& e)
{
    if (session.loop() == nullptr || ! e.mods.isLeftButtonDown())
        return;
    if (const int cut = cutAt (e.position.x); cut >= 0)
    {
        dragged = cut;
        point (cut);
        session.hold (true);
        return;
    }
    const int slice = sliceAt (e.position.x);
    note.play (firstSliceKey + slice);
    if (onSelect)
        onSelect (slice, e.mods.isShiftDown());
}

void Board::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged >= 0 && e.mouseWasDraggedSinceMouseDown())
        session.moveCut (dragged, frameAt (e.position.x), e.mods.isAltDown() ? 0 : frameAt (strips().getX() + snapPixels));
}

void Board::mouseUp (const juce::MouseEvent& e)
{
    SliceView::mouseUp (e);
    if (dragged >= 0)
    {
        dragged = -1;
        session.hold (false);
        repaint();
    }
}

void Board::mouseDoubleClick (const juce::MouseEvent& e)
{
    // A third quick click is no second double-click.
    if (session.loop() == nullptr || e.getNumberOfClicks() != 2 || ! e.mods.isLeftButtonDown() || e.mods.isShiftDown())
        return;
    if (const int cut = cutAt (e.position.x); cut >= 0)
    {
        session.removeCut (cut);
        if (onSelect)
            onSelect (cut - 1, false);
    }
    else
        addCutAt (frameAt (e.position.x), frameAt (strips().getX() + snapPixels));
    point (cutAt (e.position.x));
}

//==============================================================================
CloseUp::CloseUp (Session& s, const Look& l, const Selection& what) : SliceView (s, l, what)
{
    setComponentID ("closeUp");
}

juce::Rectangle<float> CloseUp::middle() const
{
    return getLocalBounds().toFloat().withSizeKeepingCentre ((float) getWidth() - 2.0f * 224.0f, (float) getHeight());
}

juce::Rectangle<float> CloseUp::side (int which) const
{
    const auto all = getLocalBounds().toFloat();
    return which < 0 ? all.withWidth (216.0f) : all.withTrimmedLeft (all.getWidth() - 216.0f);
}

const Slice* CloseUp::slice (const Loop* loop, int beside) const
{
    const int i = selection.focus + beside;
    return loop != nullptr && i >= 0 && i < (int) loop->slices.size() ? &loop->slices[(size_t) i] : nullptr;
}

double CloseUp::seconds() const
{
    const auto l = session.loop();
    const Slice* s = slice (l.get());
    return s != nullptr ? juce::jmax (1, s->end - s->start) / l->sample->audio.sampleRate : 1.0;
}

int CloseUp::xOfPlayhead (int frame) const
{
    const auto l = session.loop();
    const Slice* s = slice (l.get());
    if (s == nullptr || frame < s->start || frame >= s->end)
        return -1;
    const auto area = envelopeArea();
    return (int) (area.getX() + area.getWidth() * (float) (frame - s->start) / (float) (s->end - s->start));
}

std::optional<juce::Point<float>> CloseUp::placeOf (Grip grip) const
{
    const Shape s = shape();
    const double length = seconds(), end = s.attack + s.decay;
    auto on = [&, area = envelopeArea()] (double t)
    {
        return juce::Point<float> (area.getX() + area.getWidth() * (float) (t / length), area.getBottom() - area.getHeight() * (float) s.gainAt (t));
    };
    // Bending needs a line that is long enough to take hold of.
    auto between = [&] (double from, double to) -> std::optional<juce::Point<float>>
    {
        to = juce::jmin (to, length);
        if ((to - from) / length * envelopeArea().getWidth() < 36.0)
            return {};
        return on (0.5 * (from + to));
    };
    switch (grip)
    {
        case Grip::attack:      return on (juce::jmin ((double) s.attack, length));
        case Grip::decay:       return on (s.decay > 0.0f ? juce::jmin (end, length) : length);
        case Grip::attackCurve: return s.attack > 0.0f ? between (0.0, s.attack) : std::nullopt;
        case Grip::decayCurve:  return s.decay > 0.0f ? between (s.attack, end) : std::nullopt;
        case Grip::none:        break;
    }
    return {};
}

/** Under the sound, where the envelope never goes. */
static juce::Rectangle<float> nameLine (juce::Rectangle<float> area) { return area.withTrimmedTop (area.getHeight() - 15.0f).reduced (10.0f, 0.0f); }

void CloseUp::paint (juce::Graphics& g)
{
    g.fillAll (colours::ground);
    const auto l = session.loop();
    const Slice* s = slice (l.get());
    if (s == nullptr)
        return;
    const float pixels = g.getInternalContext().getPhysicalPixelScaleFactor();

    for (const int which : { -1, 1 })
    {
        const auto area = side (which);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (area, 3.0f);
        if (const Slice* n = slice (l.get(), which))
        {
            const auto inside = area.reduced (6.0f, 16.0f);
            WaveImage& wave = waves[which < 0 ? 0 : 2];
            wave.prepare (*l, n->start, n->end, inside, pixels);
            wave.paint (g, inside, colours::wave.withAlpha (0.4f));
            g.setColour (colours::quiet);
            g.setFont (look.font (13.0f));
            g.drawText (keyName (firstSliceKey + selection.focus + which), nameLine (area), juce::Justification::centredLeft);
        }
    }

    const auto area = middle(), envelope = envelopeArea();
    g.setColour (colours::plate);
    g.fillRect (area);
    g.setColour (colours::face);
    g.fillRect (area.withHeight (3.0f));
    waves[1].prepare (*l, s->start, s->end, envelope, pixels);
    waves[1].paint (g, envelope, colours::carrot);

    juce::Path line;
    const Shape now = shape();
    for (float x = envelope.getX(); ; x = juce::jmin (envelope.getRight(), x + 1.0f))
    {
        const float y = envelope.getBottom() - envelope.getHeight() * (float) now.gainAt ((x - envelope.getX()) / envelope.getWidth() * seconds());
        if (x <= envelope.getX())
            line.startNewSubPath (x, now.attack > 0.0f ? envelope.getBottom() : y);
        line.lineTo (x, y);
        if (x >= envelope.getRight())
            break;
    }
    g.setColour (colours::text);
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));

    drawPlayheads (g, area.withTrimmedTop (3.0f));

    const Grip held = dragged != Grip::none ? dragged : pointed;
    for (const Grip grip : { Grip::attackCurve, Grip::decayCurve, Grip::decay, Grip::attack })
        if (const auto place = placeOf (grip))
        {
            const bool curve = grip == Grip::attackCurve || grip == Grip::decayCurve;
            const float size = (curve ? 11.0f : 13.0f) + (grip == held ? 3.0f : 0.0f);
            const auto dot = juce::Rectangle<float> (size, size).withCentre (*place);
            g.setColour (curve ? colours::ground : colours::text);
            g.fillEllipse (dot);
            g.setColour (curve ? colours::text : colours::ground);
            g.drawEllipse (dot, curve ? 2.0f : 1.5f);
        }

    const int more = (int) selection.slices.size();
    g.setColour (colours::text);
    g.setFont (look.font (13.0f, true));
    g.drawText (selection.all ? juce::String ("All slices") : more > 1 ? juce::String (more) + " slices" : keyName (firstSliceKey + selection.focus),
                nameLine (area), juce::Justification::centredLeft);
}

CloseUp::Grip CloseUp::gripAt (juce::Point<float> p) const
{
    if (session.loop() == nullptr)
        return Grip::none;
    Grip best = Grip::none;
    float off = gripReach;
    for (const Grip grip : { Grip::attack, Grip::decay, Grip::decayCurve, Grip::attackCurve })
        if (const auto place = placeOf (grip); place && place->getDistanceFrom (p) < off)
        {
            best = grip;
            off = place->getDistanceFrom (p);
        }
    if (best != Grip::none)
        return best;

    // Anywhere on the line bends it.
    const auto area = envelopeArea();
    if (! area.expanded (lineReach).contains (p))
        return Grip::none;
    const Shape s = shape();
    const double length = seconds();
    for (float x = juce::jmax (area.getX(), p.x - lineReach); x <= juce::jmin (area.getRight(), p.x + lineReach); x += 0.25f)
    {
        const double t = (x - area.getX()) / area.getWidth() * length;
        const float y = area.getBottom() - area.getHeight() * (float) s.gainAt (t);
        if (p.getDistanceFrom ({ x, y }) > lineReach)
            continue;
        const Grip bend = t < s.attack ? Grip::attackCurve : s.decay > 0.0f && t < s.attack + s.decay ? Grip::decayCurve : Grip::none;
        if (bend != Grip::none && placeOf (bend))
            return bend;
    }
    return Grip::none;
}

void CloseUp::point (Grip grip)
{
    if (pointed != grip)
    {
        pointed = grip;
        setMouseCursor (grip == Grip::none ? juce::MouseCursor::NormalCursor
                      : grip == Grip::attack || grip == Grip::decay ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
        repaint();
    }
    switch (grip)
    {
        case Grip::attack:      hint ("Attack: drag to the right to fade in. Double-click for none."); break;
        case Grip::decay:       hint ("Decay: drag to the left to fade out sooner. Double-click for none."); break;
        case Grip::attackCurve:
        case Grip::decayCurve:  hint ("Drag up or down to bend the line. Double-click for the standard bend."); break;
        case Grip::none:        hint ("Click to hear the slice. Drag its white dots to fade it in and out. Double-click to cut here."); break;
    }
}

void CloseUp::mouseMove (const juce::MouseEvent& e)
{
    point (gripAt (e.position));
    if (pointed == Grip::none && ! middle().contains (e.position))
        hint ("Click to go to this slice.");
}

void CloseUp::mouseExit (const juce::MouseEvent&)
{
    if (dragged == Grip::none)
        point (Grip::none);
}

void CloseUp::mouseDown (const juce::MouseEvent& e)
{
    const auto l = session.loop();
    if (l == nullptr || ! e.mods.isLeftButtonDown())
        return;

    for (const int which : { -1, 1 })
        if (side (which).contains (e.position))
        {
            if (const int next = selection.focus + which; slice (l.get(), which) != nullptr)
            {
                note.play (firstSliceKey + next);
                if (onSelect)
                    onSelect (next, e.mods.isShiftDown());
            }
            return;
        }

    const Grip grip = gripAt (e.position);
    if (grip == Grip::none)
    {
        if (middle().contains (e.position))
            note.play (firstSliceKey + selection.focus);
        return;
    }
    dragged = grip;
    point (grip);
    session.hold (true);

    const Shape s = shape();
    const auto area = envelopeArea();
    const double t = (e.position.x - area.getX()) / area.getWidth() * seconds();
    offset = grip == Grip::attack || grip == Grip::decay ? *placeOf (grip) - e.position : juce::Point<float>();
    along = juce::jlimit (0.03, 0.97, grip == Grip::attackCurve ? t / s.attack : grip == Grip::decayCurve ? (t - s.attack) / s.decay : 0.5);
    // Takes the line where it is, not where the mouse is, so that it doesn't jump.
    if (grip == Grip::attackCurve || grip == Grip::decayCurve)
    {
        const double gain = grip == Grip::attackCurve ? Shape::bend (along, s.attackCurve) : 1.0 - Shape::bend (along, s.decayCurve);
        offset.y = area.getBottom() - area.getHeight() * (float) gain - e.position.y;
    }
}

void CloseUp::mouseDrag (const juce::MouseEvent& e)
{
    if (dragged != Grip::none && e.mouseWasDraggedSinceMouseDown())
        change (dragged, e.position + offset);
}

void CloseUp::change (Grip grip, juce::Point<float> p)
{
    const auto area = envelopeArea();
    const double length = seconds(), t = juce::jlimit (0.0, 1.0, (double) (p.x - area.getX()) / area.getWidth()) * length;
    const auto target = selection.target();
    if (grip == Grip::attack)
        session.setAttack (target, (float) (t < 0.0005 ? 0.0 : t));
    else if (grip == Grip::decay)
        session.setDecay (target, p.x >= area.getRight() - 1.0f ? 0.0f : juce::jmax (Shape::shortestDecay, (float) t - shape().attack));
    else
    {
        // The bend that takes the line through the mouse. More of it always means a higher value.
        double gain = juce::jlimit (0.0, 1.0, (double) (area.getBottom() - p.y) / area.getHeight());
        if (grip == Grip::decayCurve)
            gain = 1.0 - gain;
        double low = -1.0, high = 1.0;
        for (int i = 0; i < 24; ++i)
        {
            const double half = 0.5 * (low + high);
            (Shape::bend (along, half) < gain ? low : high) = half;
        }
        if (grip == Grip::attackCurve)
            session.setAttackCurve (target, (float) low);
        else
            session.setDecayCurve (target, (float) low);
    }
}

void CloseUp::mouseUp (const juce::MouseEvent& e)
{
    SliceView::mouseUp (e);
    if (dragged != Grip::none)
    {
        dragged = Grip::none;
        session.hold (false);
        repaint();
    }
}

void CloseUp::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto l = session.loop();
    const Slice* s = slice (l.get());
    if (s == nullptr || e.getNumberOfClicks() != 2 || ! e.mods.isLeftButtonDown() || ! middle().contains (e.position))
        return;
    const auto target = selection.target();
    switch (gripAt (e.position))
    {
        case Grip::attack:      session.setAttack (target, 0.0f); break;
        case Grip::decay:       session.setDecay (target, 0.0f); break;
        case Grip::attackCurve: session.setAttackCurve (target, Shape().attackCurve); break;
        case Grip::decayCurve:  session.setDecayCurve (target, Shape().decayCurve); break;
        case Grip::none:
        {
            const auto area = envelopeArea();
            const double perPixel = (s->end - s->start) / (double) area.getWidth();
            int frame = juce::roundToInt ((e.position.x - area.getX()) * perPixel);
            frame = s->shape.reverse ? s->end - frame : s->start + frame;
            addCutAt (frame, juce::roundToInt (snapPixels * perPixel));
            break;
        }
    }
    point (gripAt (e.position));
}

} // namespace julienne
