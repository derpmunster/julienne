/*
  ==============================================================================
    Julienne - WindowTests.cpp

    Everything the mouse can do, on a real window, at every usual scale. The
    events go in where the system's own ones do.
  ==============================================================================
*/
#include "Check.h"
#include "TestSounds.h"
#include "Window.h"

#include <ctime>

using namespace julienne;
using namespace julienne::tests;

namespace
{

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

/** Percent of one core while a second goes by. */
double load()
{
    const auto began = std::clock();
    const double from = juce::Time::getMillisecondCounterHiRes();
    pump (1000);
    return 100000.0 * (double) (std::clock() - began) / CLOCKS_PER_SEC / (juce::Time::getMillisecondCounterHiRes() - from);
}

struct Mouse
{
    explicit Mouse (Window& w) : window (w) {}

    juce::Component& find (const char* id)
    {
        auto* c = window.findChildWithID (id);
        jassert (c != nullptr);
        return *c;
    }

    void send (juce::Point<float> p, juce::ModifierKeys mods)
    {
        const float scale = juce::Desktop::getInstance().getGlobalScaleFactor();
        now += 10;
        juce::ModifierKeys::currentModifiers = mods;        // JUCE takes the keys from here, only the buttons from the event
        window.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, p * scale, mods, 0.5f, 0.0f, now);
    }

    /** Everything starts with this. The system's own messages, such as the real mouse without a button held,
        get their turn here and not in the middle of a drag. */
    void move (juce::Point<float> p, int keys = 0)
    {
        pump (5);
        send (p, keys);
    }

    void down (juce::Point<float> p, int keys = 0) { send (p, juce::ModifierKeys::leftButtonModifier | keys); }
    void up (juce::Point<float> p, int keys = 0) { send (p, keys); }

    void click (juce::Point<float> p, int keys = 0, int times = 1)
    {
        now += 2000;                        // this is no double-click with what came before
        move (p, keys);
        for (int i = 0; i < times; ++i)
        {
            down (p, keys);
            up (p, keys);
        }
    }

    void drag (juce::Point<float> from, juce::Point<float> to, int keys = 0)
    {
        now += 2000;
        move (from, keys);
        down (from, keys);
        for (int i = 1; i <= 8; ++i)
            down (from + (to - from) * ((float) i / 8.0f), keys);
        up (to, keys);
    }

    juce::Point<float> in (const char* id, float x, float y)       // in parts of its size
    {
        const auto b = find (id).getBounds().toFloat();
        return b.getTopLeft() + juce::Point<float> (b.getWidth() * x, b.getHeight() * y);
    }

    Window& window;
    juce::int64 now = juce::Time::currentTimeMillis();
};

/** Four bars at 100 BPM, with a hit on every eighth. */
juce::File loopFile()
{
    std::vector<Part> parts;
    for (int i = 0; i < 32; ++i)
        parts.push_back ({ i * 30.0 / 100.0, "KhShKKSh"[i % 8] });
    const AudioData audio = mix (parts, 9.6, 44100.0, 1, true);
    juce::AudioBuffer<float> buffer (1, audio.frames);
    for (int i = 0; i < audio.frames; ++i)
        buffer.setSample (0, i, audio.at (0, i));
    const juce::File file = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("julienne", " 100 bpm.wav");
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::WavAudioFormat wav;
    if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16)))
        writer->writeFromAudioSampleBuffer (buffer, 0, audio.frames);
    return file;
}

void testEverything (const juce::File& file, float scale)
{
    std::printf ("At %d %%\n", juce::roundToInt (scale * 100.0f));
    juce::Desktop::getInstance().setGlobalScaleFactor (scale);

    double resting = 0.0;
    {
        juce::Component blank;                  // what any window costs
        blank.setBounds (60, 60, Window::width, Window::height);
        blank.addToDesktop (0);
        blank.setVisible (true);
        pump (100);
        resting = load();
    }
    Session s;
    s.setSlices (16);
    int sent = 0;
    bool automatic = false;
    HostTools tools;
    tools.dump = [&] { ++sent; };
    tools.dumpsByItself = [&] { return automatic; };
    tools.setDumpsByItself = [&] (bool on) { automatic = on; };
    Window w (s, tools);
    s.onChange = [&] { w.refresh(); };
    w.setTopLeftPosition (60, 60);
    w.setAlwaysOnTop (true);                    // on a small screen the taskbar would catch some of the clicks
    w.addToDesktop (0);
    w.setVisible (true);
    w.toFront (false);
    pump (100);
    Mouse m (w);
    auto& board = dynamic_cast<Board&> (m.find ("board"));
    auto& closeUp = dynamic_cast<CloseUp&> (m.find ("closeUp"));
    using Grip = CloseUp::Grip;
    const int shift = juce::ModifierKeys::shiftModifier, alt = juce::ModifierKeys::altModifier;

    check (m.find ("dropZone").isVisible() && ! board.isVisible() && ! closeUp.isVisible() && ! m.find ("send").isEnabled(), "an empty window asks for a loop and nothing else");
    w.filesDropped ({ file.getFullPathName() }, 100, 100);
    for (int i = 0; i < 300 && s.isLoading(); ++i)
        pump (10);
    check (s.loop() != nullptr && board.isVisible() && closeUp.isVisible() && ! m.find ("dropZone").isVisible() && s.loop()->slices.size() == 16, "a dropped loop lies there in 16 slices");
    if (s.loop() == nullptr)
        return;

    auto strip = [&] (int i, float part = 0.5f, float y = 0.6f)
    {
        const auto x = board.stripOf (i);
        return board.getPosition().toFloat() + juce::Point<float> (x.getStart() + part * x.getLength(), y * (float) board.getHeight());
    };
    auto cut = [&] (int i) { return board.getPosition().toFloat() + juce::Point<float> (0.5f * (board.stripOf (i - 1).getEnd() + board.stripOf (i).getStart()), 0.6f * (float) board.getHeight()); };
    auto starts = [&] (int i) { return s.loop()->slices[(size_t) i].start; };
    auto count = [&] { return (int) s.loop()->slices.size(); };
    auto grip = [&] (Grip g) { const auto p = closeUp.placeOf (g); return p ? *p + closeUp.getPosition().toFloat() : juce::Point<float> (-100.0f, -100.0f); };
    auto plays = [&] { float l[256] = {}, r[256] = {}; s.instrument.render (l, r, 256); for (int i = 0; i < Instrument::slots; ++i) if (s.instrument.playing (i).key != Instrument::none) return s.instrument.playing (i).key; return -1; };
    auto silence = [&] { float l[4096] = {}, r[4096] = {}; for (int i = 0; i < 200; ++i) s.instrument.render (l, r, 4096); return plays() == -1; };
    using List = std::vector<int>;

    // The board.
    m.move (strip (4));
    m.down (strip (4));
    const bool heard = plays() == firstSliceKey + 4;
    m.up (strip (4));
    check (heard && silence() && w.selected().slices == List { 4 } && w.selected().focus == 4, "a click on a slice plays it as long as you hold it, and selects it");
    m.click (strip (7), shift);
    m.click (strip (2), shift);
    const bool three = w.selected().slices == List { 2, 4, 7 };
    m.click (strip (4), shift);
    check (three && w.selected().slices == List { 2, 7 }, "Shift-click selects several, and leaves one out again");
    silence();

    const int before = starts (5);
    m.drag (cut (5), cut (5).translated (19.0f, 0.0f), alt);
    const int perPixel = s.loop()->length / (board.getWidth() - 12);
    check (std::abs (starts (5) - before - 19 * perPixel) < 3 * perPixel && silence(), "a cut follows the mouse (%d frames for 19 pixels)", starts (5) - before);
    m.click (m.in ("undo", 0.5f, 0.5f));
    const bool undone = starts (5) == before;
    m.click (m.in ("redo", 0.5f, 0.5f));
    check (undone && starts (5) != before, "Undo takes the whole drag back, and Redo brings it again");
    m.drag (cut (5), board.getPosition().toFloat() + juce::Point<float> (6.0f + (float) (before + 3 * perPixel) / (float) s.loop()->length * (float) (board.getWidth() - 12), 60.0f));
    check (std::abs (starts (5) - before) < 100, "without Alt it jumps to the hit nearby (%d frames from where it was)", starts (5) - before);

    m.click (strip (3, 0.5f), 0, 2);
    const bool added = count() == 17 && w.selected().slices == List { 4 };
    m.click (cut (4), 0, 2);
    check (added && count() == 16 && w.selected().slices == List { 3 }, "a double-click cuts a slice in two, and one on a cut joins them");
    m.click (strip (8, 0.4f), 0, 3);
    check (count() == 17, "a third quick click changes nothing more");
    m.click (m.in ("undo", 0.5f, 0.5f));
    check (count() == 16, "that is undone in one step");

    // Handles.
    m.click (strip (6));
    silence();
    const float wide = closeUp.middle().getWidth();
    m.drag (grip (Grip::attack), grip (Grip::attack).translated (0.2f * wide, 5.0f));
    const float attack = s.shapeOf (6).attack;
    m.drag (grip (Grip::decay), grip (Grip::attack).translated (0.4f * wide, 20.0f));
    const float decay = s.shapeOf (6).decay;
    auto* slider = dynamic_cast<juce::Slider*> (&m.find ("Attack"));
    check (std::abs (attack - 0.125f) < 0.02f && std::abs (decay - 0.25f) < 0.03f && silence() && std::abs (slider->getValue() - attack * 1000.0f) <= 0.5,
           "attack and decay are dragged on the slice (%.0f and %.0f ms), and the sliders move along", attack * 1000.0f, decay * 1000.0f);
    m.drag (grip (Grip::attackCurve), grip (Grip::attackCurve).translated (0.0f, -30.0f));
    m.drag (grip (Grip::decayCurve), grip (Grip::decayCurve).translated (0.0f, -60.0f));
    check (s.shapeOf (6).attackCurve > 0.1f && s.shapeOf (6).decayCurve < 0.3f, "their lines bend (%.2f and %.2f)", s.shapeOf (6).attackCurve, s.shapeOf (6).decayCurve);

    // A quarter along the decay, away from its dot.
    const Shape shape = s.shapeOf (6);
    const auto top = grip (Grip::attack);
    const auto box = closeUp.middle().reduced (10.0f, 16.0f) + closeUp.getPosition().toFloat();
    const juce::Point<float> online (top.x + 0.25f * (grip (Grip::decay).x - top.x), box.getBottom() - box.getHeight() * (float) shape.gainAt (shape.attack + 0.25 * shape.decay));
    m.drag (online, online.translated (0.0f, 40.0f));
    const float gain = (float) s.shapeOf (6).gainAt (shape.attack + 0.25 * shape.decay);
    check (std::abs ((float) shape.gainAt (shape.attack + 0.25 * shape.decay) - gain - 40.0f / box.getHeight()) < 0.03f && silence(), "anywhere on the line, and it stays under the mouse");

    m.click (grip (Grip::attackCurve), 0, 2);
    m.click (grip (Grip::decayCurve), 0, 2);
    const bool straight = std::abs (s.shapeOf (6).attackCurve - Shape().attackCurve) < 0.001f && std::abs (s.shapeOf (6).decayCurve - Shape().decayCurve) < 0.001f;
    m.click (grip (Grip::attack), 0, 2);
    m.click (grip (Grip::decay), 0, 2);
    check (straight && s.shapeOf (6) == Shape(), "a double-click on each brings the standard back");

    m.click (strip (9), shift);
    m.drag (grip (Grip::attack), grip (Grip::attack).translated (80.0f, 0.0f));
    check (s.shapeOf (6).attack > 0.05f && s.shapeOf (6) == s.shapeOf (9) && s.shapeOf (7) == Shape(), "one move shapes both selected slices");
    m.click (m.in ("undo", 0.5f, 0.5f));
    check (s.shapeOf (6) == Shape() && s.shapeOf (9) == Shape(), "and one Undo both back");

    m.click (strip (6));
    silence();
    m.move (m.in ("closeUp", 0.5f, 0.75f));
    m.down (m.in ("closeUp", 0.5f, 0.75f));
    const bool same = plays() == firstSliceKey + 6;
    m.up (m.in ("closeUp", 0.5f, 0.75f));
    silence();
    m.click (m.in ("closeUp", 0.95f, 0.5f));
    const bool next = w.selected().focus == 7;
    m.click (m.in ("closeUp", 0.05f, 0.5f));
    check (same && next && w.selected().focus == 6, "the close-up plays its slice, and its neighbours are a click away");
    m.click (m.in ("closeUp", 0.45f, 0.75f), 0, 2);
    check (count() == 17 && w.selected().focus == 7 && starts (7) > starts (6) + 1000, "a double-click cuts there too");
    m.click (m.in ("undo", 0.5f, 0.5f));
    silence();

    // Numbers.
    m.click (strip (1));
    auto number = [&] (const char* id, auto value, double standard)
    {
        auto& sl = dynamic_cast<juce::Slider&> (m.find (id));
        const double start = value();
        m.drag (m.in (id, 0.3f, 0.75f), m.in (id, 0.45f, 0.75f));
        const double dragged = value();
        const auto spot = m.in (id, 0.8f, 0.3f);

        // Typing.
        m.click (spot);
        pump (20);
        juce::Label* label = nullptr;
        for (auto* c : sl.getChildren())
            label = dynamic_cast<juce::Label*> (c);
        auto* editor = label != nullptr ? label->getCurrentTextEditor() : nullptr;
        const bool open = editor != nullptr;
        const double wanted = juce::roundToInt (sl.proportionOfLengthToValue (0.7));
        if (open)
        {
            editor->setText (juce::String (wanted), false);
            label->hideEditor (false);
        }
        const double typed = value();
        juce::Thread::sleep (30);

        m.click (spot, 0, 2);
        pump (30);
        const double reset = value();
        check (std::abs (dragged - start) > 0.5 && open && std::abs (typed - wanted) < 0.51 && std::abs (reset - standard) < 0.51 && label->getCurrentTextEditor() == nullptr,
               "%s: dragged from %g to %g, typed %g, and back to %g with a double-click", id, start, dragged, typed, reset);
    };
    number ("Attack", [&] { return s.shapeOf (1).attack * 1000.0; }, 0.0);
    number ("Decay", [&] { return s.shapeOf (1).decay * 1000.0; }, 0.0);
    s.setAttack (1, 0.1f);
    s.setDecay (1, 0.2f);
    number ("attackCurve", [&] { return s.shapeOf (1).attackCurve * 100.0; }, 0.0);
    number ("decayCurve", [&] { return s.shapeOf (1).decayCurve * 100.0; }, 50.0);
    number ("Punch", [&] { return s.instrument.getPunch() * 100.0; }, 100.0);
    number ("bpm", [&] { return s.loop()->bpm; }, s.detectedBpm());

    // Tails.
    m.click (m.in ("tails", 0.85f, 0.7f));
    const bool strong = s.instrument.getTails() == Tails::strong;
    m.click (m.in ("tails", 0.5f, 0.7f));
    const bool medium = s.instrument.getTails() == Tails::medium;
    m.click (m.in ("tails", 0.15f, 0.7f));
    check (strong && medium && s.instrument.getTails() == Tails::soft, "strong, medium and soft tails");

    // Buttons.
    const double bpm = s.loop()->bpm;
    m.click (m.in ("half", 0.5f, 0.5f));
    const bool halved = std::abs (s.loop()->bpm - bpm / 2.0) < 0.01;
    m.click (m.in ("twice", 0.5f, 0.5f));
    check (halved && std::abs (s.loop()->bpm - bpm) < 0.01, "half and double tempo");
    m.click (m.in ("reverse", 0.5f, 0.5f));
    check (s.shapeOf (w.selected().focus).reverse, "Reverse");
    m.click (m.in ("all", 0.5f, 0.5f));
    m.drag (grip (Grip::attack), grip (Grip::attack).translated (60.0f, 0.0f));
    bool every = w.selected().all;
    for (int i = 0; i < count(); ++i)
        every = every && s.shapeOf (i).attack > 0.02f;
    m.click (m.in ("all", 0.5f, 0.5f));
    check (every && ! w.selected().all, "All works on every slice");
    m.click (m.in ("send", 0.5f, 0.5f));
    m.click (m.in ("auto", 0.5f, 0.5f));
    check (sent == 1 && automatic, "Send to Piano roll, and Auto");

    // How many slices: every number is there, and the end of the slider is as far as the loop has hits.
    s.setSlices (16);
    auto& many = dynamic_cast<juce::Slider&> (m.find ("slices"));
    const auto from = m.in ("slices", 0.5f, 0.8f);
    m.drag (from, from.translated (-600.0f, 0.0f));
    const int fewest = count();
    m.drag (from, from.translated (600.0f, 0.0f));
    const int most = count();
    check (fewest == fewestSlices && most == juce::jmin (mostAskedFor, s.loop()->most) && ! s.hasOwnCuts() && w.selected().focus < count() && juce::roundToInt (many.getValue()) == count(),
           "Slices goes from %d to %d and cuts anew", fewest, most);
    pump (400);
    s.setSlices (16);
    pump (30);
    s.setSlices (mostAskedFor);
    const bool parting = board.isParting();
    m.click (strip (20));                       // doesn't wait for them
    const bool found = w.selected().slices == List { 20 };
    pump (400);
    check (parting && found && ! board.isParting(), "the strips part when a loop is cut, never in the way of a click, and come to rest");
    s.setSlices (16);

    // Keys.
    silence();
    const auto c5 = m.in ("keys", 0.12f, 0.9f), d5 = m.in ("keys", 0.18f, 0.9f);
    m.move (c5);
    m.down (c5);
    const int first = plays();
    m.down (d5);
    plays();
    const bool glided = w.selected().focus == 2;
    m.up (d5);
    check (first == 60 && glided && silence(), "the keys play, also when you slide over them");
    m.click (c5, shift);
    check (w.selected().slices == List { 0, 2 }, "Shift works there as well");
    silence();                                  // the last note rings out for a moment
    const auto whole = m.in ("keys", 0.03f, 0.5f);
    m.move (whole);
    m.down (whole);
    const int lowest = plays();
    m.up (whole);
    check (lowest == wholeLoopKey && w.selected().slices == List { 0, 2 }, "the key for the whole loop leaves the selection alone");
    silence();

    // The line at the bottom.
    juce::StringArray texts;
    bool explained = true;
    for (const char* id : { "load", "bpm", "half", "twice", "slices", "undo", "redo", "auto", "send", "board", "closeUp", "all", "Attack", "attackCurve", "Decay", "decayCurve", "reverse", "Punch", "tails", "keys" })
    {
        m.move (m.in (id, 0.52f, 0.7f));
        explained = explained && w.explanation().isNotEmpty();
        texts.addIfNotAlreadyThere (w.explanation());
        const float width = juce::GlyphArrangement::getStringWidth (dynamic_cast<Look&> (w.getLookAndFeel()).font (14.0f), w.explanation());
        if (width > 800.0f)
            check (false, "the text for %s fits (%.0f)", id, width);
    }
    m.move (cut (3));
    texts.addIfNotAlreadyThere (w.explanation());
    check (explained && texts.size() == 20, "the line at the bottom explains whatever the mouse is on (%d texts)", texts.size());

    // Left alone. An empty window and the test's own waiting cost something as well.
    pump (300);
    const double busy = load() - resting;
   #ifndef _WIN32                              // where clock() is no CPU time
    check (busy < 1.0, "it rests when nothing happens (%.2f %% of one core, and %.2f %% for an empty window)", busy, resting);
   #endif
    juce::ignoreUnused (busy);
}

} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::File file = loopFile();

    // The real mouse stays off the window.
    juce::Desktop::setMousePosition ({ 2, 2 });
    pump (200);
    for (const float scale : { 1.0f, 1.25f, 1.5f, 2.0f })
        if (argc < 2 || juce::approximatelyEqual ((float) std::atof (argv[1]), scale))
            testEverything (file, scale);
    file.deleteFile();
    std::printf ("%d failed\n", failures);
    return failures;
}
