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
        a.setSection (0.5);
        a.setPunch (0.25f);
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
        check (opened && same (*a.loop(), *b.loop()) && juce::exactlyEqual (b.instrument.getPunch(), 0.25f) && b.name() == a.name(),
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
void testShapes()
{
    std::puts ("Working on slices");

    Session s;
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

    s.setSection (4.0);
    const bool fewer = s.loop()->slices.size() == 4;
    s.setSection (1.0);
    check (fewer && s.shapeOf (3).decay > 0.0f && s.shapeOf (4).reverse, "still there after a look at longer sections");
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
    const juce::ScopedJuceInitialiser_GUI juceInit;
    folder.createDirectory();
    testFormats();
    testProjects();
    testShapes();
    testLoading();
    folder.deleteRecursively();
    std::printf ("%d failed\n", failures);
    return failures;
}
