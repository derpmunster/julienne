#include "Window.h"
#include "PhoneFile.h"

namespace julienne::tahdistin
{

namespace
{

// The level is held for a while to be read, and turns itself off when it was forgotten.
constexpr juce::uint32 holdsLoudest = 4000, levelLasts = 5 * 60 * 1000;        // ms
constexpr juce::uint32 twice = 500;            // ms: a second press so soon is a double-click, and not another wish
constexpr float tooLoud = 0.99f;
constexpr double noTempo = 29.0;               // the song's, one below the slowest there is
constexpr int gridPlaces[] { 0, 2, 4, 3 };

juce::String length (double seconds)
{
    const int s = juce::roundToInt (seconds);
    return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2);
}

juce::String tempo (double bpm) { return juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.05 ? 0 : 1); }
juce::String percent (float v) { return juce::String (juce::roundToInt (100.0f * v)) + " %"; }
juce::String few (double seconds) { return juce::String (seconds, seconds < 0.95 ? 2 : 1) + " s"; }

} // namespace

//==============================================================================
Window::Window (Session& s, HostTools tools) : session (s), host (std::move (tools)), preferences (host.preferences), trace (s, look)
{
    setLookAndFeel (&look);
    setOpaque (true);
    const bool app = host.isApp();

    // Loading, recording and undo.
    button (load, "load", juce::String ("Choose a recording. You can also drop one anywhere on this window.") + (app ? " Key: Ctrl+O" : ""), [this] { choose(); });
    button (record, "record", app ? "Record what you play. R starts it, the space bar ends it." : "Record what comes into this mixer track, together with the song.", [this] { pressRecord(); });
    button (cancel, "cancel", "Don't record after all. Key: Esc", [this] { session.stopRecording(); });
    button (undo, "undo", "Take back the last thing that you did. Key: Ctrl+Z", [this] { travel (true); });
    button (redo, "redo", "Do again what was taken back. Key: Ctrl+Y", [this] { travel (false); });

    // The paper and what one listens with.
    trace.onClick = [this] { choose(); };
    trace.onSelect = [this]
    {
        if (trace.selection().any() && event != Event::selected)
            tell (Event::selected);
        else if (! trace.selection().any() && event == Event::selected)
            tell (Event::nothing);
        refresh();
    };
    trace.onPlace = [this] (double t) { if (session.player.isListening()) session.player.listen (t); };
    trace.onKey = [this] (const juce::KeyPress& k) { return key (k); };
    addAndMakeVisible (trace);
    button (wider, "wider", "See more of the take at once. Key: -", [this] { trace.zoom (2.0, 0.5f * (float) trace.getWidth()); refresh(); });
    button (closer, "closer", "See less of the take, but larger. Key: +", [this] { trace.zoom (0.5, 0.5f * (float) trace.getWidth()); refresh(); });
    button (everything, "all", "See the whole take.", [this] { trace.showAll(); refresh(); });
    wider.setButtonText (juce::String::charToString (0x2212));
    button (play, "play", "Listen from the blue mark, or to what is selected. Key: space bar", [this] { playOrStop(); });
    button (metronome, "click", "A click on the beats while you listen here, never in the song. Key: M", [this] { session.player.click = ! session.player.click; refresh(); });
    button (before, "before", "Hear and see it as it was recorded. Key: B switches between the two.", [this] { session.setCompare (true); });
    button (after, "after", "Hear and see it with everything that you did. Key: B switches between the two.", [this] { session.setCompare (false); });
    button (trim, "trim", "Cut off what is empty before the first note and after the last one. Key: E", [this] { trimEnds(); });
    button (findTakes, "findTakes", "Several takes in one recording? See where each one is, and which is played best. Nothing is removed by that. Key: K", [this] { lookForTakes(); });
    trace.onTake = [this] (int i) { chooseTake (i); };
    button (purposeChip, "purpose", "What this recording is for. It only sets where the amounts start.", [this] { open (Panel::purposes); });

    // What can be done with a selection.
    addChildComponent (selectionBar);
    button (remove, "delete", "Take it out. What comes after it moves up and stays on the beat. Key: Delete", [this] { cutOut(); });
    const auto onSelection = [this] (const juce::String& done, auto act)
    {
        return [this, done, act]
        {
            const Selection chosen = trace.selection();
            (session.*act) (chosen);
            tell (Event::words, done + " " + few (session.toHeard (chosen.to) - session.toHeard (chosen.from)) + ". Undo takes it back.");
        };
    };
    button (silence, "silence", "Make it silent. What comes after it stays where it is.", onSelection ("Silenced", &Session::silence));
    button (fadeIn, "fadeIn", "Let it grow from silence.", onSelection ("Faded in over", &Session::fadeIn));
    button (fadeOut, "fadeOut", "Let it fade to silence.", onSelection ("Faded out over", &Session::fadeOut));
    button (keep, "keep", "Delete everything except this part.", [this]
    {
        const Selection chosen = trace.selection();
        trace.select ({});
        session.keepOnly (chosen);
        trace.showAll();
        tell (Event::words, "Only the selected part is left. Undo brings the rest back.");
    });
    button (noiseHere, "noiseHere", "Nobody plays here: Clean then removes exactly this sound.", [this]
    {
        session.learnNoise (trace.selection());
        trace.select ({});
        open (Panel::clean);
        tell (Event::cleaned, "Now this sound is taken out of the whole take.");
    });
    button (leave, "leave", "Quantize doesn't touch this part. Press it again to quantize it too.", [this]
    {
        const bool left = session.leaveAsPlayed (trace.selection());
        tell (Event::words, left ? "This part stays as you played it, whatever Quantize does." : "Quantize works on this part too.");
    });

    // The four.
    button (clean, "clean", "Take noise and crackle away, and cut the empty ends. Press again to have them back. Key: C", [this] { pressClean(); });
    button (find, "find", "Look for the tempo and the bars. Nothing in the recording changes. Key: F", [this] { findBeat(); });
    button (quantize, "quantize", "Move the strums onto the beat. Press again to have them as you played them. Key: Q", [this] { pressQuantize(); });
    button (send, "send", app ? "Save the finished take. Saving again updates that file, never your recording. You can also drag it from here. Key: Ctrl+S"
                              : "Put it on the Playlist as an audio clip. You can also drag it there from here.", [this] { if (! dragsOut) save(); });
    button (saveAs, "saveAs", juce::String ("Choose the name and the place") + (canWriteMp3() ? ", and WAV or MP3." : ".") + " Key: Ctrl+Shift+S", [this] { chooseName(); });
    saveAs.setVisible (app);
    for (auto* b : { &clean, &find, &quantize, &send })
        b->getProperties().set ("size", 23.0f);
    if (app)
        for (auto* b : { &send, &saveAs })
        {
            b->getProperties().set ("size", 19.0f);
            b->getProperties().set ("disk", b == &saveAs ? "as" : "");
        }
    button (cleanMore, "cleanMore", "Show how much Clean takes away. Nothing happens by that.", [this] { open (Panel::clean); });
    button (quantizeMore, "quantizeMore", "Show how far Quantize moves the strums. Nothing happens by that.", [this] { open (Panel::quantize); });
    button (sendMore, "sendMore", "Show how it is saved. Nothing happens by that.", [this] { open (Panel::save); });
    for (auto* b : { &cleanMore, &quantizeMore, &sendMore })
    {
        b->getProperties().set ("size", 16.0f);
        b->getProperties().set ("plain", true);
    }
    button (tapButton, "tap", "Tap it in time with your playing, four times or more. Key: T", [this] { tap(); });

    bpm.setComponentID ("bpm");
    bpm.setHelpText ("The tempo of the take. Click to type it, if you know it.");
    bpm.setFont (look.type (24.0f, true));
    bpm.setBorderSize ({});
    bpm.setEditable (true, false, false);           // what was typed counts, also without Enter
    bpm.setJustificationType (juce::Justification::centredLeft);
    bpm.setColour (juce::TextEditor::highlightColourId, ink::pace.withAlpha (0.25f));
    bpm.onEditorShow = [this]
    {
        if (auto* e = bpm.getCurrentTextEditor())
        {
            e->setInputRestrictions (6, "0123456789.,");
            e->setJustification (juce::Justification::centredLeft);
        }
        refresh();
    };
    // Later: what was typed is handed over only after this, and a refresh would overwrite it.
    bpm.onEditorHide = [this] { juce::MessageManager::callAsync ([w = juce::WeakReference<Window> (this)] { if (w != nullptr) w->refresh(); }); };
    bpm.onTextChange = [this] { typeTempo (bpm.getText()); };
    addAndMakeVisible (bpm);

    // The panel: what it is for.
    button (detailsButton, "details", "Finer controls for the same thing.", [this]
    {
        auto& d = details[(size_t) panel];
        d = ! d;
        preferences.set ("details" + juce::String ((int) panel), d);
        refresh();
    });
    detailsButton.getProperties().set ("plain", true);
    detailsButton.getProperties().set ("right", true);
    detailsButton.getProperties().set ("size", 18.0f);
    for (size_t i = 0; i < details.size(); ++i)
        details[i] = preferences.get ("details" + juce::String ((int) i));
    for (size_t i = 0; i < purposes.size(); ++i)
    {
        const Purpose& p = standardPurposes()[i];
        purposes[i].setButtonText (p.name);
        purposes[i].getProperties().set ("card", p.about);
        button (purposes[i], "for", "It only sets where the amounts start. Nothing in the recording changes yet.", [this, i] { choosePurpose (standardPurposes()[i]); });
    }
    button (same, "same", "Do to this take what you did to the last one. One Undo takes it all back.", [this]
    {
        session.sameAsLast();
        open (session.habit().quantized ? Panel::quantize : Panel::clean);
        tell (Event::same);
        reported (settingOn);
    });
    button (own, "own", "Starting amounts that you saved by a name of your own.", [this] { showOwn(); });
    own.setButtonText (juce::String ("My own ") + juce::String::charToString (0x25be));
    ownName.setComponentID ("ownName");
    ownName.setHelpText ("Type a name and press Enter. Esc calls it off.");
    ownName.setFont (look.type (18.0f, true));
    ownName.setEditable (true, false, false);
    ownName.setColour (juce::Label::backgroundColourId, ink::paper);
    ownName.setColour (juce::Label::outlineColourId, ink::pace);
    ownName.onEditorHide = [this]
    {
        juce::MessageManager::callAsync ([w = juce::WeakReference<Window> (this)]
        {
            if (w == nullptr)
                return;
            const juce::String name = w->ownName.getText().trim().substring (0, 40);
            w->ownName.setVisible (false);
            w->ownName.setText ({}, juce::dontSendNotification);
            if (name.isNotEmpty())
                w->saveOwn (name);
            w->refresh();
        });
    };
    addChildComponent (ownName);

    // Clean.
    amount (noise, settingNoise, "noise", "Noise", "Hiss, static and mains hum. Too much removal dulls the pick.");
    amount (clicks, settingClicks, "clicks", "Crackle", "Clicks, crackle and pops. Too much removal dulls the pick.");
    amount (peaks, settingPeaks, "peaks", "Loud spikes", "Brings single strokes that stick out down to the rest.");
    ends.getProperties().set ("tick", true);
    button (ends, "ends", "Whether Clean also cuts what is empty before the first note and after the last one.", [this]
    {
        session.setCutsEnds (! session.cutsEnds());
        if (session.isCleanPressed())
            tell (Event::cleaned);
        refresh();
    });
    button (fromRecording, "fromRecording", "Tahdistin finds places without playing by itself.", [this]
    {
        if (! session.isNoiseChosen())
            return;
        session.learnNoise ({});
        tell (Event::cleaned, "The noise is measured from the whole recording.");
    });
    button (fromSelection, "fromSelection", "Drag over a place where nobody plays, then press this.", [this]
    {
        if (trace.selection().any())
        {
            session.learnNoise (trace.selection());
            trace.select ({});
            tell (Event::cleaned, "Now this sound is taken out of the whole take.");
        }
        else if (! session.isNoiseChosen())
            tell (Event::words, "First drag over a place on the paper where nobody plays.");
    });

    // The beat.
    for (size_t i = 0; i < counts.size(); ++i)
        button (counts[i], "count", "Hear the take with the metronome counted like this. Press again to stop. Key: " + juce::String ((int) i + 1), [this, i] { pickCount ((int) i); });
    field (inBar, "inBar", "Beats in a bar", 2.0, 7.0, "4 for most songs, 3 for a waltz, 2 for 6/8. Click to type, or drag.");
    inBar.setChangeNotificationOnlyOnRelease (true);
    inBar.onValueChange = [this] { session.setBeatsInBar (juce::roundToInt (inBar.getValue())); tell (Event::picked); reported (settingOn); };
    button (earlier, "earlier", "The strong beat comes one beat earlier. Key: [", [this] { moveBar (-1); });
    button (later, "later", "The strong beat comes one beat later. Key: ]", [this] { moveBar (1); });
    earlier.setButtonText (juce::String::charToString (0x25c2) + " Beat 1");
    later.setButtonText (juce::String ("Beat 1 ") + juce::String::charToString (0x25b8));
    field (songTempo, "songTempo", "Song tempo", noTempo, 300.0, app ? "The tempo of the song that this is for, if there is one." : "FL Studio's tempo.");
    songTempo.textFromValueFunction = [] (double v) { return v <= noTempo ? juce::String ("None") : juce::String (v, std::abs (v - std::round (v)) < 0.005 ? 0 : 2); };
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
        if (host.songTempo)
            host.songTempo (typed);
        refresh();
    };
    exactly.getProperties().set ("tick", true);
    button (exactly, "exactly", "Give the take exactly the song's tempo, so they stay together to the end.", [this]
    {
        session.useSongBpm (! exactly.getToggleState());
        tell (Event::tempo);
    });

    // Quantize.
    button (feel, "feel", "Strums go to where you usually play them. Your swing and your push stay.", [this] { toggle (settingExtreme, false); });
    button (grid, "grid", "Strums go exactly onto the beat and its parts, and get evenly loud.", [this] { toggle (settingExtreme, true); });
    amount (timing, settingTiming, "timing", "How much", "How far each strum moves to its place. 100 is all the way.");
    amount (loudness, settingLoudness, "loudness", "Even loudness", "How far strums that are too loud or too soft come to the usual level.");
    timing.getProperties().set ("pacing", true);
    loudness.getProperties().set ("pacing", true);
    constexpr const char* gridNames[] { "Auto", "8ths", "16ths", "Triplets" };
    for (size_t i = 0; i < gridSteps.size(); ++i)
    {
        gridSteps[i].setButtonText (gridNames[i]);
        button (gridSteps[i], "step", "How finely The grid divides a beat. Auto takes what you play.", [this, i] { session.setGrid (gridPlaces[i]); refresh(); });
    }

    // Takes.
    for (size_t i = 0; i < takeButtons.size(); ++i)
        button (takeButtons[i], "take", "Hear this take. Press again to stop.", [this, i] { chooseTake ((int) i); });
    button (keepOne, "keepTake", "Remove everything but this take. Press again to have the whole recording back.", [this] { keepTake(); });
    keepAtOnce.getProperties().set ("tick", true);
    keepsAtOnce = preferences.get ("keepAtOnce");
    button (keepAtOnce, "keepAtOnce", "Find takes then removes everything but the best one by itself. Undo brings the rest back.", [this]
    {
        keepsAtOnce = ! keepsAtOnce;
        preferences.set ("keepAtOnce", keepsAtOnce);
        refresh();
    });
    field (pause, "pause", "Pause between takes", 0.0, 10.0, "How long nobody plays between two takes. Shorter finds more takes. Double-click for Auto.");
    pause.setRange (0.0, 10.0, 0.1);
    pause.textFromValueFunction = [] (double v) { return v < 0.25 ? juce::String ("Auto") : juce::String (v, 1) + " s"; };
    pause.valueFromTextFunction = [] (const juce::String& t) { return t.replaceCharacter (',', '.').getDoubleValue(); };
    pause.updateText();
    pause.setChangeNotificationOnlyOnRelease (true);
    pause.setDoubleClickReturnValue (true, 0.0);
    pause.onValueChange = [this]
    {
        const bool kept = session.keptTake() >= 0;
        if (kept)
            session.keepAllTakes();
        session.setPause (pause.getValue() < 0.25 ? 0.0 : pause.getValue());
        take = -1;
        trace.select ({});
        tell (Event::takes);
    };

    // Save.
    isMp3 = canWriteMp3() && preferences.get ("mp3");
    button (wav, "wav", "Keeps every detail. For FL Studio and other music programs.", [this] { chooseKind (false); });
    button (mp3, "mp3", "A small file, to send to a friend.", [this] { chooseKind (true); });
    button (showFile, "showFile", "Open the folder that it is in.", [this] { if (file.exists()) file.revealToUser(); });
    button (withSongInstead, "withSongInstead", "The take plays from here again, and FL Studio can automate its amounts.", [this]
    {
        toggle (settingWithSong, true);
        tell (Event::words, "It plays with the song from here. Mute the clip on the Playlist, or you hear it twice.");
    });
    for (auto* b : std::initializer_list<juce::TextButton*> { &before, &fromRecording, &feel, &gridSteps[0], &wav })
        b->getProperties().set ("segment", 0);
    for (auto* b : { &gridSteps[1], &gridSteps[2] })
        b->getProperties().set ("segment", 1);
    for (auto* b : std::initializer_list<juce::TextButton*> { &after, &fromSelection, &grid, &gridSteps[3], &mp3 })
        b->getProperties().set ("segment", 2);

    // The last line.
    withSong.getProperties().set ("tick", true);
    if (app)
    {
        button (sound, "sound", "Choose where your guitar is plugged in, and where you listen.", [this] { host.chooseSound (sound); });
        button (level, "level", "See how loud your guitar comes in, before you record. You don't hear it.", [this] { pressLevel(); });
    }
    else
    {
        button (withSong, "withSong", "It plays in its place in the song, instead of what comes into this track.", [this] { toggle (settingWithSong, ! session.isOn (settingWithSong)); });
        field (startBar, "startBar", "Starts in bar", 1.0, 999.0, "The song's bar that the first bar of the take plays in.");
        startBar.setChangeNotificationOnlyOnRelease (true);
        startBar.setSkewFactorFromMidPoint (40.0);
        startBar.onValueChange = [this] { session.setStartBar (juce::roundToInt (startBar.getValue())); };
    }

    // As it was left.
    std::vector<Purpose> mine;
    if (const Purpose* const p = purposeNamed (session.purpose, mine))
        purpose = *p;
    source = session.source();
    if (source != nullptr)
        panel = session.isQuantized() ? Panel::quantize : session.isDetected() ? Panel::find : session.isCleaned() ? Panel::clean : Panel::purposes;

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

juce::TextButton& Window::button (juce::TextButton& b, const char* id, const juce::String& help, std::function<void()> action)
{
    b.setComponentID (id);
    b.setHelpText (help);
    b.setWantsKeyboardFocus (false);            // the space bar belongs to the host
    b.setMouseClickGrabsKeyboardFocus (false);
    const bool often = &b == &tapButton || &b == &undo || &b == &redo || &b == &earlier || &b == &later || &b == &closer || &b == &wider || b.getComponentID() == "take";
    b.onClick = [this, &b, often, action = std::move (action)]
    {
        const juce::uint32 now = juce::Time::getMillisecondCounter();
        const bool again = ! often && pressed == &b && now - pressedAt < twice;
        pressed = &b;
        pressedAt = now;
        if (again)
            return;
        takeTyped();
        if (&b != &tapButton)
            takeTaps();
        action();
        repaintLines();
    };
    addAndMakeVisible (b);
    return b;
}

void Window::field (Field& slider, const char* id, const char* name, double from, double to, const juce::String& help)
{
    slider.setComponentID (id);
    slider.setName (name);
    slider.setHelpText (help);
    slider.setSliderStyle (juce::Slider::LinearBar);
    slider.setRange (from, to, 1.0);
    slider.setWantsKeyboardFocus (false);
    addAndMakeVisible (slider);
}

void Window::amount (Field& slider, Setting setting, const char* id, const char* name, const juce::String& help)
{
    field (slider, id, name, 0.0, 100.0, help);
    slider.setTextValueSuffix (" %");
    slider.getProperties().set ("amount", true);
    slider.setDoubleClickReturnValue (true, 100.0 * Session::standard (setting));
    slider.onHold = [this] (bool) { turning = nullptr; };
    slider.onValueChange = [this, &slider, setting] { turn (slider, setting); };
}

/** One turn is one step to undo, whether it was dragged, scrolled or typed. */
void Window::turn (Field& slider, Setting setting)
{
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    const bool begins = turning != &slider || (! slider.isMouseButtonDown (true) && now - turnedAt > 700);
    turning = &slider;
    turnedAt = now;
    const bool cleaned = session.isCleaned();
    session.adjust (setting, (float) (slider.getValue() / 100.0), begins);
    if (session.isCleaned() != cleaned)
        reported (settingClean);
    reported (setting);
    refresh();
}

void Window::reported (Setting s) { if (onSetting) onSetting (s); }

void Window::toggle (Setting setting, bool on)
{
    session.adjust (setting, on ? 1.0f : 0.0f, true);
    reported (setting);
    refresh();
}

void Window::travel (bool back)
{
    const juce::String what = back ? session.undoName() : session.redoName();
    back ? session.undo() : session.redo();
    source = session.source();                  // an older one isn't a new take
    quantizeWhenCounted = false;
    tell (Event::words, (back ? "Taken back: " : "Done again: ") + what + ".");
    for (const Setting s : { settingOn, settingClean })
        reported (s);
}

//==============================================================================
bool Window::isIdle() const { return session.source() != nullptr && ! session.isRecording(); }
bool Window::isCounted() const { return isIdle() && session.isShown() && session.outcome()->correction.bpm > 0.0; }
bool Window::isBusyCounting() const { return isIdle() && session.isDetected() && session.isWorking() && ! session.isLoading(); }
bool Window::isSaved() const { return file != juce::File() && savedEdition == session.edition() && session.source() != nullptr; }

Window::Next Window::next() const
{
    if (! isIdle() || session.isLoading() || isSaved())
        return Next::nothing;
    const auto o = session.outcome();
    if (session.isQuantized())
        return Next::save;
    if (session.isDetected())
    {
        if (isCounted())
            return o->sure || o->analysis->readings.size() < 2 ? Next::quantize : Next::count;
        return Next::nothing;
    }
    if (session.isCleaned())
        return purpose.name.isEmpty() || ! purpose.quantizes ? Next::save : Next::find;
    if (session.takes() != nullptr && session.takes()->parts.size() > 1 && session.keptTake() < 0 && take >= 0)
        return Next::keep;
    if (session.keptTake() >= 0 && purpose.name.isEmpty())
        return Next::find;
    if (session.habit().any() && ! session.isWorkedOn())
        return Next::same;
    if (purpose.name.isNotEmpty())
        return purpose.quantizes ? Next::find : Next::clean;
    return Next::purpose;
}

juce::String Window::nameOf (int i) const
{
    const auto& readings = session.outcome()->analysis->readings;
    const guitar::Reading &r = readings[(size_t) i], &first = readings[0];
    const juce::String bpmOf = juce::String (juce::roundToInt (r.bpm()));
    if (i == 0 || r.beatsInBar != first.beatsInBar || std::abs (r.bpm() / juce::jmax (1.0, first.bpm()) - 1.0) > 0.04)
        return bpmOf + " in " + juce::String (r.beatsInBar);
    // The same tempo: then beat 1 is on another beat, or all beats are parts of a beat away from those of the first.
    if (r.beats.empty() || first.beats.empty() || first.firstBar >= (int) first.beats.size() || r.firstBar >= (int) r.beats.size())
        return bpmOf + ", other bars";
    double off = std::remainder ((r.beats[(size_t) r.firstBar] - first.beats[(size_t) first.firstBar]) * r.bpm() / 60.0, (double) r.beatsInBar);
    const juce::String where = off > 0.0 ? " later" : " earlier";
    off = std::abs (off);
    if (off > 0.12 && off < 0.9)
    {
        juce::String part = " 1/6";
        for (const auto& [size, name] : { std::pair (0.25, " 1/4"), std::pair (1.0 / 3.0, " 1/3"), std::pair (0.5, " 1/2"), std::pair (2.0 / 3.0, " 2/3"), std::pair (0.75, " 3/4") })
            if (std::abs (off - size) < 0.05)
                part = name;
        return bpmOf + "," + part + where;
    }
    if (std::abs (off - 1.0) <= 0.12)
        return bpmOf + ", beat 1" + where;
    if (off > 1.0)
        return bpmOf + ", " + juce::String (off, std::abs (off - std::round (off)) < 0.12 ? 0 : 1) + " beats" + where;
    return bpmOf + ", other bars";
}

juce::String Window::habitName() const
{
    const Habit& h = session.habit();
    juce::StringArray parts;
    if (h.cleaned)
        parts.add ("clean");
    if (h.trimmed)
        parts.add ("trim ends");
    if (h.quantized)
        parts.add ("quantize " + percent (session.get (settingTiming)));
    return parts.isEmpty() ? juce::String ("Same as last take") : "Same as last take: " + parts.joinIntoString (", ");
}

//==============================================================================
void Window::refresh()
{
    // Something new to look at?
    if (session.isRecording())
    {
        recorded = true;
        file = juce::File();
        writes.clear();
    }
    if (session.source() != source && ! session.isRecording())
    {
        source = session.source();
        file = juce::File();
        writes.clear();
        quantizeWhenCounted = false;
        taps.clear();
        zoomedFor = nullptr;
        keepWhenFound = false;
        takesSeen = nullptr;
        take = -1;
        panel = Panel::purposes;
        event = recorded ? Event::recorded : Event::loading;
    }
    if (! session.isRecording() && ! session.isLoading())
        recorded = false;
    if (! session.isWorking() && isIdle())
    {
        if (std::exchange (quantizeWhenCounted, false) && ! session.isQuantized() && session.canQuantize())
        {
            session.quantize (true, purpose.exactly);
            reported (settingOn);
            tell (Event::quantized);
            return;
        }
        if (const FoundTakes* const found = session.takes(); found != takesSeen)
        {
            // Undo and redo bring back what was already seen.
            takesSeen = found;
            take = found == nullptr ? -1 : session.keptTake() >= 0 ? session.keptTake() : found->takes.best;
            if (found != nullptr && event == Event::takes)
            {
                if (std::exchange (keepWhenFound, false) && take >= 0 && found->parts.size() > 1)
                    return keepTake();
                if (found->parts.size() > 1)
                    trace.select (session.placeOfTake (take));
                return tell (Event::takes);             // selecting says something else
            }
        }
        showBars();
    }

    const auto o = session.outcome();
    const bool idle = isIdle() && ! session.isLoading(), known = idle && o != nullptr && ! o->preliminary && session.isShown(), counted = isCounted();
    const Next then = next();
    const auto says = [] (juce::Component& c, const char* what, bool yes)
    {
        if ((bool) c.getProperties()[what] != yes)
        {
            c.getProperties().set (what, yes);
            c.repaint();
        }
    };
    const auto on = [] (juce::Button& b, bool yes) { b.setToggleState (yes, juce::dontSendNotification); };
    const auto sign = [] (juce::juce_wchar c) { return juce::String::charToString (c); };

    // The header
    const bool recording = session.isRecording(), waiting = recording && session.player.recording() == Player::Recording::waiting;
    record.setButtonText (! recording ? "Record" : waiting ? "Start now" : "Stop");
    record.setColour (juce::TextButton::buttonColourId, recording ? ink::record : ink::control);
    cancel.setVisible (waiting);
    load.setEnabled (! recording);
    const bool back = ! recording && session.canUndo();
    undo.setEnabled (back);
    undo.setButtonText (sign (0x21b6) + " Undo" + (back && session.undoName().isNotEmpty() ? " " + session.undoName() : juce::String()));
    redo.setEnabled (! recording && session.canRedo());
    redo.setButtonText (sign (0x21b7));

    // Listening
    const bool different = idle && (session.isCleaned() || session.isQuantized());
    for (auto* b : { &closer, &wider, &everything })
        b->setEnabled (idle);
    play.setEnabled (idle);
    play.setButtonText (session.player.isListening() ? sign (0x25a0) + " Stop" : sign (0x25b6) + " Play");
    metronome.setEnabled (counted);
    on (metronome, session.player.click);
    before.setEnabled (different || session.compares());
    after.setEnabled (different || session.compares());
    on (before, session.compares());
    on (after, different && ! session.compares());
    trim.setEnabled (idle && session.isShown());
    purposeChip.setVisible (session.source() != nullptr);
    purposeChip.setEnabled (idle);
    purposeChip.setButtonText ((purpose.name.isEmpty() ? juce::String ("For what?") : purpose.name) + " " + sign (0x25be));

    // The four
    clean.setEnabled (idle);
    on (clean, session.isCleanPressed());
    find.setEnabled (idle);
    on (find, counted);
    quantize.setEnabled (idle && (session.isQuantized() || (session.canQuantize() && counted) || isBusyCounting() || taps.size() >= 4 || bpm.isBeingEdited()));
    on (quantize, session.isQuantized());
    send.setEnabled (known);
    saveAs.setEnabled (known);
    const bool saved = isSaved();
    on (send, saved);
    send.setButtonText (host.isApp() ? (saved ? "Saved" : "Save") : (saved ? "Sent" : "Send to Playlist"));
    says (clean, "next", then == Next::clean);
    says (find, "next", then == Next::find);
    says (quantize, "next", then == Next::quantize);
    says (send, "next", then == Next::save);
    const juce::String more = " " + sign (0x25be);
    juce::StringArray removed;
    if (session.isCleaned())
        for (const auto& [name, s] : { std::pair ("noise ", settingNoise), std::pair ("crackle ", settingClicks), std::pair ("spikes ", settingPeaks) })
            if (session.get (s) > 0.0f)
                removed.add (name + percent (session.get (s)));
    juce::String takesAway = removed.joinIntoString (", ");
    cleanMore.setButtonText ((removed.isEmpty() ? juce::String ("Noise, crackle, empty ends") : takesAway.substring (0, 1).toUpperCase() + takesAway.substring (1)) + more);
    quantizeMore.setButtonText ((session.isQuantized() ? percent (session.get (settingTiming)) + " of the way, loudness " + percent (session.get (settingLoudness)) : juce::String ("Move the strums onto the beat")) + more);
    sendMore.setButtonText ((! host.isApp() ? juce::String ("As an audio clip, on a bar line") : saved ? file.getFileName()
                           : session.savedAs() != juce::File() ? juce::String ("Changed since you saved") : juce::String ("A new file, to keep or send")) + more);
    tapButton.setEnabled (idle);
    bpm.setEnabled (idle);
    if (! bpm.isBeingEdited() && taps.size() < 4)
        bpm.setText (counted ? juce::String (o->correction.bpm, 1) : juce::String(), juce::dontSendNotification);

    // What it is for
    for (size_t i = 0; i < purposes.size(); ++i)
    {
        purposes[i].setEnabled (idle);
        on (purposes[i], idle && purpose.name == standardPurposes()[i].name);
        says (purposes[i], "asks", then == Next::purpose);
    }
    same.setEnabled (idle && session.habit().any());
    same.setButtonText (habitName());
    says (same, "next", then == Next::same);

    // Amounts, gray as long as nothing is done with them
    for (const auto& [slider, setting] : { std::pair (&timing, settingTiming), std::pair (&loudness, settingLoudness), std::pair (&noise, settingNoise), std::pair (&clicks, settingClicks), std::pair (&peaks, settingPeaks) })
    {
        if (! slider->isMouseButtonDown (true))
            slider->setValue (100.0 * session.get (setting), juce::dontSendNotification);
        says (*slider, "live", idle && (setting == settingTiming || setting == settingLoudness ? session.isQuantized() : session.isCleaned()));
    }
    on (ends, session.cutsEnds());
    on (fromRecording, ! session.isNoiseChosen());
    on (fromSelection, session.isNoiseChosen());
    fromRecording.setEnabled (idle);
    fromSelection.setEnabled (idle);

    // The count
    const int readings = known ? (int) o->analysis->readings.size() : 0;
    for (int i = 0; i < (int) counts.size(); ++i)
    {
        juce::TextButton& b = counts[(size_t) i];
        const bool there = i < readings && o->analysis->readings[(size_t) i].bpm() > 0.0;
        b.setEnabled (there);
        if (! there)
            continue;
        const bool chosen = o->sure && o->reading == i;
        b.setButtonText (nameOf (i));
        on (b, chosen);
        says (b, "next", then == Next::count && o->reading == i);
    }
    inBar.setEnabled (known);
    inBar.setValue (counted ? o->correction.beatsInBar : session.beatsInBar() > 0 ? session.beatsInBar() : 4.0, juce::dontSendNotification);
    earlier.setEnabled (counted);
    later.setEnabled (counted);
    const double song = session.songBpm();
    songTempo.setValue (song > 0.0 ? song : noTempo, juce::dontSendNotification);
    songTempo.setEnabled (host.isApp());
    exactly.setEnabled (counted && session.canUseSongBpm());
    on (exactly, counted && song > 0.0 && std::abs (o->correction.bpm / song - 1.0) < 0.00002);

    // Quantize
    on (feel, ! session.isOn (settingExtreme));
    on (grid, session.isOn (settingExtreme));
    const bool isShort = known && ! o->analysis->readings.empty() && o->analysis->readings[(size_t) o->reading].isShort;
    feel.setHelpText (isShort ? "This is too short to show where you usually play, so strums go to the grid either way."
                              : "Strums go to where you usually play them. Your swing and your push stay.");
    for (size_t i = 0; i < gridSteps.size(); ++i)
    {
        gridSteps[i].setEnabled (session.isOn (settingExtreme) || isShort);
        on (gridSteps[i], session.grid() == gridPlaces[i]);
    }

    // Save
    on (wav, ! isMp3);
    on (mp3, isMp3);
    withSongInstead.setEnabled (! session.isOn (settingWithSong));
    says (showFile, "asks", saved);

    // Takes
    const FoundTakes* const found = idle ? session.takes() : nullptr;
    const int kept = session.keptTake();
    trace.setTake (take);
    findTakes.setEnabled (idle && session.isShown());
    on (findTakes, found != nullptr);
    for (size_t i = 0; i < takeButtons.size(); ++i)
    {
        juce::TextButton& b = takeButtons[i];
        const bool there = found != nullptr && i < found->parts.size() && found->parts.size() > 1;
        b.setEnabled (there);
        if (! there)
            continue;
        b.setButtonText (juce::String ((int) i + 1));
        says (b, "chip", true);
        says (b, "best", (int) i == found->takes.best);
        on (b, (int) i == take);
        says (b, "faded", found->takes.all[i].kind != guitar::FoundTake::Kind::whole);
    }
    keepOne.setEnabled (found != nullptr && take >= 0 && found->parts.size() > 1);
    keepOne.setButtonText (take < 0 ? juce::String ("Keep only this take") : kept >= 0 ? "Only take " + juce::String (kept + 1) + " is kept" : "Keep only take " + juce::String (take + 1));
    on (keepOne, kept >= 0);
    says (keepOne, "next", then == Next::keep);
    on (keepAtOnce, keepsAtOnce);
    pause.setEnabled (idle);
    if (! pause.isMouseButtonDown (true))
        pause.setValue (session.pause(), juce::dontSendNotification);

    // The last line
    sound.setEnabled (! recording);
    level.setEnabled (! recording);
    on (withSong, session.isOn (settingWithSong));
    withSong.setEnabled (idle);
    startBar.setEnabled (idle);
    startBar.setValue (session.startBar(), juce::dontSendNotification);

    listened = session.player.isListening();
    trace.refresh();
    layOut();
    repaint();
}

/** Once after a long take was counted: near enough to see whether the strums are on the beats. */
void Window::showBars()
{
    const auto o = session.outcome();
    if (! isCounted() || o->preliminary || ! session.isDetected() || o == zoomedFor)
        return;
    const bool first = zoomedFor == nullptr;
    zoomedFor = o;
    const double beat = 60.0 / o->correction.bpm;
    if (! first || ! trace.showsAll() || (event != Event::found && event != Event::tempo && event != Event::same && event != Event::quantized) || trace.seconds() < 40.0 * beat)
        return;
    const double bar = beat * juce::jmax (1.0, o->correction.beatsInBar);
    trace.show (juce::jmax (0.0, trace.cursor() - 0.25 * beat), 6.0 * bar);
}

//==============================================================================
void Window::showPlaying()
{
    trace.showPlaying();
    if (session.player.isListening() != listened)
        refresh();
    if (const bool now = session.player.position() >= 0.0; now != played)
    {
        played = now;
        repaint (leads());
    }
    if (const float now = std::sqrt (juce::jmin (1.0f, session.player.inputLevel())); std::abs (now - shownLevel) > 0.01f)
    {
        shownLevel = now;
        repaint (leads());
    }
    followLevel();
    if (const double now = session.songBpm(); std::abs (now - songBpm) > 1.0e-6)
    {
        songBpm = now;
        refresh();
    }
    if (! taps.empty())
    {
        const double since = juce::Time::getMillisecondCounterHiRes() - taps.back();
        const double beat = taps.size() > 1 ? (taps.back() - taps.front()) / (double) (taps.size() - 1) : 2000.0;
        if (taps.size() >= 4 ? since > juce::jmax (700.0, 1.6 * beat) : since > 2500.0)
            takeTaps();
    }
}

void Window::open (Panel p)
{
    panel = p;
    refresh();
}

void Window::tell (Event e, const juce::String& what, bool isWrong)
{
    event = e;
    said = what;
    bad = isWrong;
    refresh();
}

void Window::repaintLines()
{
    repaint (answerLine());
    repaint (hintLine());
}

//==============================================================================
bool Window::isBad() const { return session.problem().isNotEmpty() || (bad && event == Event::words) || (levelMessage().isNotEmpty() && loudest >= tooLoud); }
juce::String Window::message() const { return answer(); }

juce::String Window::answer() const
{
    if (session.problem().isNotEmpty())
        return session.problem();
    if (const juce::String advice = levelMessage(); advice.isNotEmpty())
        return advice;
    if (session.isRecording())
        return session.player.recording() == Player::Recording::waiting ? "Ready to record with the song. Esc calls it off." : "Recording. Press Stop when you are done.";
    if (session.isLoading())
        return "Loading the recording.";
    if (session.source() == nullptr)
        return "Nothing is loaded yet.";
    if (session.compares())
        return "This is how it was recorded. Press After to hear what you did to it.";
    if (event == Event::words)
        return said;

    const auto o = session.outcome();
    if (session.isWorking() && event != Event::selected)
        return event == Event::takes ? "Looking for the takes. In a long recording that takes a while, and you can go on listening." : event == Event::cleaned ? "Cleaning." : event == Event::quantized || event == Event::same ? "Quantizing." : session.isDetected() && (o == nullptr || o->preliminary || event == Event::found) ? "Listening for the beat." : "One moment.";
    if (o == nullptr)
        return "One moment.";

    const double lengthNow = session.cuts().length() / session.source()->audio->sampleRate;
    const auto [start, end] = session.endsCut();
    const juce::String cut = few (start + end) + (start > 0.05 && end > 0.05 ? " of empty ends are cut" : start > 0.05 ? " of empty start is cut" : " of empty end is cut");
    switch (event)
    {
        case Event::selected:
            return trace.selection().any() ? few (session.toHeard (trace.selection().to) - session.toHeard (trace.selection().from)) + " selected. Play stops at its end. Drag an edge to change it." : standing();
        case Event::loading:
            return next() == Next::same ? "Loaded. Do the same as to the last take, or choose what this one is for."
                 : purpose.name.isEmpty() ? "Loaded. What is it for? Choose below, or go straight to a button." : "Loaded. " + purpose.name + ", as before. " + standing();
        case Event::recorded:
        {
            const juce::String what = "Recorded, " + length (lengthNow);
            if (session.source()->recordedAt >= 0.0)
                return what + " from bar " + juce::String (session.startBar()) + ". It plays with the song, as you played it.";
            return what + ". " + (next() == Next::purpose ? "What is it for? Choose below, or go straight to a button." : "Nothing in it is changed.");
        }
        case Event::purpose:
            return purpose.name + ". Nothing has changed yet. Press " + (session.isDetected() && isCounted() ? "Quantize" : purpose.quantizes ? "Find the beat" : "Clean") + " when you are ready.";
        case Event::cleaned:
        {
            if (! session.isCleaned())
                break;
            juce::StringArray parts;
            if (o->report.humHz > 0)
                parts.add ("The hum is gone");
            else if (session.get (settingNoise) > 0.0f)
                parts.add ("There is less noise");
            if (o->report.clicks > 0)
                parts.add (juce::String (o->report.clicks) + (o->report.clicks == 1 ? " click is mended" : " clicks are mended"));
            if (start + end > 0.05)
                parts.add (cut);
            juce::String all = parts.joinIntoString (", ");
            if (parts.size() > 1)
                all = parts.joinIntoString (", ", 0, parts.size() - 1) + ", and " + parts[parts.size() - 1];
            const juce::String unclear = session.cutsEnds() && session.isCleanPressed() && session.endsAreUnclear() ? " The ends stay: the noise there is as loud as playing." : "";
            return (said.isNotEmpty() ? said + " " : "Cleaned. ") + (all.isEmpty() ? juce::String() : all.substring (0, 1).toUpperCase() + all.substring (1) + ".") + (unclear.isEmpty() ? juce::String (" Press Before to compare.") : unclear);
        }
        case Event::takes:
        {
            const FoundTakes* const found = session.takes();
            if (found == nullptr)
                break;
            const auto& all = found->takes.all;
            if (all.size() < 2)
                return all.empty() ? "Nobody plays here, so there are no takes." : "This looks like one take. If there are more, set a shorter pause between takes below.";
            const int whole = (int) std::count_if (all.begin(), all.end(), [] (const guitar::FoundTake& t) { return t.kind == guitar::FoundTake::Kind::whole; });
            const juce::String many = juce::String ((int) all.size()) + " takes, " + (whole == (int) all.size() ? juce::String ("all") : juce::String (whole)) + " of them whole. ";
            return found->takes.best < 0 ? many + "None can be called the best. Press one to hear it."
                                         : many + "Number " + juce::String (found->takes.best + 1) + " is played best. Press Play to hear it, or a number for another one.";
        }
        case Event::take:
            if (const int kept = session.keptTake(); kept >= 0)
                return "Only take " + juce::String (kept + 1) + " is left. Undo brings the rest back, and another number puts that take here instead.";
            if (session.takes() != nullptr && take >= 0)
                return "Take " + juce::String (take + 1) + ". " + aboutTake();
            break;
        case Event::uncleaned:   return "Clean is off. This is how it sounded before.";
        case Event::trimmed:     return cut.substring (0, 1).toUpperCase() + cut.substring (1) + ". Undo brings " + (start > 0.05 && end > 0.05 ? "them" : "it") + " back.";
        case Event::unquantized: return "Quantize is off. The strums are where you played them.";
        case Event::deleted:
            return "Deleted " + few (cutSeconds) + " and closed the gap. Press Play to hear it." + (std::abs (session.cutMoved()) >= 0.005 ? " The cut went " + few (std::abs (session.cutMoved())) + (session.cutMoved() > 0.0 ? " later" : " earlier") + ", so that the bars meet." : juce::String());
        case Event::picked:
            if (isCounted() && session.player.isListening())
                return "Playing " + tempo (o->correction.bpm) + ", counted in " + juce::String (juce::roundToInt (o->correction.beatsInBar)) + ". If the click fits, press Quantize.";
            break;
        case Event::saved:
            if (! isSaved())
                break;
            if (! said.isEmpty())
                return said;
            break;
        case Event::nothing: case Event::words: case Event::found: case Event::tempo: case Event::quantized: case Event::same: break;
    }
    return standing();
}

juce::String Window::standing() const
{
    const auto o = session.outcome();
    if (o == nullptr)
        return {};
    if (! session.isDetected())
        return session.isCleaned() ? "Cleaned. Press Before to compare."
             : next() == Next::same ? "Do the same as to the last take, or choose what this one is for."
             : purpose.name.isEmpty() ? "What is it for? Choose below, or go straight to a button."
             : juce::String ("Press ") + (purpose.quantizes ? "Find the beat" : "Clean") + " when you are ready.";
    const auto& readings = o->analysis->readings;
    if (! o->sure && o->analysis->strums.size() < 2)
        return "There is no beat to find: that takes two strums or more.";
    if (readings.empty() || o->correction.bpm <= 0.0)
        return "No clear beat was found. Type the tempo, or press Tap in time with your playing.";

    const juce::String count = tempo (o->correction.bpm) + ", counted in " + juce::String (juce::roundToInt (o->correction.beatsInBar));
    const double song = session.songBpm(), away = song > 0.0 ? std::abs (o->correction.bpm / song - 1.0) : 0.0;
    const juce::String apart = "The song is at " + tempo (song) + ", so they won't stay together.";
    if (session.isQuantized())
    {
        // How far: only while that says something. A slow drift that was taken out adds up over a long take.
        std::vector<double> moved;
        for (size_t i = 0; i < juce::jmin (o->strums.size(), o->correction.moves.size()); ++i)
            if (const double by = std::abs (o->strums[i] - o->correction.moves[i].from); by > 0.001)
                moved.push_back (by);
        std::sort (moved.begin(), moved.end());
        const int most = moved.empty() ? 0 : 5 * (int) std::ceil (moved[(size_t) (0.8 * (double) (moved.size() - 1))] * 200.0);
        const juce::String all = juce::String ((int) moved.size()) + (moved.size() == 1 ? " strum" : " strums") + " moved";
        juce::String text = event == Event::same ? "Same as last take: " + tempo (o->correction.bpm) + " in " + juce::String (juce::roundToInt (o->correction.beatsInBar)) + ", quantized at " + percent (session.get (settingTiming)) + ". " + all + "."
                                                 : "Quantized. " + all + (most > 0 && most <= 60 && moved.size() > 3 ? ", most by less than " + juce::String (most) + " ms." : juce::String ("."));
        return text + " " + (away >= 0.08 ? apart : juce::String ("Press Before to compare."));
    }
    if (! o->sure)
    {
        if (readings[(size_t) o->reading].isShort)
            return "Too short to be sure. It may be " + count + ". Type the tempo, tap it, or press a count to hear it.";
        return "It may be " + count + ". Does it fit? Press a count to hear it with the metronome.";
    }
    if (away >= 0.08)
        return "It is " + count + ". " + apart;
    return count + (song > 0.0 && away < 0.00002 ? ", the same as the song" : "") + ". Next: Quantize.";
}

juce::String Window::explanation() const
{
    return hint.isNotEmpty() ? hint : session.source() == nullptr ? trace.getHelpText() : juce::String ("Rest the mouse on anything to read what it does, and its key.");
}

//==============================================================================
void Window::choosePurpose (const Purpose& p)
{
    purpose = p;
    session.purpose = p.name;
    session.adjust (p.amounts, p.name);
    if (session.onEdit)
        session.onEdit();
    for (const auto& [s, value] : p.amounts)
        reported (s);
    if (! session.isDetected() && ! session.isCleaned())
        panel = p.quantizes ? Panel::quantize : Panel::clean;       // whose amounts it has set
    tell (Event::purpose);
}

const Purpose* Window::purposeNamed (const juce::String& name, std::vector<Purpose>& mine) const
{
    mine = preferences.own();
    for (const auto* all : { &standardPurposes(), const_cast<const std::vector<Purpose>*> (&mine) })
        for (const Purpose& p : *all)
            if (name.isNotEmpty() && p.name == name)
                return &p;
    return nullptr;
}

void Window::showOwn()
{
    juce::PopupMenu menu, away;
    const auto weak = juce::WeakReference<Window> (this);
    const std::vector<Purpose> mine = preferences.own();
    for (const Purpose& p : mine)
    {
        menu.addItem (p.name, isIdle(), p.name == purpose.name, [weak, p] { if (weak != nullptr) weak->choosePurpose (p); });
        away.addItem (p.name, [weak, p]
        {
            if (weak == nullptr)
                return;
            weak->preferences.forget (p.name);
            weak->tell (Event::words, p.name + " is deleted from My own.");
        });
    }
    if (mine.empty())
        menu.addItem ("Nothing saved yet", false, false, nullptr);
    menu.addSeparator();
    menu.addItem ("Save the amounts as they are now...", [weak] { if (weak != nullptr) weak->nameOwn(); });
    if (! mine.empty())
        menu.addSubMenu ("Delete", away);
    menu.setLookAndFeel (&look);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (own).withDeletionCheck (*this));
}

void Window::nameOwn()
{
    open (Panel::purposes);
    ownName.setVisible (true);
    ownName.setText ({}, juce::dontSendNotification);
    ownName.showEditor();
    repaint();
}

void Window::saveOwn (const juce::String& name)
{
    const auto& all = standardPurposes();
    if (std::any_of (all.begin(), all.end(), [&name] (const Purpose& p) { return p.name.equalsIgnoreCase (name); }))
        return tell (Event::words, name + " comes with Tahdistin. Please choose another name.", true);
    Purpose p;
    p.name = name;
    p.quantizes = purpose.name.isEmpty() || purpose.quantizes || session.isQuantized();
    p.exactly = purpose.exactly;
    for (const Setting s : { settingTiming, settingLoudness, settingExtreme, settingNoise, settingClicks, settingPeaks })
        p.amounts.emplace_back (s, session.get (s));
    if (! preferences.save (p))
        return tell (Event::words, "The name couldn't be saved. Is the disk full?", true);
    purpose = p;
    session.purpose = name;
    tell (Event::words, "Saved under My own: " + name + ".");
}

//==============================================================================
void Window::pressClean()
{
    session.clean (! session.isCleanPressed());
    reported (settingClean);
    panel = Panel::clean;
    trace.select ({});
    tell (session.isCleanPressed() ? Event::cleaned : Event::uncleaned);
}

void Window::findBeat()
{
    panel = Panel::find;
    if (! isCounted())                          // pressed again it only shows what was found
        session.detect();
    tell (Event::found);
}

void Window::pressQuantize()
{
    panel = Panel::quantize;
    if (session.isQuantized())
    {
        session.quantize (false);
        tell (Event::unquantized);
    }
    else if (session.canQuantize() && ! isBusyCounting())
    {
        session.quantize (true, purpose.exactly);
        tell (Event::quantized);
    }
    else
    {
        quantizeWhenCounted = isBusyCounting();
        tell (Event::found);
    }
    reported (settingOn);
}

void Window::pickCount (int i)
{
    const auto o = session.outcome();
    if (o == nullptr || i >= (int) o->analysis->readings.size())
        return;
    panel = Panel::find;
    const bool same_ = o->sure && o->reading == i, listens = session.player.isListening();
    if (same_ && listens)
    {
        session.player.stop();
        return refresh();
    }
    if (! same_)
    {
        session.chooseReading (i);
        reported (settingOn);
    }
    session.player.click = true;
    if (! listens)
        startListening (trace.showsAll() || trace.cursor() >= trace.timeAt (0.0f) ? trace.cursor() : trace.timeAt (0.0f));
    tell (Event::picked);
}

void Window::moveBar (int beats)
{
    session.moveBar (beats);
    reported (settingOn);
    tell (Event::picked);
}

/** Four taps or more. They say about how fast it is; the take itself says how fast exactly. */
void Window::tap()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (! taps.empty() && now - taps.back() < 120.0)
        return;                                 // a key that is held down
    taps.push_back (now);
    if (taps.size() < 4)
        return tell (Event::words, taps.size() == 3 ? "One more tap." : juce::String (4 - (int) taps.size()) + " more taps, in time with your playing.");
    const double beat = (taps.back() - taps.front()) / (double) (taps.size() - 1);
    bpm.setText (juce::String (60000.0 / beat, 1), juce::dontSendNotification);
    tell (Event::words, "About " + juce::String (juce::roundToInt (60000.0 / beat)) + ". Go on tapping to be more exact, or press Quantize.");
}

void Window::takeTaps()
{
    if (taps.empty())
        return;
    const std::vector<double> all = std::exchange (taps, {});
    if (all.size() < 4)
        return tell (Event::words, "Four taps or more, please, in time with your playing.");
    const double found = 60000.0 * (double) (all.size() - 1) / (all.back() - all.front());
    if (found < 30.0 || found > 300.0)
        return tell (Event::words, "Between 30 and 300 a minute, please.", true);
    session.setBpm (found, true);
    panel = Panel::find;
    reported (settingOn);
    tell (Event::tempo);
}

void Window::typeTempo (const juce::String& text)
{
    const double typed = text.replaceCharacter (',', '.').getDoubleValue();
    taps.clear();
    if (text.trim().isEmpty())
    {
        if (session.isDetected())               // cleared: find it again
        {
            session.detect();
            tell (Event::found);
        }
        return refresh();
    }
    if (typed < 30.0 || typed > 300.0)
        return tell (Event::words, "Between 30 and 300, please.", true);
    session.setBpm (typed);
    reported (settingOn);
    if (panel != Panel::quantize)
        panel = Panel::find;
    tell (Event::tempo);
}

void Window::takeTyped()
{
    if (bpm.isBeingEdited())
        bpm.hideEditor (false);
    for (Field* const f : std::initializer_list<Field*> { &noise, &clicks, &peaks, &timing, &loudness, &inBar, &songTempo, &startBar, &pause })
        for (auto* const c : f->getChildren())
            if (auto* const l = dynamic_cast<juce::Label*> (c); l != nullptr && l->isBeingEdited())
                l->hideEditor (false);
}

//==============================================================================
bool Window::startListening (double from, double to)
{
    if (host.isApp())
    {
        const juce::String problem = host.openSound (false);
        session.complain (problem);
        if (problem.isNotEmpty())
            return false;
    }
    session.player.listen (from, to);
    return true;
}

void Window::playOrStop()
{
    if (session.player.isListening())
        session.player.stop();
    else if (isIdle())
    {
        const Selection s = trace.selection();
        if (s.any())
            startListening (session.toHeard (s.from), session.toHeard (s.to));
        else
            startListening (trace.cursor() < session.toHeard (session.cuts().length()) - 0.05 ? trace.cursor() : 0.0);
    }
    refresh();
}

void Window::cutOut()
{
    const Selection s = trace.selection();
    cutSeconds = (s.to - s.from) / session.source()->audio->sampleRate;
    trace.select ({});                                  // what moves up into its place wasn't selected
    session.remove (s);
    trace.setCursor (juce::jmax (0.0, session.toHeard (s.from) - 2.0));     // Play then lets one hear how the two sides meet
    tell (Event::deleted);
}

void Window::trimEnds()
{
    trace.select ({});
    if (session.trimEnds())
    {
        trace.showAll();
        tell (Event::trimmed);
    }
    else
        tell (Event::words, session.endsAreUnclear() ? "Can't tell the noise from the playing here. Drag over the part you don't want and press Delete."
                                                     : "Nothing to trim: it begins and ends with playing. Several takes in it? Press Find takes.");
}

void Window::lookForTakes()
{
    panel = Panel::takes;
    keepWhenFound = keepsAtOnce && session.keptTake() < 0;
    session.lookForTakes();
    trace.select ({});
    if (session.keptTake() >= 0)                    // pressed again it only shows what was found
        return tell (Event::take);
    trace.showAll();
    takesSeen = nullptr;
    tell (Event::takes);
}

void Window::chooseTake (int i)
{
    const FoundTakes* const found = session.takes();
    if (found == nullptr || i < 0 || i >= (int) found->parts.size())
        return;
    panel = Panel::takes;
    const bool same_ = i == take, listens = session.player.isListening();
    take = i;
    if (same_ && listens)
    {
        session.player.stop();
        return refresh();
    }
    if (session.keptTake() >= 0)
    {
        if (! same_)
        {
            session.player.stop();
            session.keepTake (i);
            reported (settingOn);
            trace.showAll();
            trace.setCursor (0.0);
        }
        else
            startListening (0.0);
    }
    else
    {
        const Selection s = session.placeOfTake (i);
        trace.select (s);
        startListening (session.toHeard (s.from), session.toHeard (s.to));
    }
    tell (Event::take);
}

void Window::keepTake()
{
    session.player.stop();
    trace.select ({});
    if (session.keptTake() >= 0)
    {
        session.keepAllTakes();
        reported (settingOn);
        trace.showAll();
        return tell (Event::words, "The whole recording is back.");
    }
    session.keepTake (take);
    reported (settingOn);
    trace.showAll();
    trace.setCursor (0.0);
    panel = Panel::takes;
    tell (Event::take);
}

/** Why it is the best one, or why it isn't. */
juce::String Window::aboutTake() const
{
    const FoundTakes* const found = session.takes();
    if (found == nullptr || take < 0 || take >= (int) found->takes.all.size())
        return {};
    const guitar::FoundTake& t = found->takes.all[(size_t) take];
    const juce::String even = "Its strums are " + juce::String (juce::jmax (1, juce::roundToInt (t.unevenMs))) + " ms off an even beat on average.";
    using Kind = guitar::FoundTake::Kind;
    switch (t.kind)
    {
        case Kind::noStart:     return "The recording begins in the middle of it.";
        case Kind::noEnd:       return "The recording ends in the middle of it.";
        case Kind::brokenOff:   return "It is much shorter than the others, so it was probably broken off.";
        case Kind::tooLong:     return "It is much longer than the others. If it is two takes, set a shorter pause.";
        case Kind::whole:       break;
    }
    if (take == found->takes.best)
        return "The best one. " + even;
    return "Whole. " + (t.unlike > 1.25 ? "Some notes differ from the other takes. " : juce::String()) + even;
}

void Window::pressRecord()
{
    tell (Event::nothing);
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
    repaint (leads());
    repaintLines();
}

/** Holds the loudest moment, and in the app notices when the input has gone or was forgotten. */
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
        repaint (leads());

    if (recording)
        levelSince = now;
    else if (shows && ! host.watchesInput())
    {
        level.setToggleState (false, juce::dontSendNotification);
        if (! session.player.isListening() && now - levelSince > 1000)     // listening needs the sound card for itself
            pressLevel();                               // it is back at once, or says why not
    }
    else if (shows && now - levelSince > levelLasts)
        pressLevel();

    if (const juce::String advice = levelMessage(); advice != shownAdvice)
    {
        shownAdvice = advice;
        repaintLines();
    }
}

juce::String Window::levelMessage() const
{
    if (session.isRecording())
        return loudest < tooLoud ? juce::String()
             : host.isApp() ? "Too loud: the recording distorts. Stop, turn the input down on your sound card, and play it again."
                            : "Too loud: what comes into this track distorts. Turn it down before Tahdistin, and play it again.";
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

//==============================================================================
/** The finished take as that file, a WAV or an MP3 by its name. Says what went wrong, or nothing. */
juce::String Window::write (const juce::File& out)
{
    const juce::String failed = "The file couldn't be written to " + out.getParentDirectory().getFullPathName() + ". Is the disk full, or the file open in another program?";
    if (! out.getParentDirectory().createDirectory())
        return failed;
    if (! out.hasFileExtension ("mp3"))
        return session.writeWavAs (out) ? juce::String() : failed;
    const juce::TemporaryFile plain (".wav"), whole (out);      // a WAV that only the encoder reads, and what is there stays until the MP3 is complete
    if (! session.writeWavAs (plain.getFile()))
        return failed;
    if (const juce::String problem = writeMp3 (plain.getFile(), whole.getFile()); problem.isNotEmpty())
        return "The MP3 couldn't be written (" + problem + ").";
    return whole.overwriteTargetFileWithTemporary() ? juce::String() : failed;
}

/** Where Save puts it: into the file that this take has, or else a new one. Nothing that it didn't write itself is replaced. */
juce::File Window::target() const
{
    const char* const ending = isMp3 ? ".mp3" : ".wav";
    const juce::File known = session.savedAs();
    if (known == juce::File())
        return session.freeName (Session::standardFolder(), ending);
    const juce::File there = known.withFileExtension (ending);
    const bool ours = there == known || std::any_of (writes.begin(), writes.end(), [&] (const Written& w) { return w.file == there; });
    return ours || ! there.exists() ? there : there.getNonexistentSibling (false);
}

/** Writes it there, and Save goes on with that file. */
bool Window::saveTo (const juce::File& out, const juce::String& text)
{
    if (const juce::String problem = write (out); problem.isNotEmpty())
    {
        tell (Event::words, problem, true);
        return false;
    }
    session.catchUp();
    file = out;
    savedEdition = session.edition();
    std::erase_if (writes, [&] (const Written& w) { return w.file == out; });
    writes.push_back ({ out, savedEdition });
    session.setSavedAs (out);
    tell (Event::saved, text);
    return true;
}

void Window::save()
{
    panel = Panel::save;
    if (host.isApp())
    {
        if (isSaved() && file.existsAsFile())
            return tell (Event::saved, "It is saved already, as " + file.getFileName() + ".");
        const juce::File out = target();
        const bool again = out == session.savedAs() && out.existsAsFile();
        saveTo (out, again ? "Saved again. " + out.getFileName() + " has your changes now."
                   : out.getParentDirectory() == Session::standardFolder() ? juce::String ("Saved in Documents, in the folder Tahdistin.")
                   : "Saved as " + out.getFileName() + " in " + out.getParentDirectory().getFileName() + ".");
        return;
    }
    // For the Playlist always a new file: earlier clips go on using theirs.
    const juce::File written = session.writeWav (Session::standardFolder());
    if (written == juce::File())
        return tell (Event::words, "The file couldn't be written to " + Session::standardFolder().getFullPathName() + ". Is the disk full?", true);
    file = written;
    juce::String text = "Saved in Documents, in the folder Tahdistin.";
    if (host.toPlaylist && host.toPlaylist (file))
    {
        const bool played_ = session.isOn (settingWithSong);
        session.stopPlayingWithSong();                      // or it would be heard twice
        reported (settingWithSong);
        text = "Sent to the Playlist, at bar " + juce::String (session.startBar()) + "." + (played_ ? " Play with song is off for this take." : "");
    }
    session.catchUp();
    savedEdition = session.edition();
    tell (Event::saved, text);
}

/** Save As. */
void Window::chooseName()
{
    panel = Panel::save;
    refresh();
    juce::File suggested = session.savedAs();
    if (suggested == juce::File() || ! suggested.getParentDirectory().isDirectory())
    {
        Session::standardFolder().createDirectory();
        suggested = session.freeName (Session::standardFolder(), isMp3 ? ".mp3" : ".wav");
    }
    dialog.showSave (*this, "Save As", suggested, canWriteMp3() ? juce::StringArray { "WAV", "MP3" } : juce::StringArray { "WAV" },
                     [this, take_ = session.source()] (const juce::File& out) { if (session.source() == take_ && ! session.isRecording()) saveAsFile (out); });
}

void Window::saveAsFile (const juce::File& out)
{
    if (session.source() == nullptr)
        return;
    if (session.source()->path.isNotEmpty() && juce::File::isAbsolutePath (session.source()->path) && out == juce::File (session.source()->path))
        return tell (Event::words, "That is your recording itself, which always stays as it is. Choose another name.", true);
    if (! saveTo (out, "Saved as " + out.getFileName() + " in " + out.getParentDirectory().getFileName() + ". Save updates this file from now on."))
        return;
    isMp3 = canWriteMp3() && out.hasFileExtension ("mp3");
    preferences.set ("mp3", isMp3);
    refresh();
}

/** The other kind of what is saved already is written beside it. */
void Window::chooseKind (bool asMp3)
{
    isMp3 = asMp3;
    preferences.set ("mp3", asMp3);
    if (! host.isApp() || ! isSaved() || ! file.existsAsFile() || file.hasFileExtension ("mp3") == asMp3)
        return refresh();
    const juce::String text = asMp3 ? "Saved as MP3 too, beside the WAV." : "Saved as WAV too, beside the MP3.";
    for (const Written& w : writes)
        if (w.edition == session.edition() && w.file.hasFileExtension ("mp3") == asMp3 && w.file.existsAsFile())
        {
            file = w.file;
            session.setSavedAs (file);
            return tell (Event::saved, text);
        }
    saveTo (target(), text);
}

//==============================================================================
void Window::fitInto (juce::Rectangle<float> area)
{
    fit = juce::jlimit (0.6f, 1.0f, juce::jmin (area.getWidth() / width, area.getHeight() / height));
}

float Window::getDesktopScaleFactor() const { return fit * juce::Component::getDesktopScaleFactor(); }

//==============================================================================
bool Window::key (const juce::KeyPress& k)
{
    const bool app = host.isApp();
    const auto is = [&k] (juce::juce_wchar c) { return ! k.getModifiers().isAnyModifierKeyDown() && juce::CharacterFunctions::toLowerCase (k.getTextCharacter() != 0 ? k.getTextCharacter() : (juce::juce_wchar) k.getKeyCode()) == c; };
    const auto with = [&k] (int code, int mods) { return k == juce::KeyPress (code, mods, 0); };
    const auto press = [] (juce::Button& b) { if (b.isEnabled() && b.onClick) b.onClick(); };
    constexpr int ctrl = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    if (session.isRecording())
    {
        if (k == juce::KeyPress::escapeKey && cancel.isVisible())
            press (cancel);
        else if (app && k == juce::KeyPress::spaceKey)
        {
            pressed = nullptr;                  // another key than the one that began it, so no double press
            press (record);
            pressed = nullptr;
        }
        else
            return app;                         // R once more is one that is held down, and must not end what it began
        return true;
    }
    if (with ('z', ctrl))
        press (undo);
    else if (with ('y', ctrl) || with ('z', ctrl | shift))
        press (redo);
    else if (with ('a', ctrl))
    {
        if (isIdle() && session.isShown())
            trace.select ({ 0, session.cuts().length() });
    }
    else if (app && with ('o', ctrl))
        press (load);
    else if (app && with ('s', ctrl))
        press (send);
    else if (app && with ('s', ctrl | shift))
        press (saveAs);
    else if (app && is ('r'))
        press (record);
    else if (k == juce::KeyPress::spaceKey)
    {
        // Nobody double-clicks a key: a short listen can be ended at once. Only a key that is held down repeats faster.
        if (juce::Time::getMillisecondCounter() - pressedAt > 150)
            pressed = nullptr;
        press (play);
    }
    else if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey)
    {
        if (! selectionBar.isVisible())
            return false;
        press (remove);
    }
    else if (k == juce::KeyPress::escapeKey)
        trace.select ({});
    else if (is ('c'))
        press (clean);
    else if (is ('f'))
        press (find);
    else if (is ('q'))
        press (quantize);
    else if (is ('t'))
        press (tapButton);
    else if (is ('e'))
        press (trim);
    else if (is ('k'))
        press (findTakes);
    else if (is ('m'))
        press (metronome);
    else if (is ('b'))
        press (session.compares() ? after : before);
    else if (k.getTextCharacter() == '[')
        press (earlier);
    else if (k.getTextCharacter() == ']')
        press (later);
    else if (k.getTextCharacter() == '+' || k.getTextCharacter() == '=')
        press (closer);
    else if (k.getTextCharacter() == '-')
        press (wider);
    else if (const int n = (int) k.getTextCharacter() - '1'; n >= 0 && n < (int) counts.size() && ! k.getModifiers().isCommandDown())
    {
        if (! counts[(size_t) n].isEnabled())
            return false;
        press (counts[(size_t) n]);
    }
    else
        return false;
    return true;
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

void Window::mouseMove (const juce::MouseEvent& e) { explain (e.eventComponent); }
void Window::mouseExit (const juce::MouseEvent&) { explain (nullptr); }

void Window::mouseDown (const juce::MouseEvent& e)
{
    bool typing = false;
    for (auto* c = e.eventComponent; c != nullptr; c = c->getParentComponent())
        typing = typing || dynamic_cast<juce::TextEditor*> (c) != nullptr;
    if (! typing)
        takeTyped();
    dragsOut = false;
    if (! e.mods.isPopupMenu() || ! host.menu)
        return;
    for (const auto& [c, setting] : std::initializer_list<std::pair<juce::Component*, Setting>> { { &quantize, settingOn }, { &timing, settingTiming }, { &loudness, settingLoudness }, { &feel, settingExtreme }, { &grid, settingExtreme },
             { &clean, settingClean }, { &noise, settingNoise }, { &clicks, settingClicks }, { &peaks, settingPeaks }, { &withSong, settingWithSong } })
        if (e.eventComponent == c || c->isParentOf (e.eventComponent))
            host.menu (setting, *this);
}

void Window::mouseDrag (const juce::MouseEvent& e)
{
    if (e.eventComponent != &send || dragsOut || ! send.isEnabled() || e.getDistanceFromDragStart() < 12)
        return;
    dragsOut = true;
    // Always a file of its own: the other program may go on using it, so Save must not change it later.
    const bool asMp3 = isMp3 && host.isApp();
    if (const juce::File out = session.freeName (Session::standardFolder(), asMp3 ? ".mp3" : ".wav"); write (out).isEmpty())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ out.getFullPathName() }, false, &send);
}

void Window::setDropping (bool now)
{
    dropping = now;
    repaint();
}

void Window::choose()
{
    dialog.show (*this, "Load a recording", Session::extensions(), [this] (const juce::File& chosen) { replaceTake ([this, chosen] { session.load (chosen); }); });
}

bool Window::isInterestedInFileDrag (const juce::StringArray& files)
{
    return ! session.isRecording() && files.size() > 0;             // what can't be read gets an answer, not silence
}

void Window::filesDropped (const juce::StringArray& files, int, int)
{
    setDropping (false);
    const juce::File dropped (files[0]);
    if (juce::WildcardFileFilter (Session::extensions(), {}, {}).isFileSuitable (dropped))
        replaceTake ([this, dropped] { session.load (dropped); });
    else
        session.complain (Session::unreadable (dropped.getFileName()));
}

} // namespace julienne::tahdistin
