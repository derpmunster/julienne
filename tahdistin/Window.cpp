#include "Window.h"

namespace julienne::tahdistin
{

namespace
{

// The groups below the paper: where they begin and how wide they are.
constexpr int groupTop = 424, groupX[] { 34, 390, 582, 774 }, groupWidth[] { 338, 174, 174, 172 };
constexpr const char* groupNames[] { "Rate", "Pacing", "Cleaning", "Song" }, *appGroupNames[] { "Rate", "Pacing", "Cleaning", "Sound and song" };

// The level is held for a while to be read, and turns itself off when it was forgotten.
constexpr juce::uint32 holdsLoudest = 4000, levelLasts = 5 * 60 * 1000;        // ms
constexpr float tooLoud = 0.99f;
constexpr double noTempo = 29.0;               // the song's, one below the slowest there is

} // namespace

ArrowButton::ArrowButton (bool f) : juce::Button (f ? "Redo" : "Undo"), forwards (f) {}

void ArrowButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    getLookAndFeel().drawButtonBackground (g, *this, ink::control, over, down);
    juce::Path arrow;
    arrow.startNewSubPath (-6.0f, -2.0f);
    arrow.lineTo (2.0f, -2.0f);
    arrow.addCentredArc (2.0f, 2.0f, 4.0f, 4.0f, 0.0f, 0.0f, juce::MathConstants<float>::pi);
    arrow.lineTo (-2.0f, 6.0f);
    arrow.startNewSubPath (-2.0f, -6.0f);
    arrow.lineTo (-6.0f, -2.0f);
    arrow.lineTo (-2.0f, 2.0f);
    g.setColour (ink::text.withAlpha (isEnabled() ? 1.0f : 0.35f));
    g.strokePath (arrow, juce::PathStrokeType (1.8f), juce::AffineTransform::scale (forwards ? -1.0f : 1.0f, 1.0f).translated (getLocalBounds().toFloat().getCentre()));
}

//==============================================================================
Window::Window (Session& s, HostTools tools) : session (s), host (std::move (tools)), trace (s, look)
{
    setLookAndFeel (&look);
    setOpaque (true);
    const bool app = host.isApp();
    trace.inMixer = ! app;

    auto button = [this] (juce::Button& b, const char* id, const char* help, std::function<void()> action)
    {
        b.setComponentID (id);
        b.setHelpText (help);
        b.setWantsKeyboardFocus (false);        // the space bar belongs to the host
        b.setMouseClickGrabsKeyboardFocus (false);
        b.onClick = [this, &b, action = std::move (action)] { answers = &b; hint.clear(); action(); repaint (hintLine()); };
        addAndMakeVisible (b);
    };
    button (load, "load", "Choose a recording. You can also drop one anywhere on this window.", [this] { choose(); });
    button (record, "record", app ? "Record what you play. R starts it, and the space bar ends it. The input is chosen under Sound card."
                                  : "Record what comes into this mixer slot. It starts together with the song.", [this] { pressRecord(); });
    button (undo, "undo", "Undo the last cut, count or take.", [this] { session.undo(); });
    button (redo, "redo", "Bring back what was undone.", [this] { session.redo(); });
    button (toPlaylist, "send", app ? "Save the finished take as a WAV file. You can also drag it from this button into another program."
                                    : "Put the finished take on the Playlist as an audio clip. You can also drag it there from this button.", [this] { if (! dragsOut) send(); });
    if (app)
        toPlaylist.setButtonText ("Save as WAV");
    toPlaylist.setColour (juce::TextButton::buttonColourId, ink::pace);

    button (play, "play", app ? "Listen from the blue mark. The space bar does the same. Click on the ruler or the paper to move the mark."
                              : "Listen from the blue mark, without the song. Click on the ruler or the paper to move the mark.", [this] { playOrStop(); });
    button (click, "click", "A click on the beats while you listen here, to hear whether the count is right.", [this] { session.player.click = ! session.player.click; refresh(); });
    button (compare, "compare", "Hear and see the take as it was recorded, before cleaning and quantizing.", [this] { session.setCompare (! session.compares()); });
    button (remove, "delete", "Take the selection out. What comes after it moves up, and stays on the beat. The Delete key does the same.", [this] { cutOut(); });
    button (silence, "silence", "Make the selection silent. What comes after it stays where it is.", [this] { session.silence (trace.selection()); });
    button (fadeIn, "fadeIn", "Fade in from the start of the selection to its end.", [this] { session.fadeIn (trace.selection()); });
    button (fadeOut, "fadeOut", "Fade out from the start of the selection to its end.", [this] { session.fadeOut (trace.selection()); });
    button (keep, "keep", "Delete everything except the selection.", [this] { const Selection chosen = trace.selection(); trace.select ({}); session.keepOnly (chosen); trace.showAll(); });
    button (noiseHere, "noiseHere", "Select a place with nothing but noise. Noise then removes exactly that sound.", [this]
    {
        session.learnNoise (session.knowsNoise() && ! trace.selection().any() ? Selection() : trace.selection());
    });

    button (trim, "trim", "Cut off the empty start before the first note and the leftover tail after the last one. Undo brings them back.", [this] { trimEnds(); });

    // The rate.
    bpm.setComponentID ("bpm");
    bpm.setHelpText ("The tempo of the take. Click to type it, or press Detect. Clear it to let Tahdistin find it again.");
    bpm.setFont (look.font (52.0f, true));
    bpm.setBorderSize ({});
    bpm.setEditable (true, false, true);
    bpm.setJustificationType (juce::Justification::centredLeft);
    bpm.onEditorShow = [this] { if (auto* e = bpm.getCurrentTextEditor()) { e->setInputRestrictions (6, "0123456789.,"); e->setJustification (juce::Justification::centredLeft); } };
    bpm.onTextChange = [this]
    {
        const double typed = bpm.getText().replaceCharacter (',', '.').getDoubleValue();
        const auto o = session.outcome();
        if (o == nullptr || std::abs (typed - o->correction.bpm) > 0.004)
            session.setBpm (typed);
        refresh();
    };
    addAndMakeVisible (bpm);
    button (detect, "detect", "Find the tempo and the bars. Nothing in the take changes.", [this] { session.detect(); });
    for (int i = 0; i < (int) counts.size(); ++i)
        button (counts[(size_t) i], "count", "Another way to count the take. Play it with the click and pick the one that sounds right.", [this, i] { session.chooseReading (i); });
    button (fit, "fit", "Keep the count, but give the take exactly the song's tempo.", [this] { session.useSongBpm(); });
    button (earlier, "earlier", "Beat 1 comes a beat earlier.", [this] { session.moveBar (-1); });
    button (later, "later", "Beat 1 comes a beat later.", [this] { session.moveBar (1); });

    auto field = [this] (Field& slider, const char* id, const char* name, double from, double to, const char* help)
    {
        slider.setComponentID (id);
        slider.setName (name);
        slider.setHelpText (help);
        slider.setSliderStyle (juce::Slider::LinearBar);
        slider.setRange (from, to, 1.0);
        slider.setWantsKeyboardFocus (false);
        addAndMakeVisible (slider);
    };
    field (inBar, "inBar", "Beats in a bar", 2.0, 7.0, "How many beats a bar has: 4 for most songs, 3 for a waltz, 2 for 6/8.");
    inBar.setChangeNotificationOnlyOnRelease (true);
    inBar.onValueChange = [this] { session.setBeatsInBar (juce::roundToInt (inBar.getValue())); };

    auto amount = [&] (Field& slider, Setting setting, const char* id, const char* name, const char* help)
    {
        field (slider, id, name, 0.0, 100.0, help);
        slider.setTextValueSuffix (" %");
        slider.getProperties().set ("amount", true);
        slider.setDoubleClickReturnValue (true, 100.0 * Session::standard (setting));
        slider.onValueChange = [this, &slider, setting] { session.set (setting, (float) (slider.getValue() / 100.0)); if (onSetting) onSetting (setting); };
    };
    amount (timing, settingTiming, "timing", "Timing", "How far Quantize moves strums to where you usually play them. 0 is as played.");
    amount (loudness, settingLoudness, "loudness", "Loudness", "How far Quantize brings strums that are too loud or too soft to the usual level.");
    timing.getProperties().set ("pacing", true);
    loudness.getProperties().set ("pacing", true);
    amount (noise, settingNoise, "noise", "Noise", "Hiss, static and mains hum. Double-click for none.");
    amount (clicks, settingClicks, "clicks", "Clicks", "Clicks, crackle and pops. Too much of it dulls the pick. Double-click for none.");
    amount (peaks, settingPeaks, "peaks", "Peaks", "Brings single strokes that stick out down to the rest. Double-click for none.");

    auto toggle = [&] (juce::TextButton& b, Setting setting, const char* id, const char* help)
    {
        button (b, id, help, [this, setting]
        {
            session.set (setting, session.isOn (setting) ? 0.0f : 1.0f);
            if (onSetting)
                onSetting (setting);
            refresh();
        });
    };
    button (on, "quantize", "Move the strums onto the beat, as far as Timing and Loudness say. Press it again to have them back as you played them.", [this]
    {
        session.quantize (! session.isQuantized());
        if (onSetting)
            onSetting (settingOn);
    });
    toggle (extreme, settingExtreme, "extreme", "Quantize puts every strum exactly on the grid and evenly loud, instead of where you usually play it.");
    toggle (withSong, settingWithSong, "withSong", "The take plays in its place in the song, instead of this mixer slot's input.");
    field (startBar, "startBar", "Starts in bar", 1.0, 999.0, "The song's bar that the take's first bar plays in.");
    startBar.setChangeNotificationOnlyOnRelease (true);
    startBar.setSkewFactorFromMidPoint (40.0);
    startBar.onValueChange = [this] { session.setStartBar (juce::roundToInt (startBar.getValue())); };
    if (app)
    {
        withSong.setVisible (false);
        startBar.setVisible (false);
        button (sound, "sound", "Choose where your guitar is plugged in, and where you listen.", [this] { host.chooseSound (sound); });
        button (level, "level", "See how loud your guitar comes in before you record. It shows at IN, at the top left, and is never heard.", [this] { pressLevel(); });
        field (songTempo, "songTempo", "Song tempo", noTempo, 300.0, "The tempo of the song that the take is for. It helps to find the beat. Clear it if there is none.");
        songTempo.textFromValueFunction = [] (double v) { return v <= noTempo ? juce::String ("None") : juce::String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2) + " BPM"; };
        songTempo.valueFromTextFunction = [] (const juce::String& t) { return t.replaceCharacter (',', '.').getDoubleValue(); };
        songTempo.setRange (noTempo, 300.0, 0.01);
        songTempo.dragsWholeNumbers = true;
        songTempo.setScrollWheelEnabled (false);
        songTempo.updateText();
        songTempo.setSliderSnapsToMousePosition (false);
        songTempo.setChangeNotificationOnlyOnRelease (true);
        songTempo.setDoubleClickReturnValue (true, noTempo);
        songTempo.onValueChange = [this]
        {
            const double typed = songTempo.getValue() <= noTempo ? 0.0 : songTempo.getValue();
            session.setSongBpm (typed);
            host.songTempo (typed);
            refresh();
        };
    }

    trace.onClick = [this] { choose(); };
    trace.onSelect = [this] { showSelection(); };
    trace.onPlace = [this] (double t) { if (session.player.isListening()) session.player.listen (t); };
    trace.onKey = [this] (const juce::KeyPress& k) { return key (k); };
    addAndMakeVisible (trace);

    sendLookAndFeelChange();                    // the sliders made their text boxes before they had our look
    addMouseListener (this, true);
    setSize (width, height);
    refresh();
    startTimerHz (30);
}

Window::~Window()
{
    dialog.close();                             // while there is a whole window: closing it makes Windows talk to us
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void Window::refresh()
{
    const auto o = session.outcome();
    const bool there = session.source() != nullptr, recording = session.isRecording(), idle = there && ! recording;
    const bool known = idle && o != nullptr && ! o->preliminary && session.isShown();
    const bool counted = idle && o != nullptr && session.isShown() && o->correction.bpm > 0.0;

    const bool waiting = recording && session.player.recording() == Player::Recording::waiting;
    record.setButtonText (! recording ? "Record" : waiting ? "Start now" : "Stop");
    record.setColour (juce::TextButton::buttonColourId, recording ? ink::record : ink::control);
    load.setEnabled (! recording);
    undo.setEnabled (! recording && session.canUndo());
    redo.setEnabled (! recording && session.canRedo());
    toPlaylist.setEnabled (known);
    sound.setEnabled (! recording);
    level.setEnabled (! recording);
    songTempo.setValue (session.songBpm() > 0.0 ? session.songBpm() : noTempo, juce::dontSendNotification);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &play, &compare, &withSong, &startBar })
        c->setEnabled (idle);
    click.setEnabled (counted);
    play.setButtonText (session.player.isListening() ? "Stop" : "Play");
    click.setToggleState (session.player.click, juce::dontSendNotification);
    compare.setToggleState (session.compares(), juce::dontSendNotification);

    // The count.
    bpm.setEnabled (idle);
    if (! bpm.isBeingEdited())
        bpm.setText (counted ? juce::String (o->correction.bpm, 1) : juce::String ("--"), juce::dontSendNotification);
    const int readings = known ? (int) o->analysis->readings.size() : 0;
    int same = 0;
    for (int i = 0; i < (int) counts.size(); ++i)
    {
        juce::TextButton& b = counts[(size_t) i];
        const double tempo = i < readings ? o->analysis->readings[(size_t) i].bpm() : 0.0, first = readings > 0 ? o->analysis->readings[0].bpm() : 0.0;
        b.setVisible (tempo > 0.0);
        if (tempo <= 0.0)
            continue;
        b.setButtonText (std::abs (tempo / first - 1.0) < 0.04 ? "Count " + juce::String (++same) : juce::String (juce::roundToInt (tempo)));
        b.setToggleState (o->sure && o->reading == i, juce::dontSendNotification);
        b.getProperties().set ("asks", ! o->sure);
        b.repaint();
    }
    detect.setVisible (idle && ! session.isWorking() && ! counts[0].isVisible());
    inBar.setEnabled (known);
    inBar.setValue (counted ? o->correction.beatsInBar : session.beatsInBar() > 0 ? session.beatsInBar() : 4.0, juce::dontSendNotification);
    earlier.setEnabled (counted);
    later.setEnabled (counted);
    const double song = session.songBpm(), away = counted && song > 0.0 ? std::abs (o->correction.bpm / song - 1.0) : 0.0;
    fit.setVisible (counted && o->sure && away > 0.00002 && away < 0.08);
    fit.setButtonText ("Fit to " + juce::String (song, std::abs (song - std::round (song)) < 0.005 ? 0 : 2));

    on.setToggleState (session.isQuantized(), juce::dontSendNotification);
    on.setEnabled (idle && (session.isQuantized() || session.canQuantize()));
    extreme.setToggleState (session.isOn (settingExtreme), juce::dontSendNotification);
    withSong.setToggleState (session.isOn (settingWithSong), juce::dontSendNotification);
    for (const auto& [slider, setting] : { std::pair (&timing, settingTiming), std::pair (&loudness, settingLoudness), std::pair (&noise, settingNoise), std::pair (&clicks, settingClicks), std::pair (&peaks, settingPeaks) })
        if (! slider->isMouseButtonDown (true))
            slider->setValue (100.0 * session.get (setting), juce::dontSendNotification);
    startBar.setValue (session.startBar(), juce::dontSendNotification);

    trace.refresh();
    showSelection();
    repaint();
}

void Window::showSelection()
{
    const bool can = trace.selection().any() && ! session.isRecording() && session.isShown();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &remove, &silence, &fadeIn, &fadeOut, &keep })
        c->setEnabled (can);
    const bool forget = session.knowsNoise() && ! trace.selection().any();
    noiseHere.setButtonText (forget ? "Forget noise" : "Use as noise");
    noiseHere.setEnabled (can || (forget && ! session.isRecording()));
    trim.setEnabled (session.source() != nullptr && ! session.isRecording() && session.isShown());
    repaint (hintLine());
}

void Window::showPlaying()
{
    trace.showPlaying();
    if (session.player.isListening() != (play.getButtonText() == "Stop"))
        play.setButtonText (session.player.isListening() ? "Stop" : "Play");
    if (const bool now = session.player.position() >= 0.0; now != played)
    {
        played = now;
        repaint (34, 24, 110, 56);
    }
    if (const float now = std::sqrt (juce::jmin (1.0f, session.player.inputLevel())); std::abs (now - shownLevel) > 0.01f)
    {
        shownLevel = now;
        repaint (34, 24, 110, 56);
    }
    if (host.isApp())
        followLevel();
    if (const double now = session.songBpm(); std::abs (now - songBpm) > 1.0e-6)
    {
        songBpm = now;
        refresh();
    }
}

//==============================================================================
juce::String Window::message() const
{
    if (session.problem().isNotEmpty())
        return session.problem();
    if (const juce::String advice = levelMessage(); advice.isNotEmpty() && (session.isRecording() || hint.isEmpty() || hint == level.getHelpText()))
        return advice;
    if (hint.isNotEmpty())
        return hint;
    if (session.isRecording())
        return record.getHelpText();
    if (session.source() == nullptr)
        return trace.getHelpText();
    const auto o = session.outcome();
    if (session.isWorking())
        return session.isLoading() ? "Loading the take" : ! session.isDetected() ? "Working on the take" : o == nullptr || ! o->sure ? "Listening for the beat" : session.isQuantized() ? "Quantizing the take" : "Working on the take";
    if (sent.isNotEmpty())
        return sent;
    if (o == nullptr)
        return {};
    if (! session.isDetected())
        return "The take is as it came in. Drag on it to select and cut. To quantize it, press Detect or type its tempo.";
    if (! o->sure && o->analysis->strums.size() < 2)
        return "There is no beat to find: that takes two strums or more.";
    if (! o->sure && o->reading < (int) o->analysis->readings.size() && o->analysis->readings[(size_t) o->reading].isShort)
        return "Too short to be sure of its tempo. Type it, or pick one with Click and Play. Then press Quantize.";
    if (! o->sure)
        return o->analysis->readings.empty() || o->correction.bpm <= 0.0
                   ? "No clear beat was found. If you know the tempo, type it in under Rate."
                   : "The beat isn't clear. Turn on Click, press Play and pick the count that fits. Then press Quantize.";
    if (! session.isQuantized())
        return "Nothing is moved yet. Click and Play let you hear if the count is right. Then press Quantize.";
    if (session.songBpm() > 0.0 && std::abs (o->correction.bpm / session.songBpm() - 1.0) >= 0.08)
        return "The take is at " + juce::String (o->correction.bpm, 1) + " BPM and the song at " + juce::String (session.songBpm(), 1) + ", so they won't stay together.";
    if (o->report.humHz > 0.0 && ! trace.selection().any())
        return "Removed mains hum at " + juce::String (juce::roundToInt (o->report.humHz)) + " Hz.";
    return trace.getHelpText();
}

void Window::paint (juce::Graphics& g)
{
    // The case fills the window, with its header on top.
    g.setGradientFill (juce::ColourGradient::vertical (ink::titanium.brighter (0.25f), 88.0f, ink::titanium.darker (0.04f), (float) height));
    g.fillAll();
    g.setColour (ink::resin);
    g.fillRect (0, 0, width, 88);
    g.setColour (ink::edge);
    g.fillRect (0.0f, 88.0f, (float) width, 1.5f);

    // Two leads come in from the side: what enters, and what goes out.
    g.setFont (look.font (13.0f, true));
    for (int i = 0; i < 2; ++i)
    {
        const float y = 28.0f + 26.0f * (float) i;
        const juce::Rectangle<float> bore (0.0f, y, 106.0f, 18.0f);
        const float full = i == 0 ? shownLevel : played ? 1.0f : 0.0f;
        g.setColour (ink::bore);
        g.fillRoundedRectangle (bore.withLeft (-8.0f), 4.0f);
        g.setColour (i == 0 && shownLevel >= 0.995f ? ink::record : ink::paper);
        if (full > 0.02f)
            g.fillRoundedRectangle (juce::Rectangle<float> (12.0f, y + 5.0f, 90.0f * full, 8.0f), 3.0f);
        if (const float held = i == 0 ? std::sqrt (juce::jmin (1.0f, loudest)) : 0.0f; held > 0.02f)       // how far it came
        {
            g.setColour (loudest >= tooLoud ? ink::record : ink::paper);
            g.fillRect (12.0f + 90.0f * held - 2.0f, y + 3.0f, 2.0f, 12.0f);
        }
        g.setColour (ink::edge);
        g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ 116.0f, y + 9.0f }));       // the screw that holds it
        g.setColour (ink::resin);
        g.drawLine (112.5f, y + 9.0f, 119.5f, y + 9.0f, 2.0f);
        g.setColour (ink::text);
        g.drawText (i == 0 ? "IN" : "OUT", juce::Rectangle<float> (126.0f, y, 30.0f, 18.0f), juce::Justification::centredLeft);
    }

    // Engraved: whose take this is.
    const auto name = juce::Rectangle<int> (176, 24, 250, 52);
    g.setColour (ink::text);
    if (const auto& s = session.source())
    {
        auto lines = name;
        g.setFont (look.font (19.0f, true));
        g.drawText (s->name, lines.removeFromTop (28).withTrimmedTop (4), juce::Justification::bottomLeft);
        const int seconds = juce::roundToInt (session.cuts().length() / s->audio->sampleRate);
        g.setColour (ink::quiet);
        g.setFont (look.font (14.0f));
        g.drawText (juce::String (seconds / 60) + ":" + juce::String (seconds % 60).paddedLeft ('0', 2) + (s->audio->channels == 1 ? ", mono, " : ", stereo, ") + juce::String (s->audio->sampleRate / 1000.0, 1) + " kHz",
                    lines.withHeight (20), juce::Justification::centredLeft);
    }
    else
    {
        g.setFont (look.font (27.0f, true));
        g.drawText ("Tahdistin", name, juce::Justification::centredLeft);
        g.strokePath (heartbeat ({ 296.0f, 30.0f, 84.0f, 34.0f }), juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }

    // The groups, divided by milled grooves.
    for (int i = 0; i < 4; ++i)
    {
        g.setColour (ink::quiet);
        g.setFont (look.font (14.0f, true));
        g.drawText ((host.isApp() ? appGroupNames : groupNames)[i], groupX[i], groupTop, groupWidth[i], 18, juce::Justification::centredLeft);
        if (i > 0)
        {
            g.setColour (ink::edge);
            g.fillRect (groupX[i] - 10, groupTop + 2, 1, 136);
        }
    }
    g.setColour (ink::quiet);
    g.setFont (look.font (16.0f, true));
    const int digits = juce::GlyphArrangement::getStringWidthInt (look.font (52.0f, true), bpm.getText());
    g.drawText ("BPM", bpm.getX() + digits + 8, bpm.getBottom() - 27, 40, 20, juce::Justification::centredLeft);

    if (session.source() != nullptr)            // its name moves down here once the take's is on the header
    {
        g.setColour (ink::text);
        g.setFont (look.font (19.0f, true));
        g.drawText ("Tahdistin", groupX[3], groupTop + 106, 90, 28, juce::Justification::centredLeft);
        g.strokePath (heartbeat ({ (float) groupX[3] + 96.0f, (float) groupTop + 107.0f, 60.0f, 24.0f }), juce::PathStrokeType (1.75f, juce::PathStrokeType::curved));
    }

    auto line = hintLine();
    g.setColour (ink::quiet);
    g.setFont (look.font (14.0f));
    if (session.songBpm() > 0.0 && ! host.isApp())
        g.drawText ("Song " + juce::String (session.songBpm(), 2) + " BPM", line.removeFromRight (120), juce::Justification::centredRight);
    g.setColour (session.problem().isNotEmpty() ? ink::record.darker (0.25f) : ink::text);
    g.drawText (message(), line, juce::Justification::centredLeft);
}

void Window::paintOverChildren (juce::Graphics& g)
{
    if (dropping)
    {
        g.setColour (ink::pace);
        g.drawRect (trace.getBounds(), 4);
    }
}

void Window::resized()
{
    int x = 436;
    for (const auto& [c, w] : std::initializer_list<std::pair<juce::Component*, int>> { { &load, 62 }, { &record, 88 } })
    {
        c->setBounds (x, 32, w, 34);
        x += w + 8;
    }
    undo.setBounds (712, 32, 34, 34);
    redo.setBounds (750, 32, 34, 34);
    toPlaylist.setBounds (800, 32, 146, 34);

    trace.setBounds (20, 100, width - 40, 270);

    x = 34;
    for (const auto& [c, w] : std::initializer_list<std::pair<juce::Component*, int>> { { &play, 64 }, { &click, 58 }, { &compare, 100 }, { nullptr, 22 },
             { &remove, 72 }, { &silence, 76 }, { &fadeIn, 76 }, { &fadeOut, 80 }, { &keep, 118 }, { &noiseHere, 112 }, { &trim, 80 } })
    {
        if (c != nullptr)
            c->setBounds (x, 380, w, 30);
        x += w + (c != nullptr ? 6 : 0);
    }

    // Rate
    const int row1 = groupTop + 20, row2 = groupTop + 76, row3 = groupTop + 109;
    bpm.setBounds (groupX[0], row1 - 2, 150, 54);
    detect.setBounds (groupX[0], row2, 110, 27);
    fit.setBounds (groupX[0] + 234, row1 + 14, 104, 28);
    for (int i = 0; i < (int) counts.size(); ++i)
        counts[(size_t) i].setBounds (groupX[0] + i * 57, row2, 53, 27);
    inBar.setBounds (groupX[0], row3, 166, 29);
    earlier.setBounds (groupX[0] + 172, row3, 80, 29);
    later.setBounds (groupX[0] + 258, row3, 80, 29);

    const int tall = 36, y[] { groupTop + 22, groupTop + 62, groupTop + 102 };
    on.setBounds (groupX[1], y[0], 94, tall);
    extreme.setBounds (groupX[1] + 100, y[0], groupWidth[1] - 100, tall);
    timing.setBounds (groupX[1], y[1], groupWidth[1], tall);
    loudness.setBounds (groupX[1], y[2], groupWidth[1], tall);
    noise.setBounds (groupX[2], y[0], groupWidth[2], tall);
    clicks.setBounds (groupX[2], y[1], groupWidth[2], tall);
    peaks.setBounds (groupX[2], y[2], groupWidth[2], tall);
    withSong.setBounds (groupX[3], y[0], groupWidth[3], tall);
    sound.setBounds (groupX[3], y[0], 100, tall);
    level.setBounds (groupX[3] + 106, y[0], groupWidth[3] - 106, tall);
    songTempo.setBounds (groupX[3], y[1], groupWidth[3], tall);
    startBar.setBounds (groupX[3], y[1], groupWidth[3], tall);
}

//==============================================================================
void Window::playOrStop()
{
    if (session.player.isListening())
        session.player.stop();
    else if (session.source() != nullptr && ! session.isRecording())
    {
        if (host.isApp())
        {
            const juce::String problem = host.openSound (false);
            session.complain (problem);
            if (problem.isNotEmpty())
                return;
        }
        const bool chosen = trace.selection().any();
        session.player.listen (chosen ? session.toHeard (trace.selection().from) : trace.cursor());
    }
    refresh();
}

void Window::cutOut()
{
    const Selection s = trace.selection();
    trace.select ({});                                  // what moves up into its place wasn't selected
    session.remove (s);
}

void Window::trimEnds()
{
    trace.select ({});
    if (session.trimEnds())
        trace.showAll();
    else
    {
        sent = session.endsAreUnclear() ? "Can't tell the noise from the playing here. Drag over the part you don't want and press Delete."
                                        : "Nothing to trim: the take begins and ends with playing.";
        hint.clear();
        refresh();
    }
}

void Window::pressRecord()
{
    sent.clear();
    if (session.isRecording() && session.player.recording() != Player::Recording::waiting)
        session.stopRecording();
    else if (! host.isApp())
        session.record (session.isRecording());
    else
        replaceTake ([this]
        {
            if (const juce::String problem = host.openSound (true); problem.isNotEmpty())
                session.complain (problem);
            else
                session.record (true);
        });
}

void Window::pressLevel()
{
    const bool now = ! level.getToggleState();
    level.setToggleState (now, juce::dontSendNotification);
    levelSince = juce::Time::getMillisecondCounter();
    loudest = 0.0f;
    if (const juce::String problem = host.watchInput (now); now)
    {
        if (problem.isNotEmpty())
            level.setToggleState (false, juce::dontSendNotification);
        session.complain (problem);
    }
    repaint (34, 24, 110, 56);
    repaint (hintLine());
}

/** The app's level: holds the loudest moment, and notices when the input has gone or was forgotten. */
void Window::followLevel()
{
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    const bool shows = level.getToggleState(), recording = session.isRecording();
    const float comesIn = shows || recording ? session.player.inputLevel() : 0.0f, held = loudest;
    if (comesIn >= loudest || now - loudestAt > holdsLoudest)
    {
        loudest = comesIn;
        loudestAt = now;
    }
    if (std::abs (std::sqrt (loudest) - std::sqrt (held)) > 0.005f)
        repaint (34, 24, 110, 56);

    if (shows && ! recording && ! host.watchesInput())
    {
        level.setToggleState (false, juce::dontSendNotification);
        if (! session.player.isListening() && now - levelSince > 1000)     // listening needs the sound card for itself
            pressLevel();                               // it is back at once, or says why not
    }
    else if (recording)
        levelSince = now;
    else if (shows && now - levelSince > levelLasts)
        pressLevel();

    if (const juce::String advice = levelMessage(); advice != shownAdvice)
    {
        shownAdvice = advice;
        repaint (hintLine());
    }
}

juce::String Window::levelMessage() const
{
    if (session.isRecording())
        return host.isApp() && loudest >= tooLoud ? "Too loud: the recording distorts. Stop, turn the input down on your sound card, and play it again." : juce::String();
    if (! level.getToggleState())
        return {};
    if (loudest < 0.003f)
        return "Nothing comes in yet. Play something. If it stays like this, choose another input under Sound card.";
    if (loudest >= tooLoud)
        return "Too loud: it distorts. Turn the input down on your sound card.";
    const juce::String loud = "Loudest: " + juce::String (juce::roundToInt (juce::Decibels::gainToDecibels (loudest))) + " dB. ";
    return loud + (loudest < 0.06f ? "That is quiet, so turn the input up on your sound card." : loudest > 0.8f ? "That is close to too loud, so turn the input down a little." : "That is good. Press Record when you are ready.");
}

/** By another one: a file, or what is recorded now. */
void Window::replaceTake (std::function<void()> go)
{
    if (host.beforeReplacing)
        host.beforeReplacing ([self = juce::Component::SafePointer<Window> (this), go = std::move (go)] { if (self != nullptr) go(); });
    else
        go();
}

void Window::send()
{
    const juce::File file = session.writeWav (Session::standardFolder());
    if (file == juce::File())
        sent = "The file couldn't be written to " + Session::standardFolder().getFullPathName() + ".";
    else if (host.toPlaylist && host.toPlaylist (file))
    {
        session.set (settingWithSong, 0.0f);            // or it would be heard twice
        if (onSetting)
            onSetting (settingWithSong);
        sent = "On the Playlist, starting on a bar line. Play with song is off now, so you don't hear it twice.";
    }
    else
        sent = "Saved as " + file.getFullPathName();
    hint.clear();
    refresh();
}

bool Window::key (const juce::KeyPress& k)
{
    const bool app = host.isApp();
    if (session.isRecording())
    {
        if (app && k == juce::KeyPress::spaceKey)
            pressRecord();
        return app;                             // R once more is one that is held down, and must not end what it began
    }
    if (app && k == juce::KeyPress ('r'))
        pressRecord();
    else if (app && k == juce::KeyPress ('o', juce::ModifierKeys::commandModifier, 0))
        choose();
    else if (app && k == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
    {
        if (toPlaylist.isEnabled())
            send();
    }
    else if (k == juce::KeyPress::spaceKey)
        playOrStop();
    else if ((k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) && remove.isEnabled())
        cutOut();
    else if (k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        session.undo();
    else if (k == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0) || k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0))
        session.redo();
    else if (k == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0) && session.isShown())
        trace.select ({ 0, session.cuts().length() });
    else if (k == juce::KeyPress::escapeKey)
        trace.select ({});
    else
        return false;
    return true;
}

//==============================================================================
void Window::explain (juce::Component* under)
{
    juce::String text;
    if (under != &trace)                        // there the line says how the take is doing
        for (auto* c = under; c != nullptr && c != this && text.isEmpty(); c = c->getParentComponent())
            text = c->getHelpText();
    if (under != nullptr && under == answers)   // it was pressed, and now the line says what came of it
        text.clear();
    else if (text.isNotEmpty())
        answers = nullptr;
    if (hint != text)
    {
        hint = text;
        repaint (hintLine());
    }
}

void Window::mouseMove (const juce::MouseEvent& e) { explain (e.eventComponent); }
void Window::mouseExit (const juce::MouseEvent&) { explain (nullptr); }

void Window::mouseDown (const juce::MouseEvent& e)
{
    if (e.eventComponent != &toPlaylist)
        sent.clear();
    dragsOut = false;
    if (! e.mods.isPopupMenu() || ! host.menu)
        return;
    for (const auto& [c, setting] : std::initializer_list<std::pair<juce::Component*, Setting>> { { &on, settingOn }, { &timing, settingTiming }, { &loudness, settingLoudness }, { &extreme, settingExtreme },
             { &noise, settingNoise }, { &clicks, settingClicks }, { &peaks, settingPeaks }, { &withSong, settingWithSong } })
        if (e.eventComponent == c || c->isParentOf (e.eventComponent))
            host.menu (setting, *this);
}

void Window::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != &toPlaylist || dragsOut || ! toPlaylist.isEnabled() || e.getDistanceFromDragStart() < 12)
        return;
    dragsOut = true;
    const juce::File file = session.writeWav (Session::standardFolder());
    if (file != juce::File())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, &toPlaylist);
}

void Window::setDropping (bool now)
{
    dropping = now;
    repaint();
}

void Window::choose()
{
    dialog.show (*this, "Load a recording", Session::extensions(), [this] (const juce::File& file) { replaceTake ([this, file] { session.load (file); }); });
}

bool Window::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! session.isRecording() && files.size() > 0;             // what can't be read gets an answer, not silence
}

void Window::filesDropped (const juce::StringArray& files, int, int)
{
    setDropping (false);
    const juce::File file (files[0]);
    if (juce::WildcardFileFilter (Session::extensions(), {}, {}).isFileSuitable (file))
        replaceTake ([this, file] { session.load (file); });
    else
        session.complain (Session::unreadable (file.getFileName()));
}

} // namespace julienne::tahdistin
