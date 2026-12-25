#include "Window.h"

namespace julienne
{

namespace
{

constexpr float clickLevel = 0.8f;          // how loud a slice is when it is clicked

void hold (Session& session, int& note, int key)
{
    session.instrument.noteOff (note);
    note = key < 0 ? Instrument::none : session.instrument.noteOn (key, { clickLevel, clickLevel, 0.0f }, false);
}

} // namespace

juce::String keyName (int key)
{
    return juce::MidiMessage::getMidiNoteName (key, true, true, 5);
}

//==============================================================================
WaveView::WaveView (Session& s, const Look& l) : session (s), look (l)
{
    heads.fill (-1);
    setOpaque (true);
}

float WaveView::xOf (double frame) const noexcept
{
    const auto l = session.loop();
    return l != nullptr && l->length > 0 ? (float) (frame / l->length * getWidth()) : 0.0f;
}

void WaveView::resized()
{
    wave = {};
    refresh();
}

void WaveView::select (int slice)
{
    if (selected != slice)
    {
        selected = slice;
        repaint();
    }
}

void WaveView::refresh()
{
    const auto l = session.loop();
    std::vector<std::pair<int, int>> backwards;
    if (l != nullptr)
        for (const Slice& s : l->slices)
            if (s.shape.reverse)
                backwards.push_back ({ s.start, s.end });

    // Turning an envelope doesn't change the waveform, and drawing it is the slow part.
    if (l == nullptr || waveArea().isEmpty())
        wave = {};
    else if (wave.isNull() || drawn != l->sample || drawnLength != l->length || drawnBackwards != backwards)
    {
        drawnBackwards = std::move (backwards);
        drawWave (*l);
    }
    drawn = l != nullptr ? l->sample : nullptr;
    drawnLength = l != nullptr ? l->length : 0;
    repaint();
}

/** Once per loop, into an image: the playheads then cost next to nothing. */
void WaveView::drawWave (const Loop& loop)
{
    const auto area = waveArea();
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const float scale = juce::jlimit (1.0f, 3.0f, display != nullptr ? (float) display->scale : 1.0f);
    const int w = juce::roundToInt ((float) area.getWidth() * scale), h = juce::roundToInt ((float) area.getHeight() * scale);
    wave = juce::Image (juce::Image::ARGB, w, h, true);

    const AudioData& audio = loop.sample->audio;
    std::vector<float> low ((size_t) w), high ((size_t) w);
    float peak = 1.0e-4f;
    auto backwards = drawnBackwards.begin();
    for (int x = 0; x < w; ++x)
    {
        int from = (int) ((juce::int64) x * loop.length / w), to = juce::jmax (from + 1, (int) ((juce::int64) (x + 1) * loop.length / w));
        while (backwards != drawnBackwards.end() && from >= backwards->second)
            ++backwards;
        if (backwards != drawnBackwards.end() && from >= backwards->first)
        {
            const int sum = backwards->first + backwards->second, end = to;
            to = sum - from;
            from = juce::jmax (backwards->first, sum - end);
        }
        float lo = 0.0f, hi = 0.0f;
        for (int i = from; i < to; ++i)
            for (int c = 0; c < audio.channels; ++c)
            {
                lo = juce::jmin (lo, audio.at (c, i));
                hi = juce::jmax (hi, audio.at (c, i));
            }
        low[(size_t) x] = lo;
        high[(size_t) x] = hi;
        peak = juce::jmax (peak, hi, -lo);
    }

    juce::Graphics g (wave);
    const float middle = (float) h * 0.5f, size = (float) h * 0.45f / peak;
    juce::RectangleList<float> columns;
    for (int x = 0; x < w; ++x)
    {
        const float top = middle - high[(size_t) x] * size, bottom = middle - low[(size_t) x] * size;
        columns.addWithoutMerging ({ (float) x, top, 1.0f, juce::jmax (scale, bottom - top) });
    }
    g.setColour (colours::wave);
    g.fillRectList (columns);
}

void WaveView::setDropping (bool now)
{
    if (dropping != now)
    {
        dropping = now;
        repaint();
    }
}

void WaveView::showPlayheads()
{
    for (int i = 0; i < Instrument::slots; ++i)
    {
        const Instrument::Playing p = session.instrument.playing (i);
        const int x = p.key == Instrument::none ? -1 : (int) xOf (p.position);
        int& was = heads[(size_t) i];
        if (x == was)
            continue;
        for (int at : { was, x })
            if (at >= 0)
                repaint (at - 1, 0, 4, getHeight());
        was = x;
    }
}

void WaveView::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    const auto l = session.loop();
    const auto area = waveArea();

    if (l == nullptr)
    {
        g.setColour (colours::text);
        g.setFont (look.font (24.0f, true));
        const bool busy = session.isLoading();
        g.drawText (busy ? "Loading" : "Drop a loop here", getLocalBounds().withTrimmedBottom (30), juce::Justification::centred);
        if (! busy)
        {
            g.setColour (colours::quiet);
            g.setFont (look.font (15.0f));
            g.drawText ("WAV, AIFF, MP3, FLAC or OGG, up to a minute", getLocalBounds().withTrimmedTop (34), juce::Justification::centred);
        }
    }
    else
    {
        const auto& slices = l->slices;
        for (size_t i = 1; i < slices.size(); i += 2)
        {
            const float from = xOf (slices[i].start), to = xOf (slices[i].end);
            g.setColour (colours::field.withAlpha (0.55f));
            g.fillRect (juce::Rectangle<float> (from, (float) area.getY(), to - from, (float) area.getHeight()));
        }
        g.drawImage (wave, area.toFloat());
        for (const Slice& s : slices)
            drawEnvelope (g, *l, s);

        if (selected >= 0 && selected < (int) slices.size())
        {
            const Slice& s = slices[(size_t) selected];
            const juce::Rectangle<float> box (xOf (s.start), 0.0f, xOf (s.end) - xOf (s.start), (float) getHeight());
            g.setColour (colours::carrot.withAlpha (0.13f));
            g.fillRect (box);
            g.setColour (colours::carrot);
            g.fillRect (box.withHeight (2.0f));
        }

        g.setFont (look.font (13.0f));
        float free = -1.0f;
        for (size_t i = 0; i < slices.size(); ++i)
        {
            const float x = xOf (slices[i].start);
            g.setColour (colours::carrot);
            g.fillRect (x, (float) area.getY(), 1.5f, (float) area.getHeight());
            if (x >= free)                          // names only where they fit
            {
                g.setColour (colours::quiet);
                g.drawText (keyName (firstSliceKey + (int) i), juce::Rectangle<float> (x + 3.0f, 0.0f, 34.0f, 22.0f), juce::Justification::centredLeft);
                free = x + 31.0f;
                if (slices[i].shape.reverse && xOf (slices[i].end) - x >= 42.0f)
                {
                    juce::Path arrow;
                    arrow.addTriangle (x + 31.0f, 11.0f, x + 39.0f, 6.5f, x + 39.0f, 15.5f);
                    g.setColour (colours::carrot);
                    g.fillPath (arrow);
                }
            }
        }
    }

    g.setColour (colours::text);
    for (int x : heads)
        if (x >= 0)
            g.fillRect ((float) x, (float) area.getY(), 2.0f, (float) area.getHeight());

    if (dropping)
    {
        g.setColour (colours::carrot);
        g.drawRect (getLocalBounds(), 3);
    }
}

/** As it is at the loop's own tempo. */
void WaveView::drawEnvelope (juce::Graphics& g, const Loop& loop, const Slice& s) const
{
    if (s.shape.attack <= 0.0f && s.shape.decay <= 0.0f)
        return;
    const auto area = waveArea().toFloat().reduced (0.0f, 4.0f);
    const double rate = loop.sample->audio.sampleRate;
    const float from = xOf (s.start), to = xOf (s.end);
    juce::Path line;
    for (float x = from; ; x = juce::jmin (to, x + 1.0f))
    {
        const double seconds = (x - from) / (to - from) * (s.end - s.start) / rate;
        const float y = area.getBottom() - area.getHeight() * (float) s.shape.gainAt (seconds);
        if (x <= from)
            line.startNewSubPath (x, y);
        else
            line.lineTo (x, y);
        if (x >= to)
            break;
    }
    g.setColour (colours::text);
    g.strokePath (line, juce::PathStrokeType (1.5f));
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    const auto l = session.loop();
    if (l == nullptr || ! e.mods.isLeftButtonDown())
        return;
    int index = 0;
    for (size_t i = 0; i < l->slices.size(); ++i)
        if (xOf (l->slices[i].start) <= e.position.x)
            index = (int) i;
    hold (session, note, firstSliceKey + index);
    if (onSelect)
        onSelect (index);
}

void WaveView::mouseUp (const juce::MouseEvent&)
{
    hold (session, note, -1);
}

//==============================================================================
KeyStrip::KeyStrip (Session& s, const Look& l) : session (s), look (l)
{
    setOpaque (true);
}

static bool isBlack (int key) { return juce::MidiMessage::isMidiNoteBlack (key); }

/** How many white keys there are from the first slice's key up to this one. */
static int whitesBelow (int key)
{
    int n = 0;
    for (int k = firstSliceKey; k < key; ++k)
        n += ! isBlack (k);
    return n;
}

int KeyStrip::keyCount() const
{
    const auto l = session.loop();
    return l != nullptr ? (int) l->slices.size() + 1 : 0;
}

/** At least two octaves, and never ending on a black key. */
int KeyStrip::lastDrawn() const
{
    const int last = juce::jmax (wholeLoopKey + keyCount() - 1, firstSliceKey + 23);
    return (isBlack (last) ? last + 1 : last) - wholeLoopKey;
}

/** Index 0 is the whole loop, beside the piano. */
juce::Rectangle<int> KeyStrip::areaOf (int index) const
{
    const int first = 92;
    if (index == 0)
        return { 0, 0, first - 4, getHeight() };

    const int key = wholeLoopKey + index, room = getWidth() - first;
    const int count = whitesBelow (wholeLoopKey + lastDrawn() + 1), n = whitesBelow (key);
    const int from = first + room * n / count, to = first + room * (n + 1) / count;
    if (! isBlack (key))
        return { from, 0, to - from - 1, getHeight() };

    const int width = juce::roundToInt (0.6 * room / count);        // over the gap between its neighbours
    return { from - 1 - width / 2, 0, width, getHeight() * 6 / 10 };
}

int KeyStrip::indexAt (juce::Point<int> p) const
{
    int white = -1;
    for (int i = 0; i < keyCount(); ++i)
        if (areaOf (i).contains (p))
        {
            if (i > 0 && isBlack (wholeLoopKey + i))
                return i;                                           // lies on top
            white = i;
        }
    if (white > 0)                                                  // a black key without a slice may lie on top
        for (int i = keyCount(); i <= lastDrawn(); ++i)
            if (isBlack (wholeLoopKey + i) && areaOf (i).contains (p))
                return -1;
    return white;
}

void KeyStrip::select (int slice)
{
    if (selected != slice)
    {
        selected = slice;
        repaint();
    }
}

void KeyStrip::showPlaying()
{
    std::array<bool, mostSlices + 1> now {};
    for (int i = 0; i < Instrument::slots; ++i)
        if (const int key = session.instrument.playing (i).key; key >= wholeLoopKey && key <= wholeLoopKey + mostSlices)
            now[(size_t) (key - wholeLoopKey)] = true;
    for (int i = 0; i < keyCount(); ++i)
        if (now[(size_t) i] != lit[(size_t) i])
            repaint (areaOf (i));
    lit = now;
}

void KeyStrip::paint (juce::Graphics& g)
{
    g.fillAll (colours::ground);
    const int count = keyCount();
    if (count == 0)
        return;

    const auto whole = areaOf (0);
    g.setColour (lit[0] ? colours::carrot : colours::field);
    g.fillRoundedRectangle (whole.toFloat(), 2.0f);
    g.setColour (lit[0] ? colours::ground : colours::text);
    g.setFont (look.font (13.0f));
    g.drawFittedText ("Whole loop\n" + keyName (wholeLoopKey), whole.reduced (6), juce::Justification::centred, 2);

    // The black keys lie on the white ones. Keys without a slice are there to find your way, but dark.
    const bool allNames = areaOf (1).getWidth() >= 30;
    g.setFont (look.font (allNames ? 13.0f : 11.0f));
    for (const bool black : { false, true })
        for (int i = 1; i <= lastDrawn(); ++i)
        {
            const int key = wholeLoopKey + i;
            if (isBlack (key) != black)
                continue;
            const auto area = areaOf (i);
            const bool plays = i < count, on = plays && lit[(size_t) i];
            if (black)
            {
                g.setColour (colours::ground);
                g.fillRect (area.expanded (1, 0).withTrimmedBottom (-1));
            }
            g.setColour (on ? colours::carrot : black ? (plays ? colours::line : colours::panel) : (plays ? colours::ivory : colours::field));
            g.fillRoundedRectangle (area.toFloat(), 2.0f);

            if (plays && i - 1 == selected && ! on)
            {
                g.setColour (colours::carrot);
                g.fillRect (area.withTrimmedTop (area.getHeight() - 4));
            }

            if (! black && (allNames || key % 12 == 0))
            {
                g.setColour (plays ? colours::ground : colours::quiet);
                g.drawText (keyName (key), area.withTrimmedTop (area.getHeight() - 20), juce::Justification::centred, false);
            }
        }
}

void KeyStrip::press (int index)
{
    if (index == pressed)
        return;
    pressed = index;
    hold (session, note, index < 0 ? -1 : wholeLoopKey + index);
    if (index >= 0 && onSelect)
        onSelect (index - 1);                                       // the whole loop stands for all slices
}

void KeyStrip::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown())
        press (indexAt (e.getPosition()));
}

void KeyStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown())
        press (indexAt (e.getPosition()));
}

void KeyStrip::mouseUp (const juce::MouseEvent&)
{
    press (-1);
}

//==============================================================================
static const char* const sectionNames[] = { "2 bars", "1 bar", "1/2 bar", "1 beat", "1/2 beat", "1/4 beat", "Every hit" };
static_assert (std::size (sectionNames) == std::size (sections));

static double stepOf (double section)
{
    return (double) std::distance (std::begin (sections), std::find (std::begin (sections), std::end (sections), section));
}

Window::Window (Session& s, HostTools tools)
    : session (s), host (std::move (tools)), view (s, look), keys (s, look)
{
    setLookAndFeel (&look);
    setOpaque (true);

    auto field = [this] (juce::Slider& slider, const char* name, double from, double to, double step)
    {
        slider.setName (name);
        slider.setSliderStyle (juce::Slider::LinearBar);
        slider.setRange (from, to, step);
        slider.setWantsKeyboardFocus (false);
        addAndMakeVisible (slider);
    };
    field (bpm, "BPM", slowestBpm, fastestBpm, 0.01);
    bpm.setSkewFactorFromMidPoint (125.0);
    bpm.onValueChange = [this] { session.setBpm (bpm.getValue()); };

    auto amount = [&] (juce::Slider& slider, const char* name, double standard)
    {
        field (slider, name, 0.0, 100.0, 1.0);
        slider.setTextValueSuffix (" %");
        slider.getProperties().set ("amount", true);
        slider.setDoubleClickReturnValue (true, standard);
    };
    amount (punch, "Punch", 100.0);
    punch.onValueChange = [this] { session.setPunch ((float) (punch.getValue() / 100.0)); };
    punch.addMouseListener (this, true);

    // From long sections on the left to single hits on the right, a step at a time.
    slices.textFromValueFunction = [] (double step) { return juce::String (sectionNames[juce::roundToInt (step)]); };
    field (slices, "Slices", 0.0, (double) std::size (sections) - 1.0, 1.0);
    slices.setTextBoxIsEditable (false);
    slices.getProperties().set ("amount", true);
    slices.setDoubleClickReturnValue (true, stepOf (standardSection));
    slices.onValueChange = [this] { session.setSection (sections[juce::roundToInt (slices.getValue())]); };

    for (juce::TextButton* b : { &load, &half, &twice, &dump, &byItself })
    {
        b->setWantsKeyboardFocus (false);       // the space bar belongs to the host
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }
    load.onClick = [this] { choose(); };
    half.onClick = [this] { if (const auto l = session.loop()) session.setBpm (l->bpm / 2.0); };
    twice.onClick = [this] { if (const auto l = session.loop()) session.setBpm (l->bpm * 2.0); };

    dump.setColour (juce::TextButton::buttonColourId, colours::carrot);
    dump.onClick = [this] { host.dump(); };
    dump.setVisible (host.dump != nullptr);
    byItself.setVisible (host.setDumpsByItself != nullptr);
    byItself.setClickingTogglesState (true);
    byItself.onClick = [this] { host.setDumpsByItself (byItself.getToggleState()); };
    if (host.dumpsByItself)
        byItself.setToggleState (host.dumpsByItself(), juce::dontSendNotification);

    // One row for whatever is selected: a slice, or all of them.
    auto time = [&] (juce::Slider& slider, const char* name, float from, float to, float middle, double standard)
    {
        field (slider, name, from, to, 1.0);
        slider.setSkewFactorFromMidPoint (middle);
        slider.getProperties().set ("amount", true);
        slider.setDoubleClickReturnValue (true, standard);
    };
    attack.setTextValueSuffix (" ms");
    time (attack, "Attack", 0.0f, Shape::longestAttack * 1000.0f, 100.0f, 0.0);
    attack.onValueChange = [this] { session.setAttack (selected, (float) attack.getValue() / 1000.0f); };

    constexpr double full = Shape::longestDecay * 1000.0;
    decay.textFromValueFunction = [] (double ms) { return ms >= full ? juce::String ("Off") : juce::String (juce::roundToInt (ms)) + " ms"; };
    decay.valueFromTextFunction = [] (const juce::String& text) { return text.trim().startsWithIgnoreCase ("off") ? full : text.getDoubleValue(); };
    time (decay, "Decay", Shape::shortestDecay * 1000.0f, Shape::longestDecay * 1000.0f, 400.0f, full);
    decay.onValueChange = [this] { session.setDecay (selected, decay.getValue() >= full ? 0.0f : (float) decay.getValue() / 1000.0f); };

    auto curve = [&] (juce::Slider& slider, float standard)
    {
        field (slider, "Curve", -100.0, 100.0, 1.0);
        slider.setTextValueSuffix (" %");
        slider.getProperties().set ("centred", true);
        slider.setDoubleClickReturnValue (true, standard * 100.0f);
    };
    curve (attackCurve, Shape().attackCurve);
    curve (decayCurve, Shape().decayCurve);
    attackCurve.onValueChange = [this] { session.setAttackCurve (selected, (float) attackCurve.getValue() / 100.0f); };
    decayCurve.onValueChange = [this] { session.setDecayCurve (selected, (float) decayCurve.getValue() / 100.0f); };

    reverse.setWantsKeyboardFocus (false);
    reverse.setMouseClickGrabsKeyboardFocus (false);
    reverse.setClickingTogglesState (true);
    reverse.onClick = [this] { session.setReverse (selected, reverse.getToggleState()); };
    addAndMakeVisible (reverse);
    view.onSelect = keys.onSelect = [this] (int slice) { select (slice); };

    addAndMakeVisible (view);
    addAndMakeVisible (keys);
    sendLookAndFeelChange();                    // the sliders made their text boxes before they had our look
    setSize (width, height);
    refresh();
    startTimerHz (30);
}

Window::~Window()
{
    punch.removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void Window::refresh()
{
    const auto l = session.loop();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &bpm, &half, &twice, &dump })
        c->setEnabled (l != nullptr);
    bpm.setValue (l != nullptr ? l->bpm : session.instrument.tempo(), juce::dontSendNotification);
    punch.setValue (session.instrument.getPunch() * 100.0, juce::dontSendNotification);
    slices.setValue (stepOf (session.getSection()), juce::dontSendNotification);
    if (l == nullptr || selected >= (int) l->slices.size())
        select (Session::allSlices);
    showShape();
    view.refresh();
    keys.repaint();
    repaint();
}

void Window::select (int slice)
{
    if (selected == slice)
        return;
    selected = slice;
    view.select (slice);
    keys.select (slice);
    showShape();
    repaint (shapeName);
}

void Window::showShape()
{
    const Shape s = session.shapeOf (selected);
    const bool there = session.loop() != nullptr;
    attack.setValue (s.attack * 1000.0, juce::dontSendNotification);
    decay.setValue (s.decay > 0.0f ? s.decay * 1000.0 : decay.getMaximum(), juce::dontSendNotification);
    attackCurve.setValue (s.attackCurve * 100.0, juce::dontSendNotification);
    decayCurve.setValue (s.decayCurve * 100.0, juce::dontSendNotification);
    reverse.setToggleState (s.reverse, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &attack, &decay, &reverse })
        c->setEnabled (there);
    attackCurve.setEnabled (there && s.attack > 0.0f);          // a curve needs a time to bend
    decayCurve.setEnabled (there && s.decay > 0.0f);
}

void Window::showPlaying()
{
    view.showPlayheads();
    keys.showPlaying();
    if (const double now = session.instrument.tempo(); ! juce::exactlyEqual (now, songBpm))
    {
        songBpm = now;
        repaint (0, getHeight() - 26, getWidth(), 26);
    }
    // The host may have moved it.
    if (const double p = session.instrument.getPunch() * 100.0; ! punch.isMouseButtonDown() && std::abs (p - punch.getValue()) > 0.5)
        punch.setValue (p, juce::dontSendNotification);
}

void Window::paint (juce::Graphics& g)
{
    g.fillAll (colours::ground);

    if (session.loop() != nullptr)
    {
        g.setColour (colours::text);
        g.setFont (look.font (15.0f, true));
        g.drawText (selected < 0 ? juce::String ("All slices") : "Slice " + juce::String (selected + 1) + ", " + keyName (firstSliceKey + selected),
                    shapeName, juce::Justification::centredLeft);
    }

    auto line = getLocalBounds().removeFromBottom (26).reduced (12, 0);
    g.setFont (look.font (14.0f));
    const auto l = session.loop();
    if (const juce::String problem = session.problem(); problem.isNotEmpty())
    {
        g.setColour (colours::carrot);
        g.drawText (problem, line, juce::Justification::centredLeft);
        return;
    }
    g.setColour (colours::quiet);
    const juce::String song = "Song " + juce::String (session.instrument.tempo(), 2) + " BPM";
    g.drawText (song, line.removeFromRight (130), juce::Justification::centredRight);
    if (session.isLoading())
        g.drawText ("Loading", line, juce::Justification::centredLeft);
    else if (l != nullptr)
        g.drawText (session.name() + "   " + juce::String (l->beats) + (l->beats == 1 ? " beat, " : " beats, ")
                        + juce::String ((int) l->slices.size()) + (l->slices.size() == 1 ? " slice" : " slices"),
                    line, juce::Justification::centredLeft);
}

void Window::resized()
{
    auto area = getLocalBounds();
    area.removeFromBottom (26);
    auto top = area.removeFromTop (54).reduced (12, 8);
    auto place = [&top] (juce::Component& c, int w, int gap)
    {
        c.setBounds (top.removeFromLeft (w));
        top.removeFromLeft (gap);
    };
    place (load, 64, 14);
    place (bpm, 118, 4);
    place (half, 34, 4);
    place (twice, 34, 14);
    place (slices, 140, 6);
    place (punch, 140, 6);
    if (dump.isVisible())
        dump.setBounds (top.removeFromRight (150));
    top.removeFromRight (4);
    if (byItself.isVisible())
        byItself.setBounds (top.removeFromRight (86));

    keys.setBounds (area.removeFromBottom (72).reduced (12, 0).withTrimmedTop (8));

    auto row = area.removeFromBottom (46).reduced (12, 0).withTrimmedTop (8);
    shapeName = row.removeFromLeft (92);
    for (const auto& [c, w, gap] : std::initializer_list<std::tuple<juce::Component*, int, int>> {
             { &attack, 160, 4 }, { &attackCurve, 120, 14 }, { &decay, 160, 4 }, { &decayCurve, 120, 14 }, { &reverse, 86, 0 } })
    {
        c->setBounds (row.removeFromLeft (w));
        row.removeFromLeft (gap);
    }

    view.setBounds (area.reduced (12, 0));
}

void Window::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && host.punchMenu && (e.eventComponent == &punch || punch.isParentOf (e.eventComponent)))
        host.punchMenu (*this);
}

//==============================================================================
void Window::choose()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a loop", juce::File(), LoopFile::extensions());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& c)
                          {
                              if (c.getResult() != juce::File())
                                  session.load (c.getResult());
                          });
}

bool Window::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() > 0 && juce::WildcardFileFilter (LoopFile::extensions(), {}, {}).isFileSuitable (juce::File (files[0]));
}

void Window::filesDropped (const juce::StringArray& files, int, int)
{
    view.setDropping (false);
    session.load (juce::File (files[0]));
}

} // namespace julienne
