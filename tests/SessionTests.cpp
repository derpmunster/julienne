/*
  ==============================================================================
    Julienne - SessionTests.cpp

    Files in and out: every format and depth, tempo data in the file, projects
    that open exactly as they were saved, and files that aren't what they claim.
  ==============================================================================
*/
#include "Check.h"
#include "TestSounds.h"
#include "Session.h"

#include <chrono>

using namespace julienne;
using namespace julienne::tests;

namespace
{

const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("julienne-tests-" + juce::String (juce::Time::getHighResolutionTicks()));

AudioData beat (int bars, double bpm, double rate, int channels)
{
    std::vector<Part> parts;
    for (int i = 0; i < bars * 8; ++i)
        parts.push_back ({ i * 30.0 / bpm, "KhShKKSh"[i % 8] });
    return mix (parts, bars * 240.0 / bpm, rate, channels, false);
}

juce::File write (const juce::String& name, const AudioData& audio, int bits, std::unordered_map<juce::String, juce::String> metadata = {}, float gain = 1.0f)
{
    juce::AudioBuffer<float> buffer (audio.channels, audio.frames);
    for (int c = 0; c < audio.channels; ++c)
        for (int i = 0; i < audio.frames; ++i)
            buffer.setSample (c, i, audio.at (c, i) * gain);

    const juce::File file = folder.getChildFile (name);
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    auto writer = formats.findFormatForFileExtension (file.getFileExtension())->createWriterFor (stream, juce::AudioFormatWriterOptions()
        .withSampleRate (audio.sampleRate).withNumChannels (audio.channels).withBitsPerSample (bits).withMetadataValues (metadata)
        .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint : juce::AudioFormatWriterOptions::SampleFormat::automatic));
    if (writer != nullptr)
        writer->writeFromAudioSampleBuffer (buffer, 0, audio.frames);
    return file;
}

bool same (const Loop& a, const Loop& b)
{
    const AudioData &x = a.sample->audio, &y = b.sample->audio;
    if (x.pcm16 != y.pcm16 || x.pcmFloat != y.pcmFloat || ! juce::exactlyEqual (x.sampleRate, y.sampleRate) || a.slices.size() != b.slices.size())
        return false;
    for (size_t i = 0; i < a.slices.size(); ++i)
        if (a.slices[i].start != b.slices[i].start || ! juce::exactlyEqual (a.slices[i].beat, b.slices[i].beat))
            return false;
    for (size_t i = 0; i < a.slices.size(); ++i)
        if (a.slices[i].shape != b.slices[i].shape || (a.slices[i].reversed == nullptr) != (b.slices[i].reversed == nullptr) || a.slices[i].shape.reverse != (a.slices[i].reversed != nullptr))
            return false;
    return juce::exactlyEqual (a.bpm, b.bpm) && a.length == b.length;
}

/** Runs the message loop until the session has finished loading. */
bool wait (Session& s)
{
    for (int i = 0; i < 500 && s.isLoading(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return ! s.isLoading();
}

/** ... until every reversed slice is ready. */
bool settle (Session& s)
{
    auto ready = [&]
    {
        const auto l = s.loop();
        return l != nullptr && std::all_of (l->slices.begin(), l->slices.end(), [] (const Slice& x) { return x.shape.reverse == (x.reversed != nullptr); });
    };
    for (int i = 0; i < 500 && ! ready(); ++i)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return ready();
}

//==============================================================================
void testFormats()
{
    std::puts ("Files");

    struct Kind { const char* name; double rate; int channels, bits; };
    for (const Kind& k : { Kind { "a.wav", 44100, 2, 16 }, { "b.wav", 48000, 1, 24 }, { "c.wav", 96000, 2, 32 }, { "d.aiff", 44100, 2, 24 }, { "e.flac", 44100, 2, 16 }, { "f.ogg", 44100, 2, 16 }, { "g.wav", 22050, 1, 8 } })
    {
        const AudioData audio = beat (2, 120.0, k.rate, k.channels);
        const LoopFile f = LoopFile::fromDisk (write (k.name, audio, k.bits, {}, 0.5f), 120.0);
        double worst = 0.0;
        if (f.sample != nullptr)
            for (int i = 0; i < audio.frames; ++i)
                worst = std::max (worst, (double) std::abs (0.5f * audio.at (0, i) - f.sample->audio.at (0, i)));
        const double limit = juce::String (k.name).endsWith ("ogg") ? 0.35 : k.bits == 8 ? 0.02 : k.bits == 16 ? 1.0e-4 : 1.0e-6;
        check (f.sample != nullptr && worst < limit && std::abs (f.tempo.bpm - 120.0) < 0.01 && f.sample->audio.is16Bit() == (k.bits <= 16),
               "%s, %g kHz, %d bit: read, at most %.7f off, %g BPM, kept as %s", k.name, k.rate / 1000.0, k.bits, worst, f.tempo.bpm, f.sample != nullptr && f.sample->audio.is16Bit() ? "16 bit" : "float");
    }

    const AudioData audio = beat (2, 100.0, 44100.0, 2);
    const auto acid = [&] (const char* oneShot) { return write ("x 90bpm.wav", audio, 16, { { juce::WavAudioFormat::acidTempo, "100" }, { juce::WavAudioFormat::acidBeats, "8" }, { juce::WavAudioFormat::acidOneShot, oneShot }, { juce::WavAudioFormat::acidizerFlag, "1" } }); };
    check (std::abs (LoopFile::fromDisk (acid ("0"), 120.0).tempo.bpm - 100.0) < 0.01, "ACID data in the file beats the name");
    check (LoopFile::fromDisk (acid ("1"), 120.0).tempo.from == TempoGuess::From::Name, "unless it says that the file is a one-shot");

    folder.getChildFile ("fake.wav").replaceWithText ("RIFF this is no sound at all");
    folder.getChildFile ("empty.wav").create();
    check (LoopFile::fromDisk (folder.getChildFile ("fake.wav"), 120.0).error.isNotEmpty() && LoopFile::fromDisk (folder.getChildFile ("empty.wav"), 120.0).error.isNotEmpty()
               && LoopFile::fromDisk (folder.getChildFile ("missing.wav"), 120.0).error.isNotEmpty(), "broken, empty and missing files are turned down with a reason");
    AudioData song;
    song.sampleRate = 8000.0;
    song.frames = 8000 * 61;
    song.pcm16.resize ((size_t) song.frames);
    check (LoopFile::fromDisk (write ("song.wav", song, 16), 120.0).error.contains ("longer"), "so is a whole song");
}

//==============================================================================
void testProjects()
{
    std::puts ("Projects");

    int index = 0;
    for (int bits : { 16, 24, 32 })
    {
        ++index;
        // 32 bit goes 6 dB beyond full scale, which FLAC can't hold.
        const juce::File file = write ("p" + juce::String (index) + ".wav", beat (2, 97.0, bits == 24 ? 44056.0 : 48000.0, bits == 24 ? 1 : 2), bits, {}, bits == 32 ? 4.0f : 1.0f);
        Session a;
        a.load (file);
        const bool loaded = wait (a) && a.loop() != nullptr;
        if (! loaded)
        {
            check (false, "%d bit: loads", bits);
            continue;
        }
        a.setSlices (13);
        a.setPunch (0.25f);
        a.setTails (0.37f);
        a.setPitch (-5);
        a.setAttack (Session::allSlices, 0.02f);
        a.setDecay (1, 0.3f);
        a.setDecayCurve (1, -0.37f);
        a.setAttackCurve (Session::allSlices, 0.8f);
        a.setReverse (2, true);
        a.setBpm (a.loop()->bpm * 2.0);
        settle (a);
        juce::MemoryBlock state;
        a.save (state);
        file.deleteFile();                          // the project must not need it

        Session b;
        const bool opened = b.restore (state.getData(), state.getSize()) && b.loop() != nullptr;
        check (opened && same (*a.loop(), *b.loop()) && juce::exactlyEqual (b.instrument.getPunch(), 0.25f) && juce::exactlyEqual (b.instrument.getTails(), 0.37f) && b.instrument.getPitch() == -5 && b.name() == a.name(),
               "%d bit: a project opens exactly as it was saved, without the file (%d KB)", bits, (int) state.getSize() / 1024);

        juce::MemoryBlock again;
        b.save (again);
        check (again == state, "%d bit: and saving it again gives the same", bits);
    }

    // Damaged projects.
    Session s;
    juce::MemoryBlock good;
    s.load (write ("ok.wav", beat (1, 120.0, 44100.0, 1), 16));
    wait (s);
    s.save (good);
    std::mt19937 r (3);
    int refused = 0;
    for (int i = 0; i < 60; ++i)
    {
        juce::MemoryBlock bad (good);
        if (i % 3 == 0)
            bad.setSize (r() % good.getSize());
        else
            for (int k = 0; k < 20; ++k)
                bad[(i % 3 == 1 ? 8 + r() % 200 : r() % bad.getSize())] = (char) r();
        Session t;
        refused += ! t.restore (bad.getData(), bad.getSize()) && t.problem().isNotEmpty();
        float left[256] = {}, right[256] = {};
        t.instrument.noteOn (wholeLoopKey, {}, false);
        t.instrument.render (left, right, 256);
    }
    check (refused == 60, "%d of 60 damaged projects are noticed, and none does harm", refused);
}

//==============================================================================
/** From before 0.0.8, when a length was chosen and not a number. */
void testOldProjects()
{
    std::puts ("Older projects");

    // A session is large, and the stack on Windows is small.
    const auto now = std::make_unique<Session>();
    now->load (write ("old.wav", beat (2, 97.0, 44100.0, 1), 16));
    wait (*now);
    juce::MemoryBlock state;
    now->save (state);
    for (const double section : { 1.0, 0.5, 0.0, -1.0 })            // -1: from 0.0.8, which saved a number but not where the cuts are
    {
        auto tree = juce::ValueTree::readFromData (static_cast<const char*> (state.getData()) + 16, state.getSize() - 16);
        tree.removeProperty ("found", nullptr);
        tree.removeProperty ("tailAmount", nullptr);
        tree.removeProperty ("pitch", nullptr);
        tree.setProperty ("tails", 1, nullptr);                         // medium
        if (section >= 0.0)
        {
            tree.removeProperty ("slices", nullptr);
            tree.setProperty ("section", section, nullptr);
        }
        juce::MemoryOutputStream content;
        tree.writeToStream (content);
        juce::uint64 sum = 14695981039346656037u;
        for (size_t i = 0; i < content.getDataSize(); ++i)
            sum = (sum ^ static_cast<const juce::uint8*> (content.getData())[i]) * 1099511628211u;
        juce::MemoryOutputStream old;
        old.write (state.getData(), 8);
        old.writeInt64 ((juce::int64) sum);
        old.write (content.getData(), content.getDataSize());

        const auto b = std::make_unique<Session>();
        const bool opened = b->restore (old.getData(), old.getDataSize()) && b->loop() != nullptr;
        const auto cuts = section >= 0.0 ? oldCuts (*now->loop()->sample, now->recordedFrames(), now->loop()->bpm, section)
                                         : firstCuts (*now->loop()->sample, now->recordedFrames(), now->loop()->bpm, standardSlices);
        bool kept = opened && b->loop()->slices.size() == cuts.size();
        for (size_t i = 0; kept && i < cuts.size(); ++i)
            kept = b->loop()->slices[i].start == cuts[i];
        juce::MemoryBlock again;
        b->save (again);
        const auto c = std::make_unique<Session>();
        kept = kept && juce::exactlyEqual (b->instrument.getTails(), Tails::medium) && b->instrument.getPitch() == 0;
        check (kept && c->restore (again.getData(), again.getSize()) && same (*b->loop(), *c->loop()), "an older project keeps its %d slices and its tails, also when it is saved again", (int) cuts.size());
    }
}

//==============================================================================
void testShapes()
{
    std::puts ("Working on slices");

    Session s;
    s.setSlices (16);
    s.load (write ("shapes.wav", beat (4, 140.0, 44100.0, 2), 16));
    wait (s);
    int edits = 0;
    s.onEdit = [&] { ++edits; };
    s.setDecay (3, 0.25f);
    s.setReverse (4, true);
    s.setAttack (Session::allSlices, 0.01f);
    const auto l = s.loop();
    check (edits == 3 && l->slices[3].shape == Shape { 0.01f, 0.25f, false } && l->slices[4].shape == Shape { 0.01f, 0.0f, true } && l->slices[5].shape == Shape { 0.01f, 0.0f, false },
           "one slice at a time, or all at once without losing what single ones have");

    s.setSlices (4);
    const bool fewer = s.loop()->slices.size() == 4;
    s.setSlices (16);
    check (fewer && s.shapeOf (3).decay > 0.0f && s.shapeOf (4).reverse, "still there after a look at fewer slices");
    s.setBpm (139.0);
    check (s.shapeOf (3).decay > 0.0f && s.shapeOf (4).reverse && ! s.shapeOf (5).reverse, "and after a correction of the BPM");

    const auto start = std::chrono::steady_clock::now();
    s.setReverse (Session::allSlices, true);
    const double held = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    const bool ready = settle (s);
    const double took = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    size_t bytes = s.loop()->sample->bytes();
    for (const auto& r : s.loop()->reversed)
        bytes += r->sample.bytes();
    check (ready && held < 20.0 && took < 1000.0 && bytes < 50000000, "all of four bars reversed after %.0f ms, the window waits %.1f ms, %.1f MB of sound in memory", took, held, (double) bytes / 1.0e6);

    s.setReverse (Session::allSlices, false);
    check (s.loop()->reversed.empty(), "forwards again, that memory is given back");
}

//==============================================================================
void testCuts()
{
    std::puts ("Cuts and undo");

    Session s;
    s.setSlices (16);
    s.load (write ("cuts.wav", beat (4, 140.0, 44100.0, 2), 16));
    wait (s);
    auto starts = [&]
    {
        std::vector<int> out;
        for (const Slice& x : s.loop()->slices)
            out.push_back (x.start);
        return out;
    };
    const auto before = starts();
    const int apart = (int) std::ceil (Session::closestCuts * 44100.0);
    check (! s.canUndo() && before.size() == 16, "a fresh loop has nothing to undo");

    // Moving, in one drag.
    s.setDecay (5, 0.2f);
    s.hold (true);
    for (int i = 1; i <= 40; ++i)
        s.moveCut (5, before[5] + 100 * i, 0);
    s.hold (false);
    check (starts()[5] == before[5] + 4000 && s.loop()->slices[4].end == before[5] + 4000 && s.shapeOf (5).decay > 0.0f, "a cut moves, both slices follow, and the envelope stays with its slice");
    s.undo();
    check (starts() == before && s.shapeOf (5).decay > 0.0f, "the whole drag is one step back");
    s.undo();
    check (s.shapeOf (5) == Shape() && ! s.canUndo(), "and the envelope is another");
    s.redo();
    s.redo();
    check (starts()[5] == before[5] + 4000 && s.shapeOf (5).decay > 0.0f && ! s.canRedo(), "forwards again");

    s.moveCut (5, 0, 0);
    s.moveCut (6, 100000000, 0);
    s.moveCut (0, 5000, 0);
    s.moveCut (16, 5000, 0);
    const auto pushed = starts();
    check (pushed[0] == 0 && pushed[5] == pushed[4] + apart && pushed[6] == pushed[7] - apart, "a cut stops at its neighbours, and the first one stays");

    // Snapping.
    const auto& hits = s.loop()->sample->hits;
    const auto hit = std::find_if (hits.begin(), hits.end(), [&] (const Hit& h) { return h.position > before[9] + 3000 && h.position < before[10] - 3000; });
    if (hit != hits.end())
    {
        s.moveCut (9, hit->position - 300, 500);
        check (starts()[9] == hit->position, "a cut snaps to a hit nearby");
        s.moveCut (9, hit->position - 300, 100);
        check (starts()[9] == hit->position - 300, "but not to one further away");
    }
    else
        check (false, "the test loop has a hit to snap to");

    // Adding and removing.
    s.setSlices (4);
    const auto few = starts();
    s.setReverse (1, true);
    const int added = s.addCut ((few[1] + few[2]) / 2, 0);
    check (added == 2 && s.loop()->slices.size() == 5 && s.shapeOf (1).reverse && s.shapeOf (2).reverse, "a new cut makes two slices that sound as the one did");
    check (s.addCut (few[1] + 10, 0) == -1 && s.addCut (-5, 0) == -1 && s.loop()->slices.size() == 5, "none right beside another");
    settle (s);

    juce::MemoryBlock state;
    s.save (state);
    Session b;
    check (b.restore (state.getData(), state.getSize()) && b.hasOwnCuts() && same (*s.loop(), *b.loop()) && ! b.canUndo(), "own cuts are saved with the project");

    s.removeCut (added);
    s.removeCut (0);
    check (starts() == few, "a removed cut joins its slices again, and the first one can't be removed");
    s.setSlices (4);
    check (! s.hasOwnCuts(), "choosing a number again brings its own cuts back");

    s.setSlices (mostAskedFor);
    while (s.loop()->slices.size() < (size_t) mostSlices)
    {
        int widest = 0;
        for (int i = 0; i < (int) s.loop()->slices.size(); ++i)
            if (const auto& l = s.loop()->slices; l[(size_t) i].end - l[(size_t) i].start > l[(size_t) widest].end - l[(size_t) widest].start)
                widest = i;
        const Slice w = s.loop()->slices[(size_t) widest];
        if (s.addCut ((w.start + w.end) / 2, 0) < 0)
            break;
    }
    check (s.loop()->slices.size() == (size_t) mostSlices && s.addCut (s.loop()->slices[3].end - 1000, 0) == -1, "up to 64 slices");

    // Several at once.
    s.setSlices (16);
    s.hold (true);
    s.setAttack (std::vector<int> { 2, 5, 9 }, 0.03f);
    s.setAttack (std::vector<int> { 2, 5, 9 }, 0.05f);
    s.hold (false);
    check (s.shapeOf (2).attack > 0.04f && s.shapeOf (5).attack > 0.04f && s.shapeOf (9).attack > 0.04f && ! (s.shapeOf (3).attack > 0.0f), "three slices take one move together");
    s.undo();
    check (! (s.shapeOf (2).attack > 0.0f) && ! (s.shapeOf (9).attack > 0.0f), "and one step back together");

    // The rest of what undo covers.
    s.setPunch (0.5f);
    s.setBpm (70.0);
    s.load (write ("other.wav", beat (2, 100.0, 44100.0, 1), 16));
    wait (s);
    const bool other = s.name() == "other.wav" && std::abs (s.loop()->bpm - 100.0) < 0.01;
    s.undo();
    const bool back = s.name() == "cuts.wav" && std::abs (s.loop()->bpm - 70.0) < 0.01;
    s.undo();
    const bool tempo = std::abs (s.loop()->bpm - 140.0) < 0.01 && s.instrument.getPunch() < 0.6f;
    s.undo();
    check (other && back && tempo && s.instrument.getPunch() > 0.9f, "loading, the BPM and Punch can be undone too");
    for (int i = 0; i < 3; ++i)
        s.redo();
    check (s.name() == "other.wav", "and redone");
    s.setTails (Tails::strong);
    s.undo();
    s.setPitch (7);
    s.undo();
    check (s.instrument.getTails() <= 0.0f && s.instrument.getPitch() == 0, "and so can Tails and Pitch");

    // Random changes, all the way back and forth.
    std::mt19937 r (7);
    Session t;
    t.load (write ("many.wav", beat (4, 140.0, 44100.0, 1), 16));
    wait (t);
    juce::MemoryBlock first, last, other1, other2;
    t.save (first);
    for (int i = 0; i < 150; ++i)
    {
        const int n = (int) t.loop()->slices.size(), slice = (int) (r() % (unsigned) n);
        switch (r() % 6)
        {
            case 0: t.moveCut (slice, (int) (r() % (unsigned) t.loop()->length), 400); break;
            case 1: t.addCut ((int) (r() % (unsigned) t.loop()->length), 400); break;
            case 2: t.removeCut (slice); break;
            case 3: t.setDecay (slice, 0.1f + 0.001f * (float) (r() % 500)); break;
            case 4: t.setSlices (fewestSlices + (int) (r() % 31)); break;
            default: t.setBpm (100.0 + (double) (r() % 80)); break;
        }
    }
    t.save (last);
    int steps = 0;
    for (; t.canUndo(); ++steps)
        t.undo();
    t.save (other1);
    while (t.canRedo())
        t.redo();
    t.save (other2);
    check (steps > 80 && other1 == first && other2 == last, "%d random changes undone and redone give exactly the same projects", steps);
}

//==============================================================================
void testLoading()
{
    std::puts ("Loading");

    const juce::File one = write ("one.wav", beat (4, 140.0, 44100.0, 2), 16), two = write ("two.wav", beat (4, 90.0, 44100.0, 2), 24);
    Session s;
    int firsts = 0, loads = 0;
    s.onLoaded = [&] (bool first) { firsts += first; ++loads; };

    const auto start = std::chrono::steady_clock::now();
    s.load (one);
    const double held = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    wait (s);
    const double took = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count();
    check (held < 20.0 && took < 500.0 && s.loop() != nullptr && std::abs (s.loop()->bpm - 140.0) < 0.01, "four bars are ready after %.0f ms (limit 500), and the window waits %.1f ms", took, held);

    for (int i = 0; i < 5; ++i)
    {
        s.load (one);
        s.load (two);
    }
    wait (s);
    check (s.name() == "two.wav" && loads == 2 && firsts == 1, "of ten drops in a row only the last one counts");

    s.load (folder.getChildFile ("fake.wav"));
    wait (s);
    check (s.name() == "two.wav" && s.loop() != nullptr && s.problem().isNotEmpty(), "a file that can't be read leaves the loop alone");

    {
        Session gone;
        gone.load (one);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    check (true, "closing while a file loads is safe");
}

} // namespace

int main()
{
    std::setvbuf (stdout, nullptr, _IONBF, 0);           // a crash shows how far it came
    const juce::ScopedJuceInitialiser_GUI juceInit;
    folder.createDirectory();
    testFormats();
    testProjects();
    testOldProjects();
    testShapes();
    testCuts();
    testLoading();
    folder.deleteRecursively();
    std::printf ("%d failed\n", failures);
    return failures;
}
