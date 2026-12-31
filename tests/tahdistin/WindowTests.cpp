/*
  ==============================================================================
    Tahdistin - WindowTests.cpp

    Everything the mouse can do, on a real window. The events go in where the
    system's own ones do. The five tasks that Tahdistin is for are done from
    beginning to end, and their clicks are counted.

    tahdistin_window_tests [plugin|app|tasks]
  ==============================================================================
*/
#include "../../tahdistin/PhoneFile.h"
#include "../../tahdistin/Window.h"

#include "../Check.h"
#include "../guitar/Rehearsal.h"

#include <ctime>
#include <string>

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
    int clicks = 0;

    void send (juce::Point<float> p, juce::ModifierKeys mods)
    {
        const float scale = window.getDesktopScaleFactor();
        now += 10;
        juce::ModifierKeys::currentModifiers = mods;
        window.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p * scale, mods, 0.5f, 0.0f, now);
    }
    void click (juce::Point<float> p, int keys = 0, int times = 1)
    {
        now += 2000;                        // this is no double-click with what came before
        clicks += times;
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
        ++clicks;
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
    void press (const char* id)
    {
        if (last == &find (id))
            pump (520);                     // the same button again so soon would be a double-click
        if (dynamic_cast<juce::Button*> (&find (id)) != nullptr)
            last = &find (id);
        click (in (id));
    }
    const juce::Component* last = nullptr;
    juce::Component* countNo (int n)        // from 1
    {
        for (auto* const c : window.getChildren())
            if (c->getComponentID() == "count" && --n == 0)
                return c;
        return nullptr;
    }
    void pressTake (int n)                  // from 1
    {
        for (auto* const c : window.getChildren())
            if (c->getComponentID() == "take" && --n == 0)
                return click (c->getBounds().getCentre().toFloat());
    }
    void pressCount (int n) { click (countNo (n)->getBounds().getCentre().toFloat()); }
    bool on (const char* id) { return dynamic_cast<juce::Button&> (find (id)).getToggleState(); }
    juce::String text (const char* id) { return dynamic_cast<juce::Button&> (find (id)).getButtonText(); }
    /** Only written: neither Enter nor anything else says that it is done. */
    void write (const char* id, const juce::String& what)
    {
        press (id);
        juce::Label* label = dynamic_cast<juce::Label*> (&find (id));
        for (auto* const c : find (id).getChildren())
            if (label == nullptr)
                label = dynamic_cast<juce::Label*> (c);
        check (label != nullptr && label->isBeingEdited(), "%s can be typed", id);
        if (label != nullptr && label->getCurrentTextEditor() != nullptr)
            label->getCurrentTextEditor()->setText (what);
    }
    /** On the paper, at a time. */
    juce::Point<float> at (double seconds) { return window.paper().getPosition().toFloat() + juce::Point<float> (window.paper().xOf (seconds), 60.0f); }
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

/** The buttons that are filled with blue. */
juce::StringArray filled (tahdistin::Window& window)
{
    juce::StringArray all;
    for (auto* const c : window.getChildren())
        if (c->isVisible() && c->isEnabled() && (bool) c->getProperties()["next"])
            all.add (c->getComponentID());
    return all;
}

/** A session, its window on the screen, and a hand on the mouse. */
struct Bench
{
    explicit Bench (bool app = false, tahdistin::HostTools t = {}) : window (session, with (std::move (t), app))
    {
        window.onSetting = [this] (tahdistin::Setting s) { changed.push_back (s); };
        session.onChange = [this] { window.refresh(); };
        // Windows gives no mouse to what is behind the taskbar.
        if (const auto* const display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            window.fitInto (display->userBounds);
        window.addToDesktop (0);
        window.setVisible (true);
        window.setTopLeftPosition (0, 0);
        pump (100);
    }
    ~Bench() { sent.deleteFile(); }
    tahdistin::HostTools with (tahdistin::HostTools t, bool app)
    {
        if (app && ! t.isApp())
        {
            t.openSound = t.watchInput = [] (bool) { return juce::String(); };
            t.watchesInput = [] { return false; };
        }
        if (! app)
            t.toPlaylist = [this] (const juce::File& f) { sent = f; return true; };
        return t;
    }
    void settle() { for (int i = 0; i < 4000 && (pump (5), session.isWorking()); ++i) {} pump (60); }
    void drop (const juce::File& f)
    {
        ++mouse.clicks;
        window.filesDropped ({ f.getFullPathName() }, 100, 100);
        settle();
    }
    /** It comes into the track while the song plays from this beat on, and then the song stops. */
    void playIn (const AudioData& audio, double beat, double bpm)
    {
        std::vector<float> in (1024), out (1024);
        session.player.setSampleRate (audio.sampleRate);
        tahdistin::SongTime time { true, beat, bpm };
        for (int at = 0; at + 512 <= audio.frames; at += 512)
        {
            for (int k = 0; k < 512; ++k)
                in[2 * (size_t) k] = in[2 * (size_t) k + 1] = audio.at (0, at + k);
            session.player.process (in.data(), out.data(), 512, time);
            time.beat += 512 / audio.sampleRate * bpm / 60.0;
            if (at % 51200 == 0)
                pump (5);
        }
        time.playing = false;
        for (int i = 0; i < 4; ++i)
            session.player.process (in.data(), out.data(), 512, time);
        for (int i = 0; i < 100 && session.isRecording(); ++i)
            pump (10);
        settle();
    }
    bool told (tahdistin::Setting s) { const bool was = std::find (changed.begin(), changed.end(), s) != changed.end(); changed.clear(); return was; }
    juce::String says() const { return window.message(); }
    double bpm() const { return session.outcome()->correction.bpm; }

    tahdistin::Session session;
    juce::File sent;
    std::vector<tahdistin::Setting> changed;
    tahdistin::Window window;
    Mouse mouse { window };
};

AudioData monoOf (std::vector<float> samples)
{
    AudioData out;
    out.frames = (int) samples.size();
    out.pcmFloat = std::move (samples);
    return out;
}

/** Mains hum and hiss, and nobody who plays at the ends: as a phone records it. */
AudioData asFromPhone (const AudioData& a)
{
    const int before = 3 * 44100, after = 4 * 44100;
    std::vector<float> out ((size_t) (before + a.frames + after));
    juce::Random random (3);
    for (int i = 0; i < (int) out.size(); ++i)
        out[(size_t) i] = 0.55f * a.at (0, i - before) + 0.004f * (random.nextFloat() - 0.5f)
                          + (float) (0.012 * std::sin (6.283185 * 50.0 * i / 44100.0) + 0.008 * std::sin (6.283185 * 150.0 * i / 44100.0));
    return monoOf (std::move (out));
}

/** Faded out quickly at its end. */
AudioData part (const AudioData& a, double from, double to)
{
    std::vector<float> out;
    const int one = (int) (from * a.sampleRate), two = std::min (a.frames, (int) (to * a.sampleRate));
    for (int i = one; i < two; ++i)
        out.push_back (a.at (0, i) * std::min (1.0f, (float) (two - i) / 2205.0f));
    return monoOf (std::move (out));
}

AudioData joined (const AudioData& a, double pause, const AudioData& b)
{
    std::vector<float> out;
    for (int i = 0; i < a.frames + (int) (pause * a.sampleRate); ++i)
        out.push_back (a.at (0, i));
    for (int i = 0; i < b.frames; ++i)
        out.push_back (b.at (0, i));
    return monoOf (std::move (out));
}

const Pattern& patternOf (bool judge, int beatsInBar)
{
    static const auto ours = patterns (false), judges = patterns (true);
    for (const Pattern& p : judge ? judges : ours)
        if (p.beatsInBar == beatsInBar)
            return p;
    std::abort();
}

//==============================================================================
/** How far strums are from the nearest eighth of what is heard, in ms: half of them are nearer. */
double offBeat (const tahdistin::Session& s)
{
    std::vector<double> off;
    const auto& p = s.outcome()->sound->steady;
    for (const double t : s.outcome()->strums)
        off.push_back (std::abs (std::remainder (t - p.line, p.beat / 2)) * 1000.0);
    std::sort (off.begin(), off.end());
    return off.empty() ? 1000.0 : off[off.size() / 2];
}

void clicksOf (const char* task, const Bench& b, int most) { check (b.mouse.clicks <= most, "%s: %d clicks, and %d are allowed", task, b.mouse.clicks, most); }

/** They are done as somebody who has never seen the window would: always the blue button, unless the task asks for something else. */
void testTasks()
{
    using namespace tahdistin;
    const auto song = makeUp (patternOf (false, 4), 110.0, 7u);
    {
        std::puts ("Task 1: tidy a phone recording");
        Bench b (true);
        const juce::File file = takeFile (asFromPhone (song.audio));
        b.drop (file);
        const double all = b.session.cuts().length() / 44100.0;
        check (filled (b.window).isEmpty() && (bool) b.mouse.find ("for").getProperties()["asks"], "first it asks what it is for");
        b.mouse.press ("clean");
        b.settle();
        check (b.says().contains ("hum is gone") && b.says().contains ("empty ends are cut"), "it says what came of it: %s", b.says().toRawUTF8());
        check (all - b.session.cuts().length() / 44100.0 > 5.0 && b.session.outcome()->report.humHz == 50, "%.1f s of ends and the hum are gone", all - b.session.cuts().length() / 44100.0);
        check (filled (b.window) == juce::StringArray { "send" } && ! b.session.isQuantized(), "and Save is next");
        const auto files = [] { return Session::standardFolder().findChildFiles (juce::File::findFiles, false, "tahdistin* edited*"); };
        const auto before = files();
        b.mouse.press ("send");
        b.settle();
        auto after = files();
        after.removeIf ([&before] (const juce::File& f) { return before.contains (f); });
        check (after.size() == 1 && after[0].getSize() > 500000 && b.says().startsWith ("Saved in Documents") && b.mouse.text ("send") == "Saved", "saved: %s", b.says().toRawUTF8());
        clicksOf ("Task 1", b, 3);
        b.mouse.press ("send");
        check (files().size() == before.size() + 1 && b.says().contains ("already"), "once more doesn't make a second file: %s", b.says().toRawUTF8());
        // A change is shown, and Save takes it into the same file. Save As makes another.
        const auto about = [&] (double seconds)
        {
            b.mouse.send (b.mouse.find ("trace").getBounds().getTopLeft().toFloat().translated (b.window.paper().xOf (seconds), 120.0f), 0);
            pump (30);
            return b.window.explanation();
        };
        check (about (b.session.toHeard (0)).contains ("cut from the beginning") && about (b.session.toHeard (0) + 3.0).startsWith ("Drag to select"), "the paper says what was cut: %s", about (b.session.toHeard (0)).toRawUTF8());
        const auto had = after[0].getSize();
        const int length = b.session.cuts().length();
        b.session.keepOnly ({ 0, length / 2 });
        b.settle();
        check (b.mouse.text ("send") == "Save" && b.mouse.text ("sendMore").startsWith ("Changed since"), "a change since saving is told");
        b.mouse.press ("send");
        b.settle();
        check (files().size() == before.size() + 1 && after[0].getSize() < had && b.says().startsWith ("Saved again"), "and goes into the same file: %s", b.says().toRawUTF8());
        const juce::File named = juce::File::createTempFile (".wav");
        const auto small = after[0].getSize();
        b.window.saveAsFile (named);
        b.settle();
        check (named.getSize() == small && b.session.savedAs() == named && b.says().startsWith ("Saved as " + named.getFileName()), "Save As: %s", b.says().toRawUTF8());
        b.mouse.press ("undo");
        b.settle();
        b.mouse.press ("send");
        b.settle();
        check (named.getSize() == had && after[0].getSize() == small, "and Save goes on with that one");
        const auto original = file.getSize();
        b.window.saveAsFile (file);
        check (file.getSize() == original && b.says().contains ("recording itself"), "but never over the recording: %s", b.says().toRawUTF8());
        named.deleteFile();
        for (const auto& f : after)
            f.deleteFile();
        file.deleteFile();
    }

    const double begins = song.timeOf (song.firstBar + 4);
    const juce::File lick = takeFile (part (song.audio, begins - 0.1, begins + 4.0 * 60.0 / 110.0));
    {
        std::puts ("Task 2: a lick of two seconds, and its tempo is known");
        Bench b (true);
        b.drop (lick);
        b.mouse.write ("bpm", "110");
        b.mouse.press ("quantize");                 // without Enter
        b.settle();
        check (b.session.isQuantized() && std::abs (b.bpm() - 110.0) < 0.001, "the typed tempo counts (%.2f), and Quantize waited for it: %s", b.bpm(), b.says().toRawUTF8());
        check (offBeat (b.session) < 5.0, "the strums are on the beat (%.1f ms)", offBeat (b.session));
        check (filled (b.window) == juce::StringArray { "send" }, "and Save is next");
        ++b.mouse.clicks;                           // Save itself was tried above
        clicksOf ("Task 2, known", b, 4);
    }
    {
        std::puts ("Task 2: and its tempo is only tapped");
        Bench b (true);
        b.drop (lick);
        double last = 0.0;
        for (int i = 0; i < 4; ++i)
        {
            while (i > 0 && juce::Time::getMillisecondCounterHiRes() - last < 60000.0 / 110.0 - 1.0)
                pump (1);
            last = juce::Time::getMillisecondCounterHiRes();
            b.mouse.send (b.mouse.in ("tap"), 0);
            b.mouse.send (b.mouse.in ("tap"), juce::ModifierKeys::leftButtonModifier);
            b.mouse.send (b.mouse.in ("tap"), 0);
            ++b.mouse.clicks;
        }
        check (b.says().startsWith ("About 1"), "it says how fast: %s", b.says().toRawUTF8());
        b.mouse.press ("quantize");
        b.settle();
        check (b.session.isQuantized() && std::abs (b.bpm() - 110.0) < 6.0, "tapped about as fast, it gets the tempo that it has (%.1f): %s", b.bpm(), b.says().toRawUTF8());
        ++b.mouse.clicks;
        clicksOf ("Task 2, tapped", b, 7);
    }
    lick.deleteFile();
    {
        std::puts ("Task 3: a whole take, where the first count is wrong");
        const auto waltz = makeUp (patternOf (true, 3), 104.0, 43u, 180.0);
        const juce::File file = takeFile (waltz.audio);
        Bench b (true);
        b.drop (file);
        b.mouse.press ("find");
        b.settle();
        check (! b.session.isQuantized() && b.says().contains ("counted in") && b.window.paper().seconds() < 40.0, "it says what it found, near enough to see the beats: %s", b.says().toRawUTF8());
        check (filled (b.window).size() == 1, "one thing is next: %s", filled (b.window).joinIntoString (", ").toRawUTF8());
        b.mouse.pressCount (3);
        b.settle();
        check (b.session.player.isListening() && b.session.player.click && b.session.outcome()->reading == 2 && b.says().startsWith ("Playing"), "another count is heard at once with the metronome: %s", b.says().toRawUTF8());
        b.mouse.pressCount (1);
        b.settle();
        check (b.session.player.isListening() && b.session.outcome()->reading == 0, "and then the first one again, without a stop");
        b.mouse.press ("quantize");
        b.settle();
        check (b.session.isQuantized() && b.session.player.isListening() && b.says().startsWith ("Quantized. "), "it goes on playing while it is quantized: %s", b.says().toRawUTF8());
        check (filled (b.window) == juce::StringArray { "send" }, "and Save is next");
        clicksOf ("Task 3", b, 6);
        file.deleteFile();
    }
    {
        std::puts ("Task 4: the good start of one attempt and the good end of the next");
        const auto two = makeUp (patternOf (false, 4), 110.0, 22u);
        const double broke = song.timeOf (song.firstBar + 9.3), pause = 2.7;
        const juce::File file = takeFile (joined (part (song.audio, 0.0, broke), pause, two.audio));
        Bench b (true);
        b.drop (file);
        // By eye: from the third bar of the first to a little before the second begins.
        const double from = song.timeOf (song.firstBar + 8), to = broke + pause + two.timeOf (two.firstBar);
        b.mouse.drag (b.mouse.at (leadSeconds + from - 0.03), b.mouse.at (leadSeconds + to - 0.03));
        check (b.window.paper().selection().any() && b.mouse.find ("delete").isVisible() && b.says().contains ("selected"), "what is selected can be cut: %s", b.says().toRawUTF8());
        const int was = b.session.cuts().length();
        b.mouse.press ("delete");
        b.settle();
        check (std::abs ((was - b.session.cuts().length()) / 44100.0 - (to - from)) < 0.1 && b.says().startsWith ("Deleted"), "%s", b.says().toRawUTF8());
        check (! b.mouse.find ("delete").isVisible(), "and the buttons for it are gone");
        check (std::abs (b.window.paper().cursor() - (leadSeconds + from - 0.03 - 2.0)) < 0.1, "Play begins two seconds before the cut");
        ++b.mouse.clicks;
        clicksOf ("Task 4", b, 4);
        b.mouse.press ("find");
        b.settle();
        check (std::abs (b.bpm() - 110.0) < 1.5, "both together have one count: %s", b.says().toRawUTF8());
        file.deleteFile();
    }
    {
        std::puts ("Task 5: in FL Studio, with the song");
        Bench b;
        b.session.setSongBpm (110.0);
        const double firstBar = song.beats[(size_t) song.firstBar];
        const AudioData played = part (song.audio, firstBar - 0.02, 100.0);
        b.mouse.press ("record");
        check (b.session.player.recording() == Player::Recording::waiting && b.says().startsWith ("Ready to record with the song"), "%s", b.says().toRawUTF8());
        b.playIn (played, 64.0, 110.0);
        check (! b.session.isRecording() && b.says().contains ("from bar 17") && ! b.session.isDetected(), "it ends with the song: %s", b.says().toRawUTF8());
        b.mouse.press ("find");
        b.settle();
        check (b.says().contains ("the same as the song"), "%s", b.says().toRawUTF8());
        b.mouse.press ("quantize");
        b.settle();
        b.changed.clear();
        b.mouse.drag (b.mouse.in ("timing", 0.98f, 0.8f), b.mouse.in ("timing", 0.5f, 0.8f));
        b.settle();
        check (std::abs (b.session.get (settingTiming) - 0.5f) < 0.03f && b.told (settingTiming), "by half (%.2f), and FL Studio hears of it", b.session.get (settingTiming));
        const float half = b.session.get (settingTiming);
        b.mouse.press ("send");
        b.settle();
        check (b.sent.existsAsFile() && b.sent.getSize() > 1000000 && ! b.session.isOn (settingWithSong) && b.says().startsWith ("Sent to the Playlist, at bar 17"), "%s", b.says().toRawUTF8());
        check (b.mouse.text ("send") == "Sent" && filled (b.window).isEmpty(), "and that is done");
        clicksOf ("Task 5, first take", b, 5);

        b.mouse.clicks = 0;
        b.sent.deleteFile();
        b.mouse.press ("record");
        b.playIn (played, 96.0, 110.0);
        check (b.session.isOn (settingWithSong) && ! b.session.isQuantized() && filled (b.window) == juce::StringArray { "same" }, "the next take plays with the song again, as it was played: %s", b.says().toRawUTF8());
        b.mouse.press ("same");
        b.settle();
        check (b.session.isQuantized() && juce::exactlyEqual (b.session.get (settingTiming), half) && b.says().startsWith ("Same as last take: 110 in 4"), "%s", b.says().toRawUTF8());
        b.mouse.press ("send");
        b.settle();
        check (b.sent.existsAsFile() && b.says().contains ("at bar 25"), "%s", b.says().toRawUTF8());
        clicksOf ("Task 5, next take", b, 3);
        b.mouse.press ("undo");
        b.settle();
        check (! b.session.isQuantized() && b.session.source() != nullptr && ! b.session.isDetected(), "one Undo takes all of it back: %s", b.says().toRawUTF8());
    }
}

/** Eight takes of the same piece in one recording, the first and the last one cut off. */
void testTakes()
{
    using namespace tahdistin;
    const Rehearsal r = rehearse (patternOf (false, 4), 92.0, 3u, 8, 14.0);
    const juce::File file = takeFile (r.audio);
    {
        std::puts ("Task 6: the best one of many takes");
        Bench b (true);
        b.drop (file);
        const int whole = b.session.cuts().length();
        check (! b.session.looksForTakes() && ! b.mouse.find ("take").isVisible(), "nothing looks for them unasked");
        b.mouse.press ("trim");
        b.settle();
        check (b.says().contains ("Press Find takes") && b.session.cuts().length() == whole, "Trim ends says what to do: %s", b.says().toRawUTF8());
        b.mouse.press ("findTakes");
        b.settle();
        check (b.says().startsWith ("8 takes") && b.says().contains ("Number " + juce::String (r.best + 1)) && b.session.cuts().length() == whole, "%s", b.says().toRawUTF8());
        check (filled (b.window) == juce::StringArray { "keepTake" } && b.window.paper().selection().any(), "keeping the best one is next");
        b.mouse.press ("keepTake");
        b.settle();
        check (b.session.keptTake() == r.best && b.session.cuts().length() < whole / 4 && b.says().startsWith ("Only take"), "%s", b.says().toRawUTF8());
        b.mouse.press ("find");
        b.settle();
        b.mouse.press ("quantize");
        b.settle();
        check (b.session.isQuantized() && std::abs (b.bpm() / 92.0 - 1.0) < 0.03 && filled (b.window) == juce::StringArray { "send" }, "it goes on like any take: %s", b.says().toRawUTF8());
        --b.mouse.clicks;                           // Trim ends was only tried
        clicksOf ("Task 6", b, 5);
    }
    {
        std::puts ("Another take than the best one");
        Bench b;
        b.drop (file);
        const int whole = b.session.cuts().length();
        b.window.key (juce::KeyPress ('k', {}, 'k'));
        b.settle();
        check (b.session.takes() != nullptr && b.mouse.on ("findTakes"), "K looks for them");
        const int other = r.best == 2 ? 3 : 2;
        b.mouse.pressTake (other + 1);
        pump (60);
        const Selection s = b.session.placeOfTake (other), chosen = b.window.paper().selection();
        check (b.session.player.isListening() && chosen.from == s.from && chosen.to == s.to && b.mouse.text ("keepTake") == "Keep only take " + juce::String (other + 1), "a number plays it and selects it");
        pump (520);
        b.mouse.pressTake (other + 1);
        check (! b.session.player.isListening(), "and stops it");
        const Selection first = b.session.placeOfTake (4);
        const auto strip = b.window.paper().getPosition().toFloat() + juce::Point<float> (b.window.paper().xOf (leadSeconds + (first.from + first.to) / 88200.0), 36.0f);
        b.mouse.click (strip);
        check (b.mouse.text ("keepTake") == "Keep only take 5", "so does the strip above the trace: %s", b.mouse.text ("keepTake").toRawUTF8());
        b.session.player.stop();
        b.mouse.press ("keepTake");
        b.settle();
        const int length = b.session.cuts().length();
        check (b.session.keptTake() == 4, "%s", b.says().toRawUTF8());
        b.mouse.pressTake (r.best + 1);
        b.settle();
        check (b.session.keptTake() == r.best && b.session.cuts().length() != length, "then a number swaps it: %s", b.says().toRawUTF8());
        pump (520);
        b.mouse.press ("keepTake");
        b.settle();
        check (b.session.keptTake() < 0 && b.session.cuts().length() == whole, "and once more has everything back: %s", b.says().toRawUTF8());
        b.mouse.press ("undo");
        b.settle();
        check (b.session.keptTake() == r.best, "Undo: %s", b.says().toRawUTF8());
    }
    {
        std::puts ("Keep the best at once");
        HostTools tools;
        tools.preferences = file.getSiblingFile (file.getFileNameWithoutExtension() + " preferences.xml");
        Bench b (true, tools);
        b.drop (file);
        b.mouse.press ("findTakes");
        b.settle();
        check (! b.mouse.on ("keepAtOnce"), "is off until somebody wants it");
        b.mouse.press ("keepAtOnce");
        Bench c (true, tools);
        c.drop (file);
        c.mouse.press ("findTakes");
        c.settle();
        check (c.mouse.on ("keepAtOnce") && c.session.keptTake() == r.best, "then one press is enough: %s", c.says().toRawUTF8());
        const int kept = c.session.cuts().length();
        c.mouse.press ("undo");
        c.settle();
        check (c.session.cuts().length() > 3 * kept, "with Undo: %s", c.says().toRawUTF8());
        c.mouse.press ("keepAtOnce");
        check (! c.mouse.on ("keepAtOnce"), "and off again");
        tools.preferences.deleteFile();
    }
    file.deleteFile();
}

/** What the plugin's window has: everything but the sound card. */
template <typename Take> void testThePlugin (const Take& made, const juce::File& file, double empty)
{
    Bench b;
    auto& [session, sent, changed, window, mouse] = b;
    auto settle = [&] { b.settle(); };
    session.setSongBpm (110.0);

    std::puts ("Empty");
    check (! mouse.find ("play").isEnabled() && ! mouse.find ("send").isEnabled() && ! mouse.find ("clean").isEnabled() && ! mouse.find ("delete").isVisible(), "nothing to press but Load and Record");
    const double idle = restingLoad (empty + 1.0) - empty;
    check (idle < 1.0, "and nothing to do (%.1f%% of a core more than an empty window's %.1f)", idle, empty);
    check (window.isInterestedInFileDrag ({ "/somewhere/notes.txt" }), "any file can be dropped");
    window.filesDropped ({ "/somewhere/notes.txt" }, 100, 100);
    check (window.message().startsWith ("notes.txt can't be read") && ! session.isLoading(), "and one that is no sound gets an answer: %s", window.message().toRawUTF8());
    window.filesDropped ({ file.getFullPathName() }, 100, 100);
    settle();
    check (session.outcome() != nullptr && ! session.isDetected() && mouse.find ("send").isEnabled() && ! mouse.find ("quantize").isEnabled(), "a dropped take is there as it came in");
    check (window.message().contains ("What is it for"), "and the line says how to go on: %s", window.message().toRawUTF8());
    mouse.send (mouse.in ("find"), 0);
    pump (30);
    check (window.explanation().contains ("Key: F") && window.message().contains ("What is it for"), "the other line explains what is under the mouse: %s", window.explanation().toRawUTF8());
    mouse.press ("find");
    settle();
    check (window.message().endsWith ("Next: Quantize.") && filled (window) == juce::StringArray { "quantize" }, "the line tells what came of it, and what is next is blue: %s", window.message().toRawUTF8());
    check (session.outcome()->sure && ! session.isQuantized() && mouse.on ("find"), "Find the beat counts it");
    mouse.press ("all");
    mouse.press ("quantize");
    settle();
    check (session.isQuantized() && window.message().startsWith ("Quantized. "), "and Quantize moves it: %s", window.message().toRawUTF8());
    pump (520);
    mouse.click (mouse.in ("quantize"), 0, 2);
    settle();
    check (! session.isQuantized(), "a double-click counts as one press");
    pump (520);
    mouse.press ("quantize");
    settle();
    check (session.isQuantized(), "and one more moves it again");
    for (int i = 0; i < 2; ++i)
        mouse.press ("undo");
    settle();
    check (session.isQuantized() && window.message().startsWith ("Taken back: "), "Undo says what it did: %s", window.message().toRawUTF8());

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
    check (session.knowsNoise() && session.isCleaned() && session.get (tahdistin::settingNoise) > 0.4f, "This is only noise turns Clean on");
    settle();
    mouse.drag (mouse.at (5.03), mouse.at (6.01), juce::ModifierKeys::altModifier);
    mouse.press ("leave");
    settle();
    check (session.leftAsPlayed().size() == 1 && window.message().contains ("as you played it"), "Leave as played");
    pump (520);
    mouse.press ("leave");
    settle();
    check (session.leftAsPlayed().empty(), "and back");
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
    const auto found = paper.selection();
    mouse.drag (mouse.at (session.toHeard (found.to)), mouse.at (session.toHeard (found.to) + 0.3), juce::ModifierKeys::altModifier);
    check (paper.selection().from == found.from && paper.selection().to > found.to + 10000, "and its edge can be dragged (%.2f s more)", (paper.selection().to - found.to) / 44100.0);
    mouse.press ("closer");
    mouse.press ("closer");
    check (paper.seconds() < made.audio.frames / 44100.0 / 3.0, "+ zooms in");
    mouse.press ("wider");
    mouse.press ("all");
    check (paper.showsAll() && paper.seconds() > made.audio.frames / 44100.0 - 0.1, "and All shows everything again");

    std::puts ("Listening");
    mouse.click (mouse.at (3.0));
    check (std::abs (paper.cursor() - 3.0) < 0.05 && ! paper.selection().any(), "a click moves the mark");
    mouse.press ("click");
    mouse.press ("play");
    std::vector<float> in (1024), out (1024);
    session.player.process (in.data(), out.data(), 512, {});
    check (session.player.isListening() && std::abs (session.player.position() - paper.cursor()) < 0.05 && session.player.click, "Play begins there, with a click");
    pump (80);
    check (mouse.text ("play").endsWith ("Stop"), "its button says Stop now");
    mouse.press ("play");
    check (! session.player.isListening(), "and stops");
    mouse.drag (mouse.at (5.0), mouse.at (6.0), juce::ModifierKeys::altModifier);
    mouse.press ("play");
    double furthest = 0.0;
    for (int i = 0; i < 200 && session.player.isListening(); ++i)
    {
        session.player.process (in.data(), out.data(), 512, {});
        furthest = std::max (furthest, session.player.position());
    }
    check (! session.player.isListening() && furthest > 5.9 && furthest < 6.1, "a selection is played to its end (%.2f)", furthest);
    pump (80);
    window.key (juce::KeyPress (juce::KeyPress::escapeKey));
    check (! paper.selection().any(), "Esc lets go of it");
    mouse.press ("before");
    check (session.compares() && mouse.on ("before") && ! mouse.on ("after"), "Before");
    mouse.press ("after");
    check (! session.compares(), "and After");

    std::puts ("The count");
    mouse.press ("find");
    check (session.isQuantized(), "Find the beat pressed again only shows the counts");
    mouse.press ("later");
    settle();
    check (std::abs (std::remainder (session.outcome()->sound->steady.line - line - beat, 4 * beat)) < 0.02 && ! session.isQuantized(), "the bar moves, and waits for Quantize");
    mouse.press ("earlier");
    settle();
    session.setSongBpm (112.0);
    pump (100);
    mouse.press ("details");
    check (mouse.find ("exactly").isEnabled() && ! mouse.find ("songTempo").isEnabled(), "a song at 112 can be matched, and its tempo is FL Studio's");
    mouse.press ("exactly");
    settle();
    check (std::abs (session.outcome()->correction.bpm - 112.0) < 1.0e-6 && mouse.on ("exactly"), "and is");
    mouse.write ("bpm", "20");
    mouse.press ("details");
    check (window.message() == "Between 30 and 300, please.", "a tempo that can't be gets an answer");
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

    std::puts ("Amounts");
    changed.clear();
    mouse.press ("quantize");
    settle();
    check (session.isQuantized() && b.told (tahdistin::settingOn), "Quantize, and the host hears of it");
    mouse.press ("quantize");
    settle();
    check (! session.isQuantized() && mouse.find ("timing").isEnabled() && window.message().startsWith ("Quantize is off"), "a second press takes it back");
    mouse.drag (mouse.in ("timing", 0.9f, 0.8f), mouse.in ("timing", 0.7f, 0.8f));
    check (! session.isQuantized() && ! (bool) mouse.find ("timing").getProperties()["live"], "an amount alone doesn't quantize, and stays gray");
    mouse.press ("quantize");
    settle();
    mouse.press ("grid");
    check (session.isOn (tahdistin::settingExtreme) && b.told (tahdistin::settingExtreme), "The grid");
    settle();
    mouse.drag (mouse.in ("timing", 0.7f, 0.8f), mouse.in ("timing", 0.4f, 0.8f));
    check (session.get (tahdistin::settingTiming) < 0.6f && b.told (tahdistin::settingTiming), "How much is dragged (%.2f)", session.get (tahdistin::settingTiming));
    mouse.press ("undo");
    check (session.get (tahdistin::settingTiming) > 0.6f, "one Undo takes the whole turn back (%.2f)", session.get (tahdistin::settingTiming));
    settle();
    mouse.write ("timing", "33");
    mouse.press ("details");
    settle();
    check (std::abs (session.get (tahdistin::settingTiming) - 0.33f) < 0.001f, "typed exactly, without Enter (%.2f)", session.get (tahdistin::settingTiming));
    mouse.click (mouse.in ("timing", 0.2f, 0.8f), 0, 2);
    settle();
    check (session.get (tahdistin::settingTiming) == 1.0f, "a double-click puts it back (%.2f)", session.get (tahdistin::settingTiming));
    if (! mouse.find ("step").isVisible())
        mouse.press ("details");
    mouse.click (mouse.find ("step").getBounds().getCentre().toFloat().translated (330.0f, 0.0f));
    settle();
    check (session.grid() == 3 && session.isQuantized(), "the grid can be triplets");
    mouse.press ("undo");
    settle();
    mouse.press ("cleanMore");
    check (mouse.find ("noise").isVisible() && ! mouse.find ("timing").isVisible() && ! session.isCleaned(), "the line below a button only shows its amounts");
    changed.clear();
    mouse.drag (mouse.in ("noise", 0.5f, 0.8f), mouse.in ("noise", 0.8f, 0.8f));
    check (session.get (tahdistin::settingNoise) > 0.6f && session.isCleaned() && b.told (tahdistin::settingClean), "Noise is heard as soon as it is turned (%.2f)", session.get (tahdistin::settingNoise));
    session.set (tahdistin::settingClicks, 0.55f);
    pump (60);
    check (std::abs (dynamic_cast<juce::Slider&> (mouse.find ("clicks")).getValue() - 55.0) < 1.0, "what the host turns is seen");
    settle();

    std::puts ("Keys");
    const auto type = [&] (int c) { pump (520); return window.key (juce::KeyPress (c, {}, (juce::juce_wchar) c)); };
    check (type ('q') && (settle(), ! session.isQuantized()) && type ('q') && (settle(), session.isQuantized()), "Q");
    check (type ('b') && session.compares() && type ('b') && ! session.compares(), "B");
    const double lineBefore = session.pulse().line;
    check (type (']') && (settle(), std::abs (session.pulse().line - lineBefore) > 0.1), "]");
    check (type ('[') && (settle(), std::abs (session.pulse().line - lineBefore) < 0.05), "[");
    check (type ('2') && (settle(), session.outcome()->reading == 1 && session.player.isListening()) && type ('1') && (settle(), session.outcome()->reading == 0) && type ('1') && ! session.player.isListening(), "1 and 2");
    const auto space = [&] { return window.key (juce::KeyPress (juce::KeyPress::spaceKey)); };
    const bool begins = space() && session.player.isListening();
    space();
    check (begins && session.player.isListening(), "a space bar that is held down doesn't stop what it began");
    pump (200);
    check (space() && ! session.player.isListening(), "but a quick second press does");
    check (! type ('r') && ! session.isRecording(), "R belongs to FL Studio");
    check (type ('q') && ! window.key (juce::KeyPress ('x', {}, 'x')), "and so does all that means nothing here");
    settle();

    std::puts ("Playlist");
    mouse.press ("send");
    settle();
    check (sent.existsAsFile() && sent.getSize() > 1000000 && ! session.isOn (tahdistin::settingWithSong), "Send writes the take and turns Play with song off");
    check (window.message().startsWith ("Sent to the Playlist") && mouse.find ("withSongInstead").isVisible(), "and says so");
    sent.deleteFile();

    std::puts ("Recording");
    mouse.press ("record");
    check (session.isRecording() && session.player.recording() == tahdistin::Player::Recording::waiting && mouse.text ("record") == "Start now", "waits for the song");
    check (window.key (juce::KeyPress (juce::KeyPress::escapeKey)) && ! session.isRecording() && session.source() != nullptr, "Esc calls it off");
    mouse.press ("record");
    mouse.click (mouse.in ("record"));
    check (session.player.recording() == tahdistin::Player::Recording::waiting, "a double-click doesn't start without the song");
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

}

/** The app's window: what FL Studio did is gone, and the level and the song's tempo are there instead. */
void testTheApp (const juce::File& file, double empty)
{
    std::puts ("The app's window");
    bool watched = false, there = true;
    int opened = 0;
    double tempo = -1.0;
    const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("tahdistin-window", {});
    tahdistin::HostTools tools;
    tools.preferences = folder.getChildFile ("Preferences.xml");
    tools.openSound = [&] (bool toRecord) { watched = watched && toRecord; return juce::String(); };
    tools.chooseSound = [&] (juce::Component&) { ++opened; };
    tools.watchInput = [&] (bool on) { watched = on && there; return on && ! there ? juce::String ("It isn't connected.") : juce::String(); };
    tools.watchesInput = [&] { return watched; };
    tools.songTempo = [&] (double bpm) { tempo = bpm; };
    Bench b (true, tools);
    auto& [session, sent, changed, window, mouse] = b;
    auto settle = [&] { b.settle(); };
    auto button = [&] (const char* id) -> juce::Button& { return dynamic_cast<juce::Button&> (mouse.find (id)); };
    std::vector<float> in (1024), out (1024);
    auto comesIn = [&] (float loud, int blocks)
    {
        std::fill (in.begin(), in.end(), loud);
        for (int i = 0; i < blocks; ++i)
            session.player.process (in.data(), out.data(), 512, {});
        pump (80);
    };

    check (window.findChildWithID ("withSong") == nullptr && window.findChildWithID ("startBar") == nullptr && button ("send").getButtonText() == "Save", "nothing of FL Studio's is left");
    for (const char* id : { "sound", "level" })
        check (mouse.find (id).isVisible() && mouse.find (id).isEnabled(), "%s can be used before there is a take", id);
    mouse.press ("sound");
    check (opened == 1, "Sound card asks which one");

    std::puts ("The input level");
    mouse.press ("level");
    check (watched && button ("level").getToggleState() && window.message().startsWith ("Nothing comes in"), "Check my input opens it");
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
    mouse.press ("find");
    settle();
    check (! mouse.find ("songTempo").isVisible(), "is a detail");
    mouse.press ("details");
    auto& field = dynamic_cast<juce::Slider&> (mouse.find ("songTempo"));
    check (field.isVisible() && field.getTextFromValue (field.getValue()) == "None" && session.songBpm() == 0.0, "and there is none at first");
    mouse.write ("songTempo", "112,5");
    mouse.press ("details");                    // that is no Enter
    check (session.songBpm() == 112.5 && tempo == 112.5 && field.getTextFromValue (field.getValue()) == "112.50", "typed with a comma (%s)", field.getTextFromValue (field.getValue()).toRawUTF8());
    mouse.press ("details");
    mouse.write ("songTempo", "112");
    window.key (juce::KeyPress ('m', {}, 'm'));
    check (session.songBpm() == 112.0 && mouse.find ("exactly").isEnabled() && ! mouse.on ("exactly"), "a take at 110 can be matched to 112");
    mouse.press ("exactly");
    settle();
    check (std::abs (b.bpm() - 112.0) < 1.0e-6 && mouse.on ("exactly"), "and is");
    mouse.press ("exactly");
    settle();
    check (std::abs (b.bpm() - 110.0) < 0.5 && ! mouse.on ("exactly"), "or not (%.1f)", b.bpm());
    mouse.write ("songTempo", "");
    window.key (juce::KeyPress ('m', {}, 'm'));
    check (session.songBpm() == 0.0 && tempo == 0.0 && field.getTextFromValue (field.getValue()) == "None" && ! mouse.find ("exactly").isEnabled(), "cleared, there is none");
    mouse.drag (mouse.in ("songTempo", 0.2f), mouse.in ("songTempo", 0.6f));
    pump (60);
    check (tempo > 30.0 && tempo == std::round (tempo), "a drag gives whole numbers (%.2f)", tempo);

    std::puts ("Purposes");
    mouse.press ("purpose");
    mouse.click (mouse.find ("own").getBounds().getCentre().toFloat().translated (-600.0f, -50.0f));       // the first card or beside it: nothing breaks
    settle();
    const auto card = [&] (int n)
    {
        for (auto* const c : window.getChildren())
            if (c->getComponentID() == "for" && --n == 0)
                return c;
        return static_cast<juce::Component*> (nullptr);
    };
    mouse.press ("purpose");
    mouse.click (card (4)->getBounds().getCentre().toFloat());
    settle();
    check (session.isOn (tahdistin::settingExtreme) && session.get (tahdistin::settingTiming) == 1.0f && ! session.isQuantized() && ! session.isCleaned(), "Tight to the grid only sets amounts: %s", window.message().toRawUTF8());
    mouse.press ("purpose");
    mouse.click (card (2)->getBounds().getCentre().toFloat());
    settle();
    check (! session.isOn (tahdistin::settingExtreme) && session.get (tahdistin::settingTiming) == 0.5f && mouse.text ("purpose").startsWith ("Keep my feel"), "Keep my feel sets others");
    session.adjust (tahdistin::settingTiming, 0.35f, true);
    window.nameOwn();
    auto& name = dynamic_cast<juce::Label&> (mouse.find ("ownName"));
    check (name.isVisible() && name.isBeingEdited(), "the amounts can get a name of their own");
    if (auto* const e = name.getCurrentTextEditor())
        e->setText ("Porch");
    name.hideEditor (false);
    pump (60);
    {
        const auto kept = tahdistin::Preferences (folder.getChildFile ("Preferences.xml")).own();
        check (kept.size() == 1 && kept[0].name == "Porch" && std::abs (kept[0].amounts[0].second - 0.35f) < 0.001f, "which is there the next time: %s", window.message().toRawUTF8());
        check (tahdistin::Preferences (folder.getChildFile ("Preferences.xml")).get ("details2"), "and so are the opened details");
    }
    window.nameOwn();
    if (auto* const e = name.getCurrentTextEditor())
        e->setText ("Just clean it");
    name.hideEditor (false);
    pump (60);
    check (window.message().contains ("another name") && tahdistin::Preferences (folder.getChildFile ("Preferences.xml")).own().size() == 1, "but not the name of one that comes with it");

    if (tahdistin::canWriteMp3())
    {
        std::puts ("MP3");
        mouse.press ("send");
        settle();
        mouse.press ("mp3");
        settle();
        const auto files = tahdistin::Session::standardFolder().findChildFiles (juce::File::findFiles, false, file.getFileNameWithoutExtension() + "*");
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        double seconds[2] {};
        juce::int64 sizes[2] {};
        for (const auto& f : files)
            if (const std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (f)); r != nullptr)
            {
                seconds[f.hasFileExtension ("mp3")] = (double) r->lengthInSamples / r->sampleRate;
                sizes[f.hasFileExtension ("mp3")] = f.getSize();
            }
        check (files.size() == 2 && seconds[0] > 5.0 && std::abs (seconds[0] - seconds[1]) < 0.2 && sizes[1] * 3 < sizes[0], "is written beside the WAV: %.2f and %.2f s, %d and %d kB. %s", seconds[0], seconds[1], (int) (sizes[0] / 1000), (int) (sizes[1] / 1000), window.message().toRawUTF8());
        for (const auto& f : files)
            f.deleteFile();
    }
    else
        check (! mouse.find ("mp3").isVisible(), "MP3 isn't offered where nothing can write it");

    const double rests = restingLoad (empty + 1.5) - empty;
    check (rests < 1.5, "then it rests (%.1f%% of a core more)", rests);
    folder.deleteRecursively();
}

} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const std::string only = argc > 1 ? argv[1] : "";
    if (only.empty() || only == "tasks")
        testTasks();
    if (only.empty() || only == "takes")
        testTakes();

    // What the system itself takes for a window with nothing in it.
    double empty = 0.0;
    if (only != "tasks" && only != "takes")
    {
        juce::Component nothing;
        nothing.setSize (tahdistin::Window::width, tahdistin::Window::height);
        nothing.addToDesktop (0);
        nothing.setVisible (true);
        pump (300);
        empty = load();
    }
    const auto made = makeUp (patternOf (false, 4), 110.0, 7u);
    const juce::File file = takeFile (made.audio);
    if (only.empty() || only == "plugin")
        testThePlugin (made, file, empty);
    if (only.empty() || only == "app")
        testTheApp (file, empty);
    file.deleteFile();
    std::printf ("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
