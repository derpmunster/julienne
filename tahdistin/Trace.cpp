#include "Trace.h"

namespace julienne::tahdistin
{

static constexpr double closest = 0.0004;               // seconds in a pixel

Trace::Trace (Session& s, const CaseLook& l) : session (s), look (l)
{
    setComponentID ("trace");
    setOpaque (true);
    setWantsKeyboardFocus (true);
}

double Trace::lengthSeconds() const
{
    if (session.source() == nullptr)
        return 16.0;                            // of empty paper
    const double all = leadSeconds + session.cuts().length() / session.source()->audio->sampleRate;
    const AudioData* const a = session.heard();
    return juce::jmax (0.1, a != nullptr && session.isShown() ? a->frames / a->sampleRate : all);
}

void Trace::keepInside()
{
    const double width = juce::jmax (1, getWidth()), whole = lengthSeconds() / width;
    if (wide || perPixel >= whole)
    {
        perPixel = whole;
        left = 0.0;
        wide = true;
        return;
    }
    perPixel = juce::jmax (closest, perPixel);
    left = juce::jlimit (0.0, juce::jmax (0.0, lengthSeconds() - width * perPixel), left);
}

void Trace::showAll()
{
    wide = true;
    keepInside();
    repaint();
}

void Trace::show (double from, double length)
{
    perPixel = length / juce::jmax (1, getWidth());
    left = from;
    wide = false;
    keepInside();
    repaint();
}

void Trace::zoom (double factor, float x)
{
    const double at = timeAt (x);
    perPixel = juce::jmax (closest, perPixel * factor);
    wide = false;
    left = at - x * perPixel;
    keepInside();
    repaint();
}

void Trace::refresh()
{
    const auto now = session.source();
    if (now != source)
    {
        source = now;
        selected = {};
        place = 0.0;
        wide = true;
    }
    if (const auto o = session.outcome(); o != nullptr && ! o->recordedPeaks->all.empty())
    {
        loudest = 0.01f;
        for (const auto& [low, high] : o->recordedPeaks->all)
            loudest = juce::jmax (loudest, high, -low);
    }
    const int length = session.cuts().length();
    select ({ juce::jmin (selected.from, length), juce::jmin (selected.to, length) });
    place = juce::jlimit (0.0, lengthSeconds(), place);
    keepInside();
    setMouseCursor (now == nullptr && ! session.isRecording() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::IBeamCursor);
    help = (now == nullptr ? "Up to half an hour of anything: " + juce::String (Session::extensions().contains ("m4a") ? "WAV, AIFF, MP3, M4A, FLAC or OGG." : "WAV, AIFF, MP3, FLAC or OGG.")
                                : "Drag to select, double-click for a phrase or a gap. The wheel zooms. Alt ignores the beats.");
    setHelpText (help);
    if (! session.isRecording())
        levels.clear();
    repaint();
}

void Trace::select (Selection s)
{
    if (s == selected)
        return;
    selected = s;
    repaint();
    if (onSelect)
        onSelect();
}

void Trace::showPlaying()
{
    if (session.isRecording())
    {
        if (session.player.recording() == Player::Recording::on)
            levels.push_back (session.player.inputLevel());
        repaint();
        return;
    }
    const double now = session.source() != nullptr ? session.player.position() : -1.0;
    if (juce::exactlyEqual (now, playhead))
        return;
    auto line = [this] (double t) { if (t >= 0.0) repaint ((int) xOf (t) - 3, 0, 7, getHeight()); };
    auto small = [this] (double t) { if (t >= 0.0) repaint ((int) (t / lengthSeconds() * overviewArea().getWidth()) - 3, getHeight() - overview, 7, overview); };
    line (playhead);
    small (playhead);
    playhead = now;
    // Turn the page, but not under the mouse.
    if (now >= 0.0 && now < lengthSeconds() && ! wide && drag == Drag::none && (xOf (now) < 0.0f || xOf (now) > (float) getWidth()))
    {
        left = now - 0.05 * getWidth() * perPixel;
        keepInside();
        repaint();
    }
    line (now);
    small (now);
}

//==============================================================================
int Trace::snapped (float x, bool freely) const
{
    const int length = session.cuts().length();
    const double seconds = timeAt (x);
    const int frame = session.toTake (seconds);
    if (freely)
        return frame;
    if (std::abs (xOf (session.toHeard (0)) - x) < 8.0f)
        return 0;
    if (std::abs (xOf (session.toHeard (length)) - x) < 8.0f)
        return length;
    const auto o = session.outcome();
    if (o == nullptr || ! o->sure || ! session.isShown() || o->correction.bpm <= 0.0)
        return frame;
    const Pulse& pulse = session.pulse();
    const double beat = pulse.beat, grid = pulse.timeOf (std::round (pulse.beatAt (seconds)));
    if (std::abs (xOf (grid) - x) > 8.0f)
        return frame;
    // A strum rarely begins on the beat to the sample. A cut goes right before it, not through it.
    double at = grid, nearest = 0.15 * beat;
    if (session.isOn (settingOn) && ! session.compares())
    {
        for (const double s : o->strums)
            if (std::abs (s - grid) < nearest)
            {
                nearest = std::abs (s - grid);
                at = s;
            }
    }
    else
        for (const auto& m : o->correction.moves)
            if (std::abs (m.from - grid) < nearest)
            {
                nearest = std::abs (m.from - grid);
                at = m.from;
            }
    return juce::jlimit (0, length, session.toTake (at) - juce::roundToInt (0.004 * session.source()->audio->sampleRate));
}

void Trace::mouseDown (const juce::MouseEvent& e)
{
    drag = Drag::none;
    moved = false;
    if (! e.mods.isLeftButtonDown() || session.isRecording())
        return;
    if (session.source() == nullptr)
    {
        drag = Drag::empty;
        return;
    }
    grabKeyboardFocus();
    if (overviewArea().contains (e.getPosition()))
    {
        drag = Drag::overview;
        mouseDrag (e);
        return;
    }
    if (! session.isShown())
        return;                                         // still cutting: places can't be trusted for a moment
    if (const int which = takeAt (e.position); which >= 0 && onTake)
        return onTake (which);
    drag = Drag::select;
    if (const int handle = handleAt (e.position); handle != 0)
    {
        anchor = handle < 0 ? selected.to : selected.from;
        moved = true;
        return;
    }
    if (e.mods.isShiftDown() && selected.any())         // the nearer end follows
    {
        const double at = timeAt (e.position.x);
        anchor = std::abs (session.toHeard (selected.from) - at) < std::abs (session.toHeard (selected.to) - at) ? selected.to : selected.from;
        moved = true;
        mouseDrag (e);
    }
    else
        anchor = snapped (e.position.x, e.mods.isAltDown());
}

void Trace::mouseDrag (const juce::MouseEvent& e)
{
    if (drag == Drag::overview)
    {
        if (! wide)
        {
            left = (double) e.position.x / overviewArea().getWidth() * lengthSeconds() - 0.5 * getWidth() * perPixel;
            keepInside();
            repaint();
        }
        return;
    }
    if (drag != Drag::select || (! moved && e.getDistanceFromDragStart() < 4))
        return;
    moved = true;
    if (! wide && (e.x < 0 || e.x > getWidth()))
    {
        left += (e.x < 0 ? e.x : e.x - getWidth()) * perPixel * 0.3;
        keepInside();
        repaint();
    }
    const int to = snapped (juce::jlimit (0.0f, (float) getWidth(), e.position.x), e.mods.isAltDown());
    select ({ juce::jmin (anchor, to), juce::jmax (anchor, to) });
}

int Trace::handleAt (juce::Point<float> p) const
{
    if (! selected.any() || ! session.isShown() || session.source() == nullptr || p.y >= (float) paperArea().getBottom())
        return 0;
    const float a = std::abs (xOf (session.toHeard (selected.from)) - p.x), b = std::abs (xOf (session.toHeard (selected.to)) - p.x);
    return juce::jmin (a, b) > 9.0f ? 0 : a < b ? -1 : 1;
}

int Trace::takeAt (juce::Point<float> p) const
{
    const FoundTakes* const found = session.takes();
    if (found == nullptr || p.y < (float) ruler || p.y >= (float) (ruler + strip))
        return -1;
    for (int i = 0; i < (int) found->parts.size(); ++i)
        if (const Selection s = session.placeOfTake (i); s.any() && p.x >= xOf (session.toHeard (s.from)) && p.x < xOf (session.toHeard (s.to)))
            return i;
    return -1;
}

/** Above the trace, as long as all takes are there: which part is which take. */
void Trace::drawTakes (juce::Graphics& g) const
{
    const FoundTakes* const found = session.takes();
    if (found == nullptr)
        return;
    g.setFont (look.type (16.0f, true));
    for (int i = 0; i < (int) found->parts.size(); ++i)
    {
        const Selection s = session.placeOfTake (i);
        if (! s.any())
            return;
        const float a = xOf (session.toHeard (s.from)), b = xOf (session.toHeard (s.to));
        if (b < 0.0f || a > (float) getWidth())
            continue;
        const bool whole = found->takes.all[(size_t) i].kind == guitar::FoundTake::Kind::whole, chosen = i == take;
        const auto area = juce::Rectangle<float>::leftTopRightBottom (a + 1.0f, (float) ruler + 1.0f, juce::jmax (a + 4.0f, b - 1.0f), (float) (ruler + strip) - 1.0f);
        g.setColour (chosen ? ink::pace : whole ? ink::lit : ink::titanium);
        g.fillRoundedRectangle (area, 5.0f);
        g.setColour (chosen ? ink::pace : ink::etched);
        g.drawRoundedRectangle (area.reduced (0.5f), 4.5f, 1.2f);
        const juce::String name (i + 1);
        const auto seen = area.getIntersection (getLocalBounds().toFloat());        // its name stays in view
        if (CaseLook::widthOf (g.getCurrentFont(), name) < seen.getWidth() - 2.0f)
        {
            g.setColour (chosen ? juce::Colours::white : ink::text);
            g.drawText (name, seen, juce::Justification::centred, false);
        }
    }
}

//==============================================================================
static juce::String lengthOf (double seconds)
{
    const int whole = juce::roundToInt (seconds);
    return whole >= 60 ? juce::String (whole / 60) + ":" + juce::String (whole % 60).paddedLeft ('0', 2) : (seconds < 9.95 ? juce::String (seconds, 1) : juce::String (whole)) + " s";
}

std::vector<Trace::Mark> Trace::marks() const
{
    if (session.source() == nullptr || ! session.isShown())
        return {};
    std::vector<Change> all = session.changesMade();
    std::stable_sort (all.begin(), all.end(), [] (const Change& a, const Change& b) { return a.from < b.from; });
    std::vector<Mark> out;
    const float broad = (float) getWidth(), y = (float) (ruler + strip) + 2.0f;     // under the names of the takes, and clear of the buttons for a selection
    const juce::Font font = look.type (16.0f, true);
    for (const Change& c : all)
    {
        Mark m { c, xOf (session.toHeard (c.from)), xOf (session.toHeard (c.to)), {}, {} };
        if (m.to < -2.0f || m.from > broad + 2.0f)
            continue;
        const double cut = c.removed / session.source()->audio->sampleRate;
        switch (c.kind)
        {
            case Change::Kind::cut:      m.name = cut >= 0.05 ? "Cut " + lengthOf (cut) : juce::String ("Cut"); break;
            case Change::Kind::silence:  m.name = "Silenced"; break;
            case Change::Kind::fadeIn:   m.name = "Fade in"; break;
            case Change::Kind::fadeOut:  m.name = "Fade out"; break;
            case Change::Kind::asPlayed: m.name = "As played"; break;
        }
        if (c.kind == Change::Kind::cut)
            m.from = m.to = juce::jlimit (1.0f, broad - 1.0f, m.from);          // also the one at the very end is seen
        out.push_back (std::move (m));
    }

    // What is gone can't be seen otherwise, so cuts get their labels first. Each may move aside, but touches what it belongs to.
    std::vector<juce::Range<float>> taken;
    for (const bool cuts : { true, false })
        for (Mark& m : out)
            if ((m.change.kind == Change::Kind::cut) == cuts && (float) taken.size() * 40.0f < broad)
            {
                const float w = CaseLook::widthOf (font, m.name) + 14.0f, a = juce::jmax (0.0f, m.from), b = juce::jmin (broad, m.to);
                const auto fits = [&] (float x)
                {
                    const juce::Range<float> here (x, x + w);
                    return x >= 2.0f && x + w <= broad - 2.0f && x <= b + 1.0f && x + w >= a - 1.0f
                        && std::none_of (taken.begin(), taken.end(), [&] (const auto& t) { return t.intersects (here.expanded (3.0f)); });
                };
                const float best = juce::jlimit (2.0f, juce::jmax (2.0f, broad - w - 2.0f), 0.5f * (a + b - w));
                for (float aside = 0.0f; aside <= 0.5f * (w + b - a) && m.label.isEmpty(); aside += 4.0f)
                    for (const float x : { best + aside, best - aside })
                        if (fits (x))
                        {
                            m.label = { x, y, w, 21.0f };
                            taken.push_back ({ x, x + w });
                            break;
                        }
            }
    return out;
}

/** Lines and tints go under the trace, labels over it. */
void Trace::drawMarks (juce::Graphics& g, bool labels) const
{
    const float bottom = (float) paperArea().getBottom();
    g.setFont (look.type (16.0f, true));
    for (const Mark& m : marks())
    {
        const bool cut = m.change.kind == Change::Kind::cut;
        if (! labels)
        {
            if (cut)
            {
                const float dashes[] { 6.0f, 4.0f };
                g.setColour (ink::changed);
                g.drawDashedLine ({ m.from, (float) ruler, m.from, bottom }, dashes, 2, 2.0f);
            }
            else
            {
                g.setColour (ink::changed.withAlpha (0.13f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (m.from, (float) ruler, m.to, bottom));
            }
            continue;
        }
        g.setColour (ink::changed);
        if (! cut)
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (m.from, bottom - 3.0f, juce::jmax (m.from + 2.0f, m.to), bottom));
        if (! m.label.isEmpty())
        {
            g.fillRoundedRectangle (m.label, 5.0f);
            g.setColour (juce::Colours::white);
            g.drawText (m.name, m.label, juce::Justification::centred, false);
        }
        else if (cut)
        {
            juce::Path notch;
            notch.addTriangle (m.from - 6.0f, bottom, m.from + 6.0f, bottom, m.from, bottom - 10.0f);
            g.fillPath (notch);
        }
    }
}

juce::String Trace::aboutMark (const Mark& m) const
{
    const juce::String undo = " Undo takes back your latest change.";
    switch (m.change.kind)
    {
        case Change::Kind::silence:  return "This part is silenced." + undo;
        case Change::Kind::fadeIn:   return "This part fades in." + undo;
        case Change::Kind::fadeOut:  return "This part fades out." + undo;
        case Change::Kind::asPlayed: return "Quantize leaves this part as you played it. Select it and press Leave as played to change that.";
        case Change::Kind::cut:      break;
    }
    const double cut = m.change.removed / session.source()->audio->sampleRate;
    return (cut >= 0.05 ? lengthOf (cut) + " of the recording was cut " : juce::String ("A moment of the recording was cut "))
         + (m.change.from == 0 ? "from the beginning." : m.change.from == session.cuts().length() ? "from the end." : "out here.") + undo;
}

void Trace::setHelp (const juce::String& ofMark) { setHelpText (ofMark.isNotEmpty() ? ofMark : help); }

void Trace::mouseMove (const juce::MouseEvent& e)
{
    juce::String about;
    if (e.y > ruler && e.y < paperArea().getBottom() && ! session.isRecording())
        for (const Mark& m : marks())
            if (m.label.contains (e.position) || (e.position.x >= m.from - 4.0f && e.position.x <= m.to + 4.0f))
            {
                about = aboutMark (m);
                if (m.label.contains (e.position))
                    break;
            }
    setHelp (about);
    if (session.source() != nullptr && ! session.isRecording())
        setMouseCursor (takeAt (e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : handleAt (e.position) != 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::IBeamCursor);
}

void Trace::mouseUp (const juce::MouseEvent& e)
{
    const Drag was = std::exchange (drag, Drag::none);
    if (was == Drag::empty && contains (e.getPosition()) && onClick)
        onClick();
    if (was == Drag::select && ! moved && e.getNumberOfClicks() == 1)
    {
        select ({});
        place = juce::jlimit (0.0, lengthSeconds(), timeAt (e.position.x));
        repaint();
        if (onPlace)
            onPlace (place);
    }
}

void Trace::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown() || ! session.isShown() || session.isRecording())
        return;
    if (overviewArea().contains (e.getPosition()))
        showAll();
    else
        select (session.stretchAt (session.toTake (timeAt (e.position.x))));
    drag = Drag::none;
}

void Trace::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (session.source() == nullptr || session.isRecording())
        return;
    const bool sideways = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) || e.mods.isShiftDown();
    if (sideways)
    {
        const float by = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        left -= by * getWidth() * perPixel * 0.6;
        keepInside();
        repaint();
    }
    else
        zoom (std::exp2 (-2.0 * wheel.deltaY), e.position.x);
}

void Trace::mouseMagnify (const juce::MouseEvent& e, float factor)
{
    if (session.source() != nullptr && factor > 0.0f)
        zoom (1.0 / factor, e.position.x);
}

bool Trace::keyPressed (const juce::KeyPress& k)
{
    return onKey && onKey (k);
}

//==============================================================================
void Trace::drawPaper (juce::Graphics& g, juce::Rectangle<int> area) const
{
    g.setColour (ink::paper);
    g.fillRect (area);
    const auto o = session.outcome();
    const bool counted = o != nullptr && o->correction.bpm > 0.0 && ! session.isRecording();      // also a count that is only suggested
    const Pulse seconds { leadSeconds, 1.0, {}, 0 };                                     // as long as there is no count
    const Pulse& pulse = counted ? session.pulse() : seconds;
    const double beat = pulse.beat;
    const double px = beat / perPixel;
    const int apart = px * 5.0 < 28.0 ? 10 : px < 28.0 ? 5 : 1;                             // seconds
    const int inBar = counted ? juce::jmax (1, juce::roundToInt (o->correction.beatsInBar)) : apart;
    const auto clip = g.getClipBounds();

    // From the smallest squares to the bars; what would be too close together is left out.
    auto lines = [&] (double each, juce::Colour c, float width)     // in beats
    {
        if (each * px < 6.0)
            return;
        g.setColour (c);
        const auto first = (long) std::floor (pulse.beatAt (timeAt ((float) clip.getX() - 2.0f)) / each);
        for (long n = first; ; ++n)
        {
            const float x = xOf (pulse.timeOf ((double) n * each));
            if (x > (float) clip.getRight() + 2.0f)
                break;
            g.fillRect (x - 0.5f * width, (float) area.getY(), width, (float) area.getHeight());
        }
    };
    const float high = (float) (area.getHeight() - ruler) / 6.0f, top = (float) (area.getY() + ruler);
    g.setColour (ink::square);
    for (int i = 0; i < 6 * 4; ++i)
        if (i % 4 != 0)
            g.fillRect ((float) clip.getX(), top + (float) i * high / 4.0f, (float) clip.getWidth(), 1.0f);
    lines (0.25, ink::square, 1.0f);
    g.setColour (ink::line);
    for (int i = 0; i <= 6; ++i)
        g.fillRect ((float) clip.getX(), top + (float) i * high, (float) clip.getWidth(), 1.0f);
    lines (1.0, counted ? ink::beat : px >= 28.0 ? ink::line : ink::square, counted ? 1.3f : 1.0f);
    lines (inBar, counted ? ink::bar : ink::line, counted ? (inBar * px < 14.0 ? 1.0f : 2.4f) : 1.0f);

    // Bars are numbered as in the song, and seconds as long as there is no count.
    g.setFont (look.type (16.0f));
    const double each = inBar;
    long step = 1;
    while ((double) step * each * px < 58.0)
        step *= 2;
    for (long n = (long) std::floor (pulse.beatAt (timeAt (0.0f)) / each / (double) step) * step; ; n += step)
    {
        const float x = xOf (pulse.timeOf ((double) n * each));
        if (x > (float) getWidth())
            break;
        const long number = counted ? n + session.startBar() : n;
        if (session.source() == nullptr || (counted ? number < 1 : number < 0))
            continue;
        const long at = number * apart;
        const juce::String text = counted ? juce::String (number) : juce::String (at / 60) + ":" + juce::String (at % 60).paddedLeft ('0', 2);
        const float broad = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text);
        g.setColour (ink::paper);
        g.fillRect (x + 2.0f, (float) area.getY() + 1.0f, broad + 6.0f, (float) ruler - 3.0f);
        g.setColour (counted ? ink::text : ink::quiet);
        g.drawText (text, juce::Rectangle<float> (x + 5.0f, (float) area.getY(), broad + 4.0f, (float) ruler), juce::Justification::centredLeft);
    }
}

void Trace::drawTrace (juce::Graphics& g, juce::Rectangle<int> area, double from, double each) const
{
    const AudioData* const a = session.heard();
    const Peaks* const peaks = session.picture();
    if (a == nullptr || peaks == nullptr)
        return;
    const auto clip = g.getClipBounds().getIntersection (area);
    const float middle = (float) area.getCentreY(), size = 0.46f * (float) area.getHeight() / loudest;
    const float fine = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor()), width = 1.0f / fine;
    const double frames = each * a->sampleRate / fine;              // in a column
    juce::RectangleList<float> columns;
    float lastLow = middle, lastHigh = middle;
    bool any = false;
    for (int i = (int) ((float) (clip.getX() - area.getX()) * fine) - 1; i <= (int) ((float) (clip.getRight() - area.getX()) * fine) + 1; ++i)
    {
        const double start = from * a->sampleRate + i * frames;
        const int one = juce::jmax (0, (int) std::floor (start)), two = juce::jmin (a->frames, juce::jmax (one + 1, (int) std::floor (start + frames)));
        if (start < 0.0 || one >= two)
            continue;
        float low = 1.0e9f, high = -1.0e9f;
        if (frames < 2.0 * Peaks::step)
        {
            for (int n = one; n < two; ++n)
            {
                const float x = 0.5f * (a->at (0, n) + a->at (1, n));
                low = juce::jmin (low, x);
                high = juce::jmax (high, x);
            }
        }
        else
            for (int k = one / Peaks::step; k <= (two - 1) / Peaks::step && k < (int) peaks->all.size(); ++k)
            {
                low = juce::jmin (low, peaks->all[(size_t) k].first);
                high = juce::jmax (high, peaks->all[(size_t) k].second);
            }
        // A line has some width, and goes on where the last column was.
        float y1 = middle - high * size - 0.6f, y2 = middle - low * size + 0.6f;
        const float hereLow = y2, hereHigh = y1;
        if (any)
        {
            y1 = juce::jmin (y1, lastLow);
            y2 = juce::jmax (y2, lastHigh);
        }
        lastLow = hereLow;
        lastHigh = hereHigh;
        any = true;
        columns.addWithoutMerging ({ (float) area.getX() + (float) i * width, y1, width, y2 - y1 });
    }
    g.setColour (ink::text);
    g.fillRectList (columns);
}

void Trace::drawEmpty (juce::Graphics& g) const
{
    const auto area = getLocalBounds().toFloat();
    // One heartbeat, then a flat line that waits for a take.
    const float line = area.getCentreY() - 42.0f, left1 = area.getCentreX() - 150.0f;
    juce::Path p = heartbeat ({ left1, line - 63.0f, 120.0f, 90.0f });
    p.startNewSubPath (0.0f, line);
    p.lineTo (left1, line);
    p.startNewSubPath (left1 + 120.0f, line);
    p.lineTo (area.getRight(), line);
    g.setColour (ink::text);
    g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));

    auto text = getLocalBounds().withTop ((int) line + 34);
    g.setFont (look.type (30.0f, true));
    g.drawText (session.isLoading() ? "Loading" : "Drop a recording here", text.removeFromTop (34), juce::Justification::centred);
    if (! session.isLoading())
    {
        g.setColour (ink::quiet);
        g.setFont (look.type (19.0f));
        g.drawText ("From your phone or your computer. Or click to choose a file, or press Record and play.", text.removeFromTop (24), juce::Justification::centred);
    }
}

void Trace::drawRecording (juce::Graphics& g) const
{
    const auto area = getLocalBounds();
    const float line = (float) area.getCentreY();
    const bool waiting = session.player.recording() == Player::Recording::waiting;
    // The newest at the pen, a little before the right edge.
    const float pen = (float) area.getWidth() * 0.86f, each = 3.0f;
    juce::Path p;
    p.startNewSubPath (pen, line);
    for (size_t i = 0; i < levels.size() && (float) i * each < pen; ++i)
    {
        const float loud = juce::jmin (1.0f, levels[levels.size() - 1 - i]);
        p.lineTo (pen - (float) i * each, line - (i % 2 == 0 ? 1.0f : -0.6f) * std::sqrt (loud) * 0.36f * (float) area.getHeight());
    }
    if ((float) levels.size() * each < pen)
    {
        p.lineTo (pen - (float) levels.size() * each, line);
        p.lineTo (0.0f, line);
    }
    g.setColour (ink::text);
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
    g.setColour (ink::record);
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre ({ pen, line }));

    g.setFont (look.type (28.0f, true));
    const double t = session.recordedSeconds();
    g.drawText (waiting ? juce::String ("Waiting for the song") : juce::String ((int) t / 60) + ":" + juce::String ((int) t % 60).paddedLeft ('0', 2),
                area.withHeight (74).withTrimmedTop (34), juce::Justification::centred);
    g.setColour (ink::quiet);
    g.setFont (look.type (19.0f));
    g.drawText (waiting ? "Press play in FL Studio and the recording starts with it."
                        : session.player.recordedFrom() >= 0.0 ? "It ends when the song stops, or when you press Stop." : "Press Stop when you are done.",
                area.withTop (72).withHeight (26), juce::Justification::centred);
}

void Trace::paint (juce::Graphics& g)
{
    g.setColour (ink::control);
    g.fillRect (getLocalBounds().removeFromBottom (overview));
    drawPaper (g, getLocalBounds().withTrimmedBottom (overview));
    if (session.isRecording())
        return drawRecording (g);
    if (session.source() == nullptr)
        return drawEmpty (g);

    const auto area = paperArea();
    const auto o = session.outcome();
    const bool trusted = session.isShown();
    const float top = (float) area.getY(), bottom = (float) area.getBottom();

    if (selected.any() && trusted)
    {
        const float a = xOf (session.toHeard (selected.from)), b = xOf (session.toHeard (selected.to));
        g.setColour (ink::pace.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a, 0.0f, b, bottom));
        g.setColour (ink::pace);
        g.fillRect (a - 1.5f, 0.0f, 3.0f, bottom);
        g.fillRect (b - 1.5f, 0.0f, 3.0f, bottom);
    }

    if (trusted)
        drawMarks (g, false);
    drawTrace (g, area, left, perPixel);

    if (selected.any() && trusted)              // something to take hold of
        for (const int end : { selected.from, selected.to })
        {
            const auto grip = juce::Rectangle<float> (14.0f, 36.0f).withCentre ({ xOf (session.toHeard (end)), 0.5f * bottom });
            g.setColour (ink::pace);
            g.fillRoundedRectangle (grip, 5.0f);
            g.setColour (juce::Colours::white);
            for (const float x : { -2.5f, 1.0f })
                g.fillRect (grip.getCentreX() + x, grip.getCentreY() - 8.0f, 1.5f, 16.0f);
        }

    if (trusted)
    {
        drawMarks (g, true);
        drawTakes (g);
    }
    if (o != nullptr && trusted)
    {
        // A pacing spike before every strum that is held on its place. Where they would stand too close, only a short one.
        if (o->sure && session.isOn (settingOn) && ! session.compares() && o->strums.size() > 1)
        {
            const float tall = (o->strums.back() - o->strums.front()) / (double) o->strums.size() / perPixel > 9.0 ? 15.0f : 5.0f;
            g.setColour (ink::pace);
            const auto& moves = o->correction.moves;
            for (size_t i = 0; i < o->strums.size(); ++i)
                if (const float x = xOf (o->strums[i]); x > -2.0f && x < (float) getWidth() + 2.0f)
                {
                    g.fillRect (x - 1.0f, top, 2.0f, tall);
                    // And from where it was moved, once that is large enough to be seen. A drift that adds up says nothing.
                    if (i < moves.size() && std::abs (o->strums[i] - moves[i].from) < 0.25)
                        if (const float was = xOf (moves[i].from); std::abs (was - x) >= 3.0f)
                        {
                            g.fillRect (juce::jmin (was, x), top + tall - 2.0f, std::abs (was - x), 2.0f);
                            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withCentre ({ was, top + tall - 1.0f }));
                        }
                }
        }
    }

    // Everything, small.
    const auto below = overviewArea();
    const int across = below.getWidth();
    drawTrace (g, below.reduced (0, 4), 0.0, lengthSeconds() / juce::jmax (1, across));
    if (trusted)
    {
        g.setColour (ink::changed);
        const auto small = [&] (int frame) { return (float) (session.toHeard (frame) / lengthSeconds() * across); };
        for (const Change& c : session.changesMade())
        {
            const float a = small (c.from), b = small (c.to);
            if (c.kind == Change::Kind::cut)
                g.fillRect (juce::jlimit (0.0f, (float) across - 3.0f, a - 1.5f), (float) below.getBottom() - 11.0f, 3.0f, 11.0f);
            else
                g.fillRect (a, (float) below.getBottom() - 4.0f, juce::jmax (3.0f, b - a), 4.0f);
        }
    }
    if (! wide)
    {
        const double whole = lengthSeconds();
        const float a = (float) (left / whole * across), b = (float) ((left + getWidth() * perPixel) / whole * across);
        g.setColour (ink::around.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (0.0f, (float) below.getY(), a, (float) below.getBottom()));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (b, (float) below.getY(), (float) below.getRight(), (float) below.getBottom()));
        g.setColour (ink::pace);
        g.drawRect (juce::Rectangle<float>::leftTopRightBottom (a, (float) below.getY(), juce::jmax (a + 6.0f, b), (float) below.getBottom()), 2.5f);
    }

    // Where listening begins, and where it is now.
    const float mark = xOf (place);
    juce::Path flag;
    flag.addTriangle (mark - 9.0f, 0.0f, mark + 9.0f, 0.0f, mark, 13.0f);
    g.setColour (ink::pace);
    g.fillPath (flag);
    if (playhead >= 0.0)
    {
        g.setColour (ink::record);
        g.fillRect (xOf (playhead) - 1.25f, 0.0f, 2.5f, bottom);
        g.fillRect ((float) (playhead / lengthSeconds() * across) - 1.0f, (float) below.getY(), 2.0f, (float) overview);
    }
}

} // namespace julienne::tahdistin
