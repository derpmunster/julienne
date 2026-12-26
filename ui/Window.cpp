#include "Window.h"

namespace julienne
{

//==============================================================================
KeyStrip::KeyStrip (Session& s, const Look& l, const Selection& what) : session (s), look (l), selection (what), note (s)
{
    setComponentID ("keys");
    setHelpText ("Click a key to hear its slice. The same keys play it from the Piano roll and your keyboard.");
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
    g.setColour (lit[0] ? colours::quiet : colours::field);
    g.fillRoundedRectangle (whole.toFloat(), 2.0f);
    g.setColour (lit[0] ? colours::ground : colours::text);
    g.setFont (look.font (13.0f));
    g.drawFittedText ("Whole loop\n" + keyName (wholeLoopKey), whole.reduced (6), juce::Justification::centred, 2);

    // The black keys lie on the white ones. Keys without a slice are there to find your way, but dark.
    const bool allNames = areaOf (1).getWidth() >= 30;
    g.setFont (look.font (allNames ? 13.0f : 11.0f));
    const auto playing = colours::quiet.interpolatedWith (colours::line, 0.45f);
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
            g.setColour (on ? playing : black ? (plays ? colours::line.darker (0.35f) : colours::panel) : (plays ? colours::ivory : colours::field));
            g.fillRoundedRectangle (area.toFloat(), 2.0f);

            if (plays && selection.has (i - 1) && ! on)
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

void KeyStrip::press (int index, bool more)
{
    if (index == pressed)
        return;
    pressed = index;
    if (index < 0)
        note.stop();
    else
        note.play (wholeLoopKey + index);
    if (index > 0 && onSelect)
        onSelect (index - 1, more);
}

void KeyStrip::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown())
        press (indexAt (e.getPosition()), e.mods.isShiftDown());
}

void KeyStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && ! e.mods.isShiftDown())
        press (indexAt (e.getPosition()));
}

void KeyStrip::mouseUp (const juce::MouseEvent&)
{
    press (-1);
}

//==============================================================================
static const char* const sectionNames[] = { "2 bars", "1 bar", "1/2 bar", "1 beat", "1/2 beat", "1/4 beat", "Every hit" };
static_assert (std::size (sectionNames) == std::size (sections));

Thickness::Thickness (Session& s, const Look& l) : session (s), look (l)
{
    setComponentID ("thickness");
}

juce::Rectangle<int> Thickness::areaOf (int index) const
{
    return { index * 42, 18, 38, getHeight() - 18 };
}

int Thickness::indexAt (juce::Point<int> p) const
{
    for (int i = 0; i < (int) std::size (sections); ++i)
        if (areaOf (i).contains (p))
            return i;
    return -1;
}

void Thickness::paint (juce::Graphics& g)
{
    const bool there = session.loop() != nullptr;
    const float alpha = there ? 1.0f : 0.4f;
    const auto now = (int) std::distance (std::begin (sections), std::find (std::begin (sections), std::end (sections), session.getSection()));

    g.setColour (colours::quiet.withAlpha (alpha));
    g.setFont (look.font (13.0f));
    g.drawText ("Cut", 0, 0, 30, 16, juce::Justification::centredLeft);
    if (there)
    {
        g.setColour (colours::text);
        g.setFont (look.font (14.0f, true));
        g.drawText (juce::String (sectionNames[now]) + (session.hasOwnCuts() ? ", then by hand" : ""), 30, 0, getWidth() - 30, 16, juce::Justification::centredLeft);
    }

    static constexpr int strips[] = { 1, 2, 3, 5, 8, 12 };
    static constexpr float hits[] = { 0.0f, 0.13f, 0.34f, 0.45f, 0.78f, 0.9f, 1.0f };
    for (int i = 0; i < (int) std::size (sections); ++i)
    {
        const bool on = there && i == now;
        const auto area = areaOf (i).toFloat();
        g.setColour ((on ? colours::carrot : i == pointed ? colours::field.brighter (0.12f) : colours::field).withAlpha (alpha));
        g.fillRoundedRectangle (area, 2.0f);
        g.setColour ((on ? colours::ground : colours::quiet).withAlpha (alpha));
        const auto inside = area.reduced (5.0f, 6.0f);
        const int count = i < (int) std::size (strips) ? strips[i] : (int) std::size (hits) - 1;
        const float gap = count > 8 ? 1.0f : 1.5f;
        for (int k = 0; k < count; ++k)
        {
            const float from = i < (int) std::size (strips) ? (float) k / (float) count : hits[k];
            const float to = i < (int) std::size (strips) ? (float) (k + 1) / (float) count : hits[k + 1];
            g.fillRect (inside.getX() + from * (inside.getWidth() + gap), inside.getY(), (to - from) * (inside.getWidth() + gap) - gap, inside.getHeight());
        }
    }
}

void Thickness::mouseMove (const juce::MouseEvent& e)
{
    const int i = session.loop() != nullptr ? indexAt (e.getPosition()) : -1;
    setHelpText (i < 0 ? juce::String() : i + 1 == (int) std::size (sections) ? juce::String ("Cut at every hit.")
                                        : "Cut a slice every " + juce::String (sectionNames[i]) + ", each one on the hit played there.");
    if (pointed != i)
    {
        pointed = i;
        repaint();
    }
}

void Thickness::mouseExit (const juce::MouseEvent&)
{
    pointed = -1;
    repaint();
}

void Thickness::mouseDown (const juce::MouseEvent& e)
{
    if (const int i = indexAt (e.getPosition()); i >= 0 && session.loop() != nullptr && e.mods.isLeftButtonDown())
        session.setSection (sections[i]);
}

//==============================================================================
static const char* const tailNames[] = { "Soft", "Medium", "Strong" };

TailChoice::TailChoice (Session& s, const Look& l) : session (s), look (l)
{
    setComponentID ("tails");
}

juce::Rectangle<int> TailChoice::areaOf (int index) const
{
    return { index * 53, 16, 50, getHeight() - 16 };
}

int TailChoice::indexAt (juce::Point<int> p) const
{
    for (int i = 0; i < (int) std::size (tailNames); ++i)
        if (areaOf (i).contains (p))
            return i;
    return -1;
}

void TailChoice::paint (juce::Graphics& g)
{
    const float alpha = isEnabled() ? 1.0f : 0.4f;
    g.setColour (colours::quiet.withAlpha (alpha));
    g.setFont (look.font (13.0f));
    g.drawText ("Tails", 0, 0, getWidth(), 14, juce::Justification::centredLeft);
    for (int i = 0; i < (int) std::size (tailNames); ++i)
    {
        const bool on = isEnabled() && i == (int) session.instrument.getTails();
        g.setColour ((on ? colours::quiet : i == pointed ? colours::field.brighter (0.12f) : colours::field).withAlpha (alpha));
        g.fillRoundedRectangle (areaOf (i).toFloat(), 2.0f);
        g.setColour ((on ? colours::ground : colours::text).withAlpha (alpha));
        g.setFont (look.font (13.0f, on));
        g.drawText (tailNames[i], areaOf (i), juce::Justification::centred);
    }
}

void TailChoice::mouseMove (const juce::MouseEvent& e)
{
    static const char* const help[] = { "The whole loop, when the song is slower: the sound between the hits keeps ringing.",
                                        "The whole loop, when the song is slower: ringing sounds die away before the next hit. Held notes stay.",
                                        "The whole loop, when the song is slower: ringing sounds die away sooner, for dry, tight chops. Held notes stay." };
    const int i = isEnabled() ? indexAt (e.getPosition()) : -1;
    setHelpText (i < 0 ? "" : help[i]);
    if (pointed != i)
    {
        pointed = i;
        repaint();
    }
}

void TailChoice::mouseExit (const juce::MouseEvent&)
{
    pointed = -1;
    repaint();
}

void TailChoice::mouseDown (const juce::MouseEvent& e)
{
    if (const int i = indexAt (e.getPosition()); i >= 0 && isEnabled() && e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu())
        session.setTails ((Tails) i);
}

//==============================================================================
DropZone::DropZone (Session& s, const Look& l) : session (s), look (l)
{
    setComponentID ("dropZone");
    setHelpText ("A drum loop, a melody or any other sound up to a minute: WAV, AIFF, MP3, FLAC or OGG.");
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void DropZone::paint (juce::Graphics& g)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f);
    const auto middle = getLocalBounds().getCentre().toFloat();
    if (flavor)
    {
        // A loop on its way through the knife.
        constexpr float strip = 9.0f, gap = 5.0f, high = 58.0f;
        const juce::Rectangle<float> whole (middle.x - 104.0f, middle.y - 92.0f, 118.0f, high);
        g.setColour (colours::line);
        g.fillRect (whole);
        g.setColour (colours::carrot);
        for (int i = 0; i < 6; ++i)
            g.fillRect (whole.getRight() + 8.0f + (float) i * (strip + gap), whole.getY(), strip, high);
        juce::Path blade;
        const float x = whole.getRight() + 3.5f;
        blade.addTriangle (x - 4.0f, whole.getY() - 20.0f, x + 4.0f, whole.getY() - 20.0f, x, whole.getBottom() + 4.0f);
        g.setColour (colours::text);
        g.fillPath (blade);
    }
    else
    {
        g.setColour (colours::line);
        g.fillPath (nameMark (juce::Rectangle<float> (112.0f, 74.0f).withCentre ({ middle.x, middle.y - 58.0f })));
    }
    auto text = getLocalBounds().withTop ((int) middle.y + 4);
    g.setColour (colours::text);
    g.setFont (look.font (26.0f, true));
    g.drawText (session.isLoading() ? "Loading" : "Drop a loop here", text.removeFromTop (32), juce::Justification::centred);
    if (! session.isLoading())
    {
        g.setColour (colours::text);
        g.setFont (look.font (16.0f));
        g.drawText ("or click to choose a file", text.removeFromTop (22), juce::Justification::centred);
        if (flavor)
        {
            text.removeFromTop (16);
            g.setColour (colours::quiet);
            g.setFont (look.font (15.0f));
            g.drawText ("It won't stay in one piece for long.", text.removeFromTop (20), juce::Justification::centred);
        }
    }
}

void DropZone::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && contains (e.getPosition()) && onClick)
        onClick();
}

//==============================================================================
ArrowButton::ArrowButton (bool f) : juce::Button (f ? "Redo" : "Undo"), forwards (f) {}

void ArrowButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, colours::field, over, down);
    juce::Path arrow;
    arrow.startNewSubPath (-6.0f, -2.0f);
    arrow.lineTo (2.0f, -2.0f);
    arrow.addCentredArc (2.0f, 2.0f, 4.0f, 4.0f, 0.0f, 0.0f, juce::MathConstants<float>::pi);
    arrow.lineTo (-2.0f, 6.0f);
    arrow.startNewSubPath (-2.0f, -6.0f);
    arrow.lineTo (-6.0f, -2.0f);
    arrow.lineTo (-2.0f, 2.0f);
    const auto middle = getLocalBounds().toFloat().getCentre();
    g.setColour (colours::text.withAlpha (isEnabled() ? 1.0f : 0.35f));
    g.strokePath (arrow, juce::PathStrokeType (1.8f), juce::AffineTransform::scale (forwards ? -1.0f : 1.0f, 1.0f).translated (middle));
}

//==============================================================================
Window::Window (Session& s, HostTools tools)
    : session (s), host (std::move (tools)), thickness (s, look), tails (s, look), board (s, look, selection), closeUp (s, look, selection), dropZone (s, look), keys (s, look, selection)
{
    setLookAndFeel (&look);
    setOpaque (true);

    auto field = [this] (Field& slider, const char* id, const char* name, double from, double to, double step, const char* help)
    {
        slider.setComponentID (id);
        slider.setName (name);
        slider.setHelpText (help);
        slider.setSliderStyle (juce::Slider::LinearBar);
        slider.setRange (from, to, step);
        slider.setWantsKeyboardFocus (false);
        slider.onHold = [this] (bool on) { session.hold (on); };
        addAndMakeVisible (slider);
    };
    field (bpm, "bpm", "", slowestBpm, fastestBpm, 0.01, "The tempo the loop was recorded in. Drag or type. Double-click for what Julienne found.");
    bpm.setSkewFactorFromMidPoint (125.0);
    bpm.onValueChange = [this] { session.setBpm (bpm.getValue()); };

    auto amount = [&] (Field& slider, const char* name, double standard, const char* help)
    {
        field (slider, name, name, 0.0, 100.0, 1.0, help);
        slider.setTextValueSuffix (" %");
        slider.getProperties().set ("amount", true);
        slider.setDoubleClickReturnValue (true, standard);
    };
    amount (punch, "Punch", 100.0, "The whole loop: how short kicks and plucks stay when the song is slower than the loop.");
    punch.onValueChange = [this] { session.setPunch ((float) (punch.getValue() / 100.0)); };

    auto button = [this] (juce::Button& b, const char* id, const char* help)
    {
        b.setComponentID (id);
        b.setHelpText (help);
        b.setWantsKeyboardFocus (false);        // the space bar belongs to the host
        b.setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    };
    button (load, "load", "Choose another loop. You can also drop one anywhere on this window.");
    button (half, "half", "The loop is half as fast as Julienne thought.");
    button (twice, "twice", "The loop is twice as fast as Julienne thought.");
    button (undo, "undo", "Undo the last change.");
    button (redo, "redo", "Bring back what was undone.");
    button (byItself, "auto", "When on, the first loop on a new channel goes to the Piano roll by itself.");
    button (dump, "send", "Write the loop's rhythm to the Piano roll, one note for every slice. It adds notes and deletes none.");
    button (all, "all", "Work on all slices at once. Click again for one.");
    button (reverse, "reverse", "Play the selected slice backwards. It still ends on time.");
    load.onClick = dropZone.onClick = [this] { choose(); };
    half.onClick = [this] { if (const auto l = session.loop()) session.setBpm (l->bpm / 2.0); };
    twice.onClick = [this] { if (const auto l = session.loop()) session.setBpm (l->bpm * 2.0); };
    undo.onClick = [this] { session.undo(); };
    redo.onClick = [this] { session.redo(); };

    dump.setColour (juce::TextButton::buttonColourId, colours::carrot);
    dump.onClick = [this] { host.dump(); };
    dump.setVisible (host.dump != nullptr);
    byItself.setVisible (host.setDumpsByItself != nullptr);
    byItself.setClickingTogglesState (true);
    byItself.onClick = [this] { host.setDumpsByItself (byItself.getToggleState()); };
    if (host.dumpsByItself)
        byItself.setToggleState (host.dumpsByItself(), juce::dontSendNotification);

    // One row for whatever is selected.
    auto time = [&] (Field& slider, const char* name, float from, float to, float middle, double standard, const char* help)
    {
        field (slider, name, name, from, to, 1.0, help);
        slider.setSkewFactorFromMidPoint (middle);
        slider.getProperties().set ("amount", true);
        slider.setDoubleClickReturnValue (true, standard);
    };
    attack.setTextValueSuffix (" ms");
    time (attack, "Attack", 0.0f, Shape::longestAttack * 1000.0f, 100.0f, 0.0, "How long the slice takes to fade in. Drag, or click to type. Double-click for none.");
    attack.onValueChange = [this] { session.setAttack (selection.target(), (float) attack.getValue() / 1000.0f); };

    constexpr double full = Shape::longestDecay * 1000.0;
    decay.textFromValueFunction = [] (double ms) { return ms >= full ? juce::String ("Off") : juce::String (juce::roundToInt (ms)) + " ms"; };
    decay.valueFromTextFunction = [] (const juce::String& text) { return text.trim().startsWithIgnoreCase ("off") ? full : text.getDoubleValue(); };
    time (decay, "Decay", Shape::shortestDecay * 1000.0f, Shape::longestDecay * 1000.0f, 400.0f, full, "How long the slice takes to fade out after the attack. Drag, or click to type. Double-click for none.");
    decay.onValueChange = [this] { session.setDecay (selection.target(), decay.getValue() >= full ? 0.0f : (float) decay.getValue() / 1000.0f); };

    auto curve = [&] (Field& slider, const char* id, float standard)
    {
        field (slider, id, "Curve", -100.0, 100.0, 1.0, "0 is a straight line. To the right it moves fast at first, to the left fast at the end.");
        slider.setTextValueSuffix (" %");
        slider.getProperties().set ("centred", true);
        slider.setDoubleClickReturnValue (true, standard * 100.0f);
    };
    curve (attackCurve, "attackCurve", Shape().attackCurve);
    curve (decayCurve, "decayCurve", Shape().decayCurve);
    attackCurve.onValueChange = [this] { session.setAttackCurve (selection.target(), (float) attackCurve.getValue() / 100.0f); };
    decayCurve.onValueChange = [this] { session.setDecayCurve (selection.target(), (float) decayCurve.getValue() / 100.0f); };

    reverse.setClickingTogglesState (true);
    reverse.onClick = [this] { session.setReverse (selection.target(), reverse.getToggleState()); };
    all.setColour (juce::TextButton::buttonOnColourId, colours::carrot);
    all.setClickingTogglesState (true);
    all.onClick = [this] { selectAll (all.getToggleState()); };

    board.onSelect = closeUp.onSelect = keys.onSelect = [this] (int slice, bool more) { select (slice, more); };
    board.onHint = [this] { explain (&board); };
    closeUp.onHint = [this] { explain (&closeUp); };
    for (juce::Component* c : std::initializer_list<juce::Component*> { &thickness, &tails, &board, &closeUp, &dropZone, &keys })
        addAndMakeVisible (c);
    sendLookAndFeelChange();                    // the sliders made their text boxes before they had our look
    addMouseListener (this, true);
    setSize (width, height);
    refresh();
    startTimerHz (30);
}

Window::~Window()
{
    dialog.close();                             // while there is a whole window: closing it makes Windows talk to us
    session.hold (false);                       // the host may close it in the middle of a drag
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

/** Other cuts: the selection stays with the sound it was on. */
void Window::follow (const Loop& loop)
{
    std::vector<int> now;
    for (const Slice& s : loop.slices)
        now.push_back (s.start);
    if (shown != loop.sample)
        selection = {};
    else if (now.size() != cuts.size() && ! cuts.empty())
    {
        auto same = [&] (int slice)
        {
            const int start = cuts[(size_t) juce::jlimit (0, (int) cuts.size() - 1, slice)] + (int) (0.02 * loop.sample->audio.sampleRate);
            return (int) std::distance (now.begin(), std::upper_bound (now.begin(), now.end(), start)) - 1;
        };
        for (int& s : selection.slices)
            s = same (s);
        selection.slices.erase (std::unique (selection.slices.begin(), selection.slices.end()), selection.slices.end());
        selection.focus = same (selection.focus);
    }
    shown = loop.sample;
    cuts = std::move (now);
}

void Window::refresh()
{
    const auto l = session.loop();
    if (l != nullptr)
        follow (*l);
    else
        shown = nullptr;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &load, &bpm, &half, &twice, &dump, &byItself, &all, &punch, &tails })
        c->setEnabled (l != nullptr);
    load.setVisible (l != nullptr);
    dropZone.setVisible (l == nullptr);
    board.setVisible (l != nullptr);
    closeUp.setVisible (l != nullptr);
    undo.setEnabled (session.canUndo());
    redo.setEnabled (session.canRedo());

    // An empty window has no values to show yet.
    for (juce::Slider* s : std::initializer_list<juce::Slider*> { &bpm, &punch, &attack, &attackCurve, &decay, &decayCurve })
        s->setColour (juce::Slider::textBoxTextColourId, l != nullptr ? colours::text : juce::Colours::transparentBlack);

    bpm.setValue (l != nullptr ? l->bpm : session.instrument.tempo(), juce::dontSendNotification);
    bpm.setDoubleClickReturnValue (l != nullptr && session.detectedBpm() >= slowestBpm, session.detectedBpm());
    punch.setValue (session.instrument.getPunch() * 100.0, juce::dontSendNotification);
    showShape();
    repaint();
}

void Window::select (int slice, bool more)
{
    auto& list = selection.slices;
    if (! more || selection.all)
        list = { slice };
    else if (const auto at = std::lower_bound (list.begin(), list.end(), slice); at == list.end() || *at != slice)
        list.insert (at, slice);
    else if (list.size() > 1)
    {
        list.erase (at);
        slice = list.front();
    }
    selection.all = false;
    selection.focus = slice;
    showShape();
    repaint();
}

void Window::selectAll (bool on)
{
    selection.all = on;
    selection.slices = { selection.focus };
    showShape();
    repaint();
}

void Window::showShape()
{
    const Shape s = session.shapeOf (selection.all ? Session::allSlices : selection.focus);
    const bool there = session.loop() != nullptr;
    attack.setValue (s.attack * 1000.0, juce::dontSendNotification);
    decay.setValue (s.decay > 0.0f ? s.decay * 1000.0 : decay.getMaximum(), juce::dontSendNotification);
    attackCurve.setValue (s.attackCurve * 100.0, juce::dontSendNotification);
    decayCurve.setValue (s.decayCurve * 100.0, juce::dontSendNotification);
    reverse.setToggleState (s.reverse, juce::dontSendNotification);
    all.setToggleState (selection.all, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &attack, &decay, &reverse })
        c->setEnabled (there);
    attackCurve.setEnabled (there && s.attack > 0.0f);          // a curve needs a time to bend
    decayCurve.setEnabled (there && s.decay > 0.0f);
}

void Window::showPlaying()
{
    board.showPlayheads();
    closeUp.showPlayheads();
    keys.showPlaying();
    if (const double now = session.instrument.tempo(); ! juce::exactlyEqual (now, songBpm))
    {
        songBpm = now;
        repaint (hintLine());
    }
    // The host may have moved it.
    if (const double p = session.instrument.getPunch() * 100.0; ! punch.isMouseButtonDown() && std::abs (p - punch.getValue()) > 0.5)
        punch.setValue (p, juce::dontSendNotification);
    if (const Tails now = session.instrument.getTails(); now != shownTails)
    {
        shownTails = now;
        tails.repaint();
    }
}

void Window::paint (juce::Graphics& g)
{
    g.fillAll (colours::ground);
    const auto l = session.loop();
    if (l != nullptr)
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (fileArea.toFloat(), 2.0f);
        auto text = fileArea.reduced (10, 4).withRight (load.getX() - 6);
        g.setColour (colours::text);
        g.setFont (look.font (14.0f, true));
        g.drawText (session.name(), text.removeFromTop (18), juce::Justification::centredLeft);
        g.setColour (colours::quiet);
        g.setFont (look.font (13.0f));
        const juce::String length = l->beats % 4 == 0 ? juce::String (l->beats / 4) + (l->beats == 4 ? " bar, " : " bars, ")
                                                      : juce::String (l->beats) + (l->beats == 1 ? " beat, " : " beats, ");
        g.drawText (length + juce::String ((int) l->slices.size()) + (l->slices.size() == 1 ? " slice" : " slices"), text, juce::Justification::centredLeft);

        // The strip on the board opens up into the close-up below it.
        const auto strip = board.stripOf (selection.focus) + (float) board.getX();
        const auto open = closeUp.middle() + closeUp.getPosition().toFloat();
        juce::Path cone;
        cone.startNewSubPath (strip.getStart(), (float) board.getBottom());
        cone.lineTo (strip.getEnd(), (float) board.getBottom());
        cone.lineTo (open.getRight(), (float) closeUp.getY() + 3.0f);
        cone.lineTo (open.getX(), (float) closeUp.getY() + 3.0f);
        cone.closeSubPath();
        g.setColour (colours::plate);
        g.fillPath (cone);

        const int count = (int) selection.slices.size();
        auto name = shapeName;
        g.setColour (colours::text);
        g.setFont (look.font (15.0f, true));
        g.drawText (selection.all ? juce::String ("All") : count > 1 ? juce::String (count) : "Slice " + juce::String (selection.focus + 1),
                    name.removeFromTop (name.getHeight() / 2), juce::Justification::bottomLeft);
        g.setColour (colours::quiet);
        g.setFont (look.font (13.0f));
        g.drawText (selection.all || count > 1 ? juce::String ("slices") : keyName (firstSliceKey + selection.focus), name, juce::Justification::topLeft);
    }
    else
    {
        g.setColour (colours::text);
        g.setFont (look.font (24.0f, true));
        g.fillPath (nameMark (fileArea.toFloat().withWidth (26.0f).reduced (0.0f, 9.0f)));
        g.drawText ("Julienne", fileArea.withTrimmedLeft (36), juce::Justification::centredLeft);
    }
    g.setColour (colours::quiet.withAlpha (l != nullptr ? 1.0f : 0.35f));
    g.setFont (look.font (13.0f));
    g.drawText ("Loop tempo", tempoName, juce::Justification::centredLeft);

    // What works on the slice, and what works on the whole loop.
    g.setColour (colours::line.withAlpha (l != nullptr ? 0.8f : 0.35f));
    g.fillRect (674, 400, 1, 36);

    auto line = hintLine().reduced (14, 0);
    if (l != nullptr)                               // signed, as small as that
    {
        auto sign = line.removeFromRight (62).toFloat();
        g.setColour (colours::quiet);
        g.setFont (look.font (14.0f, true));
        g.drawText ("Julienne", sign, juce::Justification::centredRight);
        g.fillPath (nameMark (sign.withWidth (14.0f).withSizeKeepingCentre (14.0f, 11.0f).translated (1.0f, 0.0f)));
        line.removeFromRight (16);
    }
    g.setFont (look.font (14.0f));
    g.setColour (colours::quiet);
    g.drawText ("Song " + juce::String (session.instrument.tempo(), 2) + " BPM", line.removeFromRight (120), juce::Justification::centredRight);
    const juce::String problem = session.problem();
    if (problem.isNotEmpty())
        g.setColour (colours::text);
    g.drawText (problem.isNotEmpty() ? problem : session.isLoading() ? juce::String ("Loading")
                    : hint.isNotEmpty() ? hint : l != nullptr ? juce::String ("Click a slice to hear it and to work on it.") : dropZone.getHelpText(),
                line, juce::Justification::centredLeft);
}

void Window::paintOverChildren (juce::Graphics& g)
{
    if (dropping)
    {
        g.setColour (colours::carrot);
        g.drawRoundedRectangle (dropZone.getBounds().toFloat().reduced (1.5f), 3.0f, 3.0f);
    }
}

void Window::resized()
{
    const auto across = getLocalBounds().reduced (12, 0);
    const auto top = across.withY (12).withHeight (44);
    fileArea = top.withWidth (212);
    load.setBounds (fileArea.withLeft (fileArea.getRight() - 56).reduced (8, 7).withWidth (48));

    // The loop: its tempo and how it is cut.
    const auto low = top.withTrimmedTop (18);
    tempoName = top.withX (236).withWidth (140).withHeight (16);
    bpm.setBounds (low.withX (236).withWidth (66));
    half.setBounds (low.withX (306).withWidth (34));
    twice.setBounds (low.withX (344).withWidth (34));
    thickness.setBounds (top.withX (394).withWidth (292));

    undo.setBounds (low.withX (702).withWidth (32));
    redo.setBounds (low.withX (738).withWidth (32));

    // To the Piano roll.
    byItself.setBounds (low.withX (784).withWidth (54));
    dump.setBounds (top.withLeft (844));

    dropZone.setBounds (across.withY (68).withHeight (322));
    board.setBounds (across.withY (68).withHeight (104));
    closeUp.setBounds (across.withY (186).withHeight (204));

    const auto row = across.withY (398).withHeight (40);
    shapeName = row.withWidth (48);
    for (const auto& [c, x, w] : std::initializer_list<std::tuple<juce::Component*, int, int>> {
             { &all, 60, 38 }, { &attack, 104, 128 }, { &attackCurve, 236, 94 }, { &decay, 340, 128 }, { &decayCurve, 472, 94 }, { &reverse, 576, 84 }, { &punch, 688, 94 }, { &tails, 792, 156 } })
        c->setBounds (row.withX (x).withWidth (w));

    keys.setBounds (across.withY (450).withHeight (78));
}

//==============================================================================
void Window::explain (juce::Component* under)
{
    juce::String text;
    for (auto* c = under; c != nullptr && c != this && text.isEmpty(); c = c->getParentComponent())
        text = c->getHelpText();
    if (hint != text)
    {
        hint = text;
        repaint (hintLine());
    }
}

void Window::mouseMove (const juce::MouseEvent& e)
{
    explain (e.eventComponent);
}

void Window::mouseExit (const juce::MouseEvent&)
{
    explain (nullptr);
}

void Window::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && host.punchMenu && (e.eventComponent == &punch || punch.isParentOf (e.eventComponent)))
        host.punchMenu (*this);
    if (e.mods.isPopupMenu() && host.tailsMenu && e.eventComponent == &tails)
        host.tailsMenu (*this);
}

void Window::setDropping (bool now)
{
    dropping = now;
    repaint();
}

void Window::choose()
{
    dialog.show (*this, "Load a loop", LoopFile::extensions(), [this] (const juce::File& file) { session.load (file); });
}

bool Window::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() > 0 && juce::WildcardFileFilter (LoopFile::extensions(), {}, {}).isFileSuitable (juce::File (files[0]));
}

void Window::filesDropped (const juce::StringArray& files, int, int)
{
    setDropping (false);
    session.load (juce::File (files[0]));
}

} // namespace julienne
