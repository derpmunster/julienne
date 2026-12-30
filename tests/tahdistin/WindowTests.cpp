/*
  ==============================================================================
    Tahdistin - WindowTests.cpp

    Everything the mouse can do, on a real window. The events go in where the
    system's own ones do.
  ==============================================================================
*/
#include "../../tahdistin/Window.h"

#include "../Check.h"
#include "../guitar/MadeUp.h"

#include <ctime>

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

using namespace julienne;
using namespace julienne::tests;
using tahdistin::Trace;

namespace
{

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

/** Seconds of CPU time that this process has used. On Windows clock() tells the time that has passed instead. */
double cpuSeconds()
{
   #ifdef _WIN32
    FILETIME created, ended, kernel, user;
    GetProcessTimes (GetCurrentProcess(), &created, &ended, &kernel, &user);
    auto seconds = [] (const FILETIME& t) { return 1.0e-7 * (double) (((juce::uint64) t.dwHighDateTime << 32) | t.dwLowDateTime); };
    return seconds (kernel) + seconds (user);
   #else
    return (double) std::clock() / CLOCKS_PER_SEC;
   #endif
}

/** Percent of one core. Three seconds, because Windows counts in steps of 16 ms. */
double load()
{
    const double began = cpuSeconds(), from = juce::Time::getMillisecondCounterHiRes();
    pump (3000);
    return 100000.0 * (cpuSeconds() - began) / (juce::Time::getMillisecondCounterHiRes() - from);
}

/** What a window costs all the time: whatever is only being finished is gone by the second or third look. */
double restingLoad (double enough)
{
    double least = 1.0e9;
    for (int look = 0; look < 3 && least >= enough; ++look)
        least = std::min (least, load());
    return least;
}

struct Mouse
{
    tahdistin::Window& window;
    juce::int64 now = juce::Time::currentTimeMillis();

    void send (juce::Point<float> p, juce::ModifierKeys mods)
    {
        const float scale = juce::Desktop::getInstance().getGlobalScaleFactor();
        now += 10;
        juce::ModifierKeys::currentModifiers = mods;
        window.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p * scale, mods, 0.5f, 0.0f, now);
    }
    void click (juce::Point<float> p, int keys = 0, int times = 1)
    {
        now += 2000;                        // this is no double-click with what came before
        pump (5);
        send (p, keys);
        for (int i = 0; i < times; ++i)
        {
            send (p, juce::ModifierKeys::leftButtonModifier | keys);
            send (p, keys);
        }
        pump (30);
    }
    void drag (juce::Point<float> from, juce::Point<float> to, int keys = 0)
    {
        now += 2000;
        pump (5);
        send (from, keys);
        for (int i = 0; i <= 8; ++i)
            send (from + (to - from) * ((float) i / 8.0f), juce::ModifierKeys::leftButtonModifier | keys);
        send (to, keys);
        pump (30);
    }
    juce::Component& find (const char* id) { return *window.findChildWithID (id); }
    juce::Point<float> in (const char* id, float x = 0.5f, float y = 0.5f)       // in parts of its size
    {
        const auto b = find (id).getBounds().toFloat();
        return b.getTopLeft() + juce::Point<float> (b.getWidth() * x, b.getHeight() * y);
    }
    void press (const char* id) { click (in (id)); }
    /** On the paper, at a time. */
    juce::Point<float> at (double seconds) { return window.paper().getPosition().toFloat() + juce::Point<float> (window.paper().xOf (seconds), 120.0f); }
};

juce::File takeFile (const AudioData& audio)
{
    juce::AudioBuffer<float> buffer (1, audio.frames);
    for (int i = 0; i < audio.frames; ++i)
        buffer.setSample (0, i, audio.at (0, i));
    const juce::File file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("tahdistin", ".wav");
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16)))
        writer->writeFromAudioSampleBuffer (buffer, 0, audio.frames);
    return file;
}

/** The app's window: what FL Studio did is gone, and the level and the song's tempo are there instead. */
void testTheApp (const juce::File& file, double empty)
{
    std::puts ("The app's window");
    tahdistin::Session session;
    bool watched = false, there = true;
    int opened = 0;
    double tempo = -1.0;
    tahdistin::HostTools tools;
    tools.openSound = [&] (bool toRecord) { watched = watched && toRecord; return juce::String(); };
    tools.chooseSound = [&] (juce::Component&) { ++opened; };
    tools.watchInput = [&] (bool on) { watched = on && there; return on && ! there ? juce::String ("It isn't connected.") : juce::String(); };
    tools.watchesInput = [&] { return watched; };
    tools.songTempo = [&] (double bpm) { tempo = bpm; };
    tahdistin::Window window (session, tools);
    session.onChange = [&] { window.refresh(); };
    window.addToDesktop (0);
    window.setVisible (true);
    window.setTopLeftPosition (0, 0);
    pump (100);
    Mouse mouse { window };
    auto settle = [&] { for (int i = 0; i < 2000 && (pump (5), session.isWorking()); ++i) {} pump (60); };
    auto button = [&] (const char* id) -> juce::Button& { return dynamic_cast<juce::Button&> (mouse.find (id)); };
    std::vector<float> in (1024), out (1024);
    auto comesIn = [&] (float loud, int blocks)
    {
        std::fill (in.begin(), in.end(), loud);
        for (int i = 0; i < blocks; ++i)
            session.player.process (in.data(), out.data(), 512, {});
        pump (80);
    };

    check (! mouse.find ("withSong").isVisible() && ! mouse.find ("startBar").isVisible() && button ("send").getButtonText() == "Save as WAV", "nothing of FL Studio's is left");
    for (const char* id : { "sound", "level", "songTempo" })
        check (mouse.find (id).isVisible() && mouse.find (id).isEnabled(), "%s can be used before there is a take", id);
    mouse.press ("sound");
    check (opened == 1, "Sound card asks which one");

    std::puts ("The input level");
    mouse.press ("level");
    check (watched && button ("level").getToggleState() && window.message().startsWith ("Nothing comes in"), "Level opens the input");
    comesIn (0.4f, 5);
    check (window.message().contains ("-8 dB") && window.message().contains ("good"), "says how loud: %s", window.message().toRawUTF8());
    comesIn (0.0f, 400);
    check (window.message().contains ("-8 dB"), "and holds it to be read");
    comesIn (1.0f, 5);
    check (window.message().startsWith ("Too loud"), "too loud: %s", window.message().toRawUTF8());
    mouse.press ("level");
    check (! watched && ! button ("level").getToggleState() && ! window.message().startsWith ("Too loud"), "a second click ends it");
    mouse.press ("level");
    pump (1100);
    watched = there = false;
    pump (100);
    check (! button ("level").getToggleState() && window.message() == "It isn't connected.", "an input that is pulled out is told");
    mouse.press ("level");
    check (! button ("level").getToggleState() && window.message() == "It isn't connected.", "also when it wasn't there to begin with");
    there = true;
    mouse.press ("level");
    check (button ("level").getToggleState() && session.problem().isEmpty(), "and works again when it is back");

    std::puts ("Recording from there");
    mouse.press ("record");
    check (session.player.recording() == tahdistin::Player::Recording::on && ! button ("level").isEnabled(), "Record starts at once");
    comesIn (1.0f, 100);
    check (window.message().startsWith ("Too loud"), "a recording that distorts is told: %s", window.message().toRawUTF8());
    mouse.press ("record");
    settle();
    check (! session.isRecording() && session.source() != nullptr && button ("level").getToggleState(), "and the level goes on after it");
    window.filesDropped ({ file.getFullPathName() }, 100, 100);
    settle();
    mouse.press ("play");
    pump (80);
    check (session.player.isListening() && ! watched && ! button ("level").getToggleState(), "listening ends it");
    mouse.press ("play");
    pump (1200);
    check (! button ("level").getToggleState() && ! watched, "for good");

    std::puts ("The song's tempo");
    auto& field = dynamic_cast<juce::Slider&> (mouse.find ("songTempo"));
    auto type = [&] (const char* text)
    {
        mouse.press ("songTempo");
        juce::Label* label = nullptr;
        for (auto* c : field.getChildren())
            if (label == nullptr)
                label = dynamic_cast<juce::Label*> (c);
        check (label != nullptr && label->isBeingEdited(), "a click lets it be typed");
        if (label != nullptr && label->getCurrentTextEditor() != nullptr)
        {
            label->getCurrentTextEditor()->setText (text);
            label->hideEditor (false);
        }
        settle();
    };
    mouse.press ("detect");
    settle();
    check (field.getTextFromValue (field.getValue()) == "None" && session.songBpm() == 0.0, "none at first");
    type ("112,5");
    check (session.songBpm() == 112.5 && tempo == 112.5 && field.getTextFromValue (field.getValue()) == "112.50 BPM", "with a comma (%s)", field.getTextFromValue (field.getValue()).toRawUTF8());
    type ("112");
    check (session.songBpm() == 112.0 && mouse.find ("fit").isVisible(), "a take at 110 can be fitted to 112");
    mouse.press ("fit");
    settle();
    check (std::abs (session.outcome()->correction.bpm - 112.0) < 1.0e-6, "and is");
    type ("");
    check (session.songBpm() == 0.0 && tempo == 0.0 && field.getTextFromValue (field.getValue()) == "None" && ! mouse.find ("fit").isVisible(), "cleared, there is none");
    mouse.drag (mouse.in ("songTempo", 0.2f), mouse.in ("songTempo", 0.6f));
    pump (60);
    check (tempo > 30.0 && tempo == std::round (tempo), "a drag gives whole numbers (%.2f)", tempo);
    const double rests = restingLoad (empty + 1.5) - empty;
    check (rests < 1.5, "then it rests (%.1f%% of a core more)", rests);
}

} // namespace

int main()
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const auto all = patterns (false);
    const Pattern* four = nullptr;
    for (const Pattern& p : all)
        if (p.beatsInBar == 4 && four == nullptr)
            four = &p;
    const auto made = makeUp (*four, 110.0, 7u);
    const juce::File file = takeFile (made.audio);

    tahdistin::Session session;
    session.setSongBpm (110.0);
    juce::File sent;
    int changed = -1;
    tahdistin::HostTools tools;
    tools.toPlaylist = [&] (const juce::File& f) { sent = f; return true; };

    // What the system itself takes for a window with nothing in it.
    double empty;
    {
        juce::Component nothing;
        nothing.setSize (tahdistin::Window::width, tahdistin::Window::height);
        nothing.addToDesktop (0);
        nothing.setVisible (true);
        pump (300);
        empty = load();
    }

    tahdistin::Window window (session, tools);
    window.onSetting = [&] (tahdistin::Setting s) { changed = s; };
    session.onChange = [&] { window.refresh(); };
    window.addToDesktop (0);
    window.setVisible (true);
    window.setTopLeftPosition (0, 0);
    pump (100);
    Mouse mouse { window };
    auto settle = [&] { for (int i = 0; i < 2000 && (pump (5), session.isWorking()); ++i) {} pump (60); };

    std::puts ("Empty");
    check (! mouse.find ("play").isEnabled() && ! mouse.find ("send").isEnabled() && ! mouse.find ("delete").isEnabled(), "nothing to press but Load and Record");
    const double idle = restingLoad (empty + 1.0) - empty;
    check (idle < 1.0, "and nothing to do (%.1f%% of a core more than an empty window's %.1f)", idle, empty);
    check (window.isInterestedInFileDrag ({ "/somewhere/notes.txt" }), "any file can be dropped");
    window.filesDropped ({ "/somewhere/notes.txt" }, 100, 100);
    check (window.message().startsWith ("notes.txt can't be read") && ! session.isLoading(), "and one that is no sound gets an answer: %s", window.message().toRawUTF8());
    window.filesDropped ({ file.getFullPathName() }, 100, 100);
    settle();
    check (session.outcome() != nullptr && ! session.isDetected() && mouse.find ("send").isEnabled() && ! mouse.find ("quantize").isEnabled(), "a dropped take is there as it came in");
    mouse.send (mouse.at (1.0), 0);             // the real pointer may rest on any button
    pump (30);
    check (window.message().contains ("Detect"), "and the line says how to go on: %s", window.message().toRawUTF8());
    mouse.press ("detect");
    settle();
    check (window.message().startsWith ("Nothing is moved yet"), "the line tells what came of it, with the mouse still there: %s", window.message().toRawUTF8());
    check (session.outcome()->sure && ! mouse.find ("detect").isVisible() && ! session.isQuantized() && window.message().contains ("Quantize"), "Detect counts it");
    mouse.press ("quantize");
    settle();
    check (session.isQuantized(), "and Quantize moves it");

    std::puts ("The paper");
    Trace& paper = window.paper();
    const double beat = 60.0 / 110.0, line = session.outcome()->sound->steady.line, bar = line + 4 * beat;
    const int length = session.cuts().length();
    mouse.drag (mouse.at (bar + 0.04), mouse.at (bar + 4 * beat - 0.05));
    const auto s = paper.selection();
    check (s.any() && std::abs ((s.to - s.from) / 44100.0 - 4 * beat) < 0.08, "a selection jumps to the beats: %.2f of %.2f s", (s.to - s.from) / 44100.0, 4 * beat);
    int cutThrough = 0;
    for (const auto& m : session.outcome()->correction.moves)
        for (const int edge : { s.from, s.to })
            cutThrough += std::abs (edge / 44100.0 + tahdistin::leadSeconds - m.from - 0.01) < 0.01;
    check (cutThrough == 0, "and never cuts into the beginning of a strum");
    mouse.press ("delete");
    check (session.cuts().length() == length - (s.to - s.from) && ! paper.selection().any(), "Delete takes it out");
    settle();
    check (session.outcome()->sure && std::abs (session.outcome()->correction.bpm - 110.0) < 0.1, "the count goes on");
    mouse.press ("undo");
    settle();
    check (session.cuts().length() == length, "Undo brings it back");
    mouse.press ("redo");
    settle();
    mouse.press ("undo");
    settle();

    mouse.drag (mouse.at (5.03), mouse.at (6.01), juce::ModifierKeys::altModifier);
    check (std::abs (paper.selection().from - session.toTake (5.03)) < 1500, "Alt selects freely");
    for (const char* id : { "fadeIn", "fadeOut", "silence" })
    {
        const auto before = session.cuts();
        mouse.press (id);
        check (! (session.cuts() == before) && session.cuts().length() == length, "%s", id);
        settle();
    }
    mouse.press ("noiseHere");
    check (session.knowsNoise() && session.get (tahdistin::settingNoise) > 0.5f, "Use as noise turns Noise on");
    settle();
    mouse.press ("keep");
    check (std::abs (session.cuts().length() - 0.98 * 44100.0) < 4000.0, "Keep only this");
    settle();
    while (session.canUndo())
        session.undo();
    settle();                                   // undone to the empty window, then forward to the take
    for (int i = 0; i < 3; ++i)                 // loaded, detected, quantized
        session.redo();
    settle();
    check (session.source() != nullptr && session.isQuantized() && session.cuts().length() == length, "and all of that undone");

    const auto whole = session.cuts();
    mouse.press ("trim");
    settle();
    check (session.cuts().length() < length && session.cuts().length() > length * 3 / 4, "Trim ends (%.2f s less)", (length - session.cuts().length()) / 44100.0);
    mouse.press ("trim");
    check (window.message().startsWith ("Nothing to trim"), "and says so when nothing is left to trim");
    mouse.press ("undo");
    settle();
    check (session.cuts() == whole, "undone");

    mouse.click (mouse.at (4.0), 0, 2);
    check (paper.selection().any(), "a double-click selects a phrase");
    paper.zoom (0.1, 200.0f);
    check (paper.timeAt (939.0f) - paper.timeAt (0.0f) < 4.0, "zooms in");
    mouse.click (mouse.in ("trace", 0.5f, 0.97f), 0, 2);
    check (paper.timeAt (939.0f) > made.audio.frames / 44100.0 - 0.1, "a double-click below shows everything again");

    std::puts ("Listening");
    mouse.click (mouse.at (3.0));
    check (std::abs (paper.cursor() - 3.0) < 0.05 && ! paper.selection().any(), "a click moves the mark");
    mouse.press ("click");
    mouse.press ("play");
    std::vector<float> in (1024), out (1024);
    session.player.process (in.data(), out.data(), 512, {});
    check (session.player.isListening() && std::abs (session.player.position() - paper.cursor()) < 0.05 && session.player.click, "Play begins there, with a click");
    pump (80);
    mouse.press ("play");
    check (! session.player.isListening(), "and stops");
    mouse.press ("compare");
    check (session.compares(), "As recorded");
    mouse.press ("compare");

    std::puts ("Rate");
    mouse.press ("later");
    settle();
    check (std::abs (std::remainder (session.outcome()->sound->steady.line - line - beat, 4 * beat)) < 0.02 && ! session.isQuantized(), "the bar moves, and waits for Quantize");
    mouse.press ("earlier");
    settle();
    session.setSongBpm (112.0);
    pump (100);
    check (mouse.find ("fit").isVisible(), "a song at 112 can be fitted to");
    mouse.press ("fit");
    settle();
    check (std::abs (session.outcome()->correction.bpm - 112.0) < 1.0e-6 && ! mouse.find ("fit").isVisible(), "and is");
    mouse.press ("bpm");
    auto* label = dynamic_cast<juce::Label*> (&mouse.find ("bpm"));
    check (label->isBeingEdited(), "the tempo can be typed");
    if (auto* e = label->getCurrentTextEditor())
    {
        e->setText ("110,0");
        label->hideEditor (false);
    }
    settle();
    check (std::abs (session.outcome()->correction.bpm - 110.0) < 0.01, "with a comma too (%.2f)", session.outcome()->correction.bpm);

    std::puts ("Settings");
    changed = -1;
    mouse.press ("quantize");
    check (session.isQuantized() && changed == tahdistin::settingOn, "Quantize, and the host hears of it");
    mouse.press ("quantize");
    check (! session.isQuantized() && mouse.find ("timing").isEnabled(), "a second press takes it back");
    mouse.press ("quantize");
    mouse.press ("extreme");
    check (session.isOn (tahdistin::settingExtreme), "Extreme");
    mouse.drag (mouse.in ("timing", 0.9f, 0.8f), mouse.in ("timing", 0.4f, 0.8f));
    check (session.get (tahdistin::settingTiming) < 0.7f && changed == tahdistin::settingTiming, "Timing is dragged (%.2f)", session.get (tahdistin::settingTiming));
    mouse.drag (mouse.in ("noise", 0.1f, 0.8f), mouse.in ("noise", 0.5f, 0.8f));
    check (session.get (tahdistin::settingNoise) > 0.2f, "Noise too (%.2f)", session.get (tahdistin::settingNoise));
    session.set (tahdistin::settingClicks, 0.5f);
    pump (60);
    check (std::abs (dynamic_cast<juce::Slider&> (mouse.find ("clicks")).getValue() - 50.0) < 1.0, "what the host turns is seen");
    settle();

    std::puts ("Playlist");
    mouse.press ("send");
    settle();
    check (sent.existsAsFile() && sent.getSize() > 1000000 && ! session.isOn (tahdistin::settingWithSong), "Send writes the take and turns Play with song off");
    check (window.message().contains ("Playlist"), "and says so");
    sent.deleteFile();

    std::puts ("Recording");
    mouse.press ("record");
    check (session.isRecording() && session.player.recording() == tahdistin::Player::Recording::waiting, "waits for the song");
    mouse.press ("record");
    check (session.player.recording() == tahdistin::Player::Recording::on, "or starts at the second click");
    for (int i = 0; i < 200; ++i)
    {
        for (int k = 0; k < 512; ++k)
            in[2 * (size_t) k] = in[2 * (size_t) k + 1] = made.audio.at (0, i * 512 + k);
        session.player.process (in.data(), out.data(), 512, {});
        if (i % 20 == 0)
            pump (45);
    }
    mouse.press ("record");
    settle();
    check (! session.isRecording() && session.source()->name.startsWith ("Recording") && std::abs (session.cuts().length() - 102400) < 10, "and a third one ends it");
    mouse.press ("undo");
    settle();
    check (session.cuts().length() == length, "the take before is not lost");
    const double rests = restingLoad (empty + 1.5) - empty;
    check (rests < 1.5, "then it rests again (%.1f%% of a core more)", rests);

    window.setVisible (false);
    testTheApp (file, empty);
    file.deleteFile();
    std::printf ("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
