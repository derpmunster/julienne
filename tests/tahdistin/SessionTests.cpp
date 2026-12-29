/*
  ==============================================================================
    Tahdistin - SessionTests.cpp

    What the window and the host ask for, without either: loading, recording,
    cutting with undo, choosing the count, writing the WAV, and opening a project
    as it was saved.
  ==============================================================================
*/
#include "../../tahdistin/Session.h"

#include "../Check.h"
#include "../guitar/MadeUp.h"

using namespace julienne;
using namespace julienne::tests;
using namespace julienne::tahdistin;

namespace
{

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

bool settle (tahdistin::Session& s)
{
    for (int i = 0; i < 3000; ++i)
    {
        pump (5);
        if (! s.isWorking() && ! s.isRecording())
        {
            pump (20);
            return true;
        }
    }
    return false;
}

juce::File folder()
{
    static const juce::File f = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tahdistin tests " + juce::String (juce::Time::currentTimeMillis()));
    f.createDirectory();
    return f;
}

juce::File write (const AudioData& a, const juce::String& name, int channels)
{
    const juce::File file = folder().getChildFile (name);
    juce::AudioBuffer<float> b (channels, a.frames);
    for (int c = 0; c < channels; ++c)
        for (int n = 0; n < a.frames; ++n)
            b.setSample (c, n, a.at (c, n));
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (a.sampleRate).withNumChannels (channels).withBitsPerSample (24));
    writer->writeFromAudioSampleBuffer (b, 0, a.frames);
    return file;
}

juce::AudioBuffer<float> read (const juce::File& file, double& rate)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    juce::AudioBuffer<float> b;
    if (reader != nullptr)
    {
        rate = reader->sampleRate;
        b.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&b, 0, b.getNumSamples(), 0, true, true);
    }
    return b;
}

bool same (const AudioData* a, const AudioData* b)
{
    return a != nullptr && b != nullptr && a->frames == b->frames && a->pcm16 == b->pcm16 && a->pcmFloat == b->pcmFloat;
}

int seconds (const tahdistin::Session& s, double t) { return (int) (t * s.source()->audio->sampleRate); }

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
    const juce::File wav = write (made.audio, juce::String::fromUTF8 ("s\xc3\xa4ro.wav"), 2);

    std::puts ("Loading");
    tahdistin::Session s;
    int edits = 0;
    s.onEdit = [&] { ++edits; };
    s.setSongBpm (110.0);
    s.load (wav);
    check (s.isLoading() && settle (s) && s.source() != nullptr && s.outcome() != nullptr, "loads in the background");
    if (s.outcome() == nullptr)
        return 1;
    check (s.source()->audio->channels == 1, "the same sound on both sides is kept once");
    check (s.outcome()->sure && std::abs (s.outcome()->correction.bpm - 110.0) < 0.01 && edits > 0, "knows the beat");
    s.load (folder().getChildFile ("nothing.wav"));
    check (settle (s) && s.problem().isNotEmpty() && s.source() != nullptr, "a file that can't be read leaves the take alone");

    std::puts ("Cutting");
    const auto full = s.outcome();
    const int length = s.cuts().length();
    s.remove ({ length - seconds (s, 5.0), length });
    check (s.cuts().length() == length - seconds (s, 5.0) && ! s.isShown(), "the tail goes at once");
    settle (s);
    check (s.isShown() && s.outcome()->sure && std::abs (s.outcome()->sound->line - full->sound->line) < 0.02, "the count stays");
    const int bar = seconds (s, 4 * 60.0 / 110.0);
    s.silence ({ bar, bar + 1000 });
    s.fadeOut ({ 3 * bar, 4 * bar });
    s.remove ({ 5 * bar, 5 * bar + bar / 3 });
    settle (s);
    check (s.outcome()->sure && std::abs (s.outcome()->correction.bpm - 110.0) < 0.5, "a cut that makes the beat stumble: still 110 (%.2f)", s.outcome()->correction.bpm);
    for (int i = 0; i < 4; ++i)
        s.undo();
    check (s.cuts().length() == length, "undone");
    settle (s);
    check (same (s.outcome()->sound->paced.get(), full->sound->paced.get()), "and it sounds as before");
    for (int i = 0; i < 4; ++i)
        s.redo();
    check (! s.canRedo() && s.cuts().length() == length - seconds (s, 5.0) - bar / 3, "and redone");
    settle (s);
    s.remove ({ 0, s.cuts().length() });
    settle (s);
    check (s.source() == nullptr && s.outcome() == nullptr && s.heard() == nullptr, "all of it deleted");
    s.undo();
    settle (s);
    check (s.source() != nullptr && s.outcome() != nullptr, "and back");
    while (s.canUndo())
        s.undo();
    settle (s);

    std::puts ("Places");
    double off = 0.0;
    for (int f = seconds (s, 1.0); f < length - seconds (s, 1.0); f += 3001)
        off = std::max (off, std::abs (s.toTake (s.toHeard (f)) - f) / 44100.0);
    check (off < 0.001, "what is heard and what was recorded belong together (%.5f s)", off);
    const auto phrase = s.stretchAt (length / 2);
    check (phrase.any() && phrase.from < length / 2 && phrase.to > length / 2, "a double-click takes what plays there");

    std::puts ("Beat");
    const double line = s.outcome()->sound->line;
    s.moveBar (1);
    settle (s);
    check (std::abs (std::remainder (s.outcome()->sound->line - line - 60.0 / 110.0, 4 * 60.0 / 110.0)) < 0.02, "the bar moves by a beat");
    s.setBeatsInBar (3);
    settle (s);
    check (juce::roundToInt (s.outcome()->correction.beatsInBar) == 3, "in three");
    s.setSongBpm (113.0);
    s.useSongBpm();
    settle (s);
    check (std::abs (s.outcome()->correction.bpm - 113.0) < 1.0e-6, "fitted to the song");
    s.chooseReading (1);
    settle (s);
    check (s.outcome()->reading == 1 && s.outcome()->sure, "another suggestion counts as a yes");
    s.setBpm (55.0);
    settle (s);
    check (s.outcome()->sure && std::abs (s.outcome()->correction.bpm - 55.0) < 1.0, "a tempo typed by hand (%.2f)", s.outcome()->correction.bpm);
    while (s.canUndo())
        s.undo();
    s.setSongBpm (110.0);
    settle (s);

    std::puts ("Settings");
    s.set (settingTiming, 0.4f);
    s.set (settingNoise, 0.5f);
    settle (s);
    const auto paced = s.heard();
    s.set (settingOn, 0.0f);
    check (s.heard() == s.outcome()->sound->clean.get() && s.heard() != paced, "off: cleaned, but as it was played, at once");
    s.set (settingOn, 1.0f);
    s.setCompare (true);
    check (s.heard() == s.outcome()->sound->recorded.get(), "compared with the recording");
    s.setCompare (false);
    s.learnNoise ({ 0, 4000 });
    check (s.knowsNoise(), "noise shown by hand");
    settle (s);

    std::puts ("Project");
    s.remove ({ length - seconds (s, 3.0), length });
    s.setStartBar (5);
    settle (s);
    juce::MemoryBlock saved;
    s.save (saved);
    {
        tahdistin::Session other;
        other.setSongBpm (90.0);                        // the project's tempo may come later
        check (other.restore (saved.getData(), saved.getSize()), "opens (%.1f MB)", (double) saved.getSize() / 1.0e6);
        other.waitUntilReady();
        pump (30);
        check (same (other.heard(), s.heard()) && other.startBar() == 5 && other.source()->name == s.source()->name, "and sounds the same to the last bit");
        check (std::abs (other.get (settingTiming) - 0.4f) < 1.0e-6f && other.knowsNoise() && ! other.canUndo(), "with its settings");
        juce::MemoryBlock broken (saved);
        broken[(size_t) saved.getSize() / 2] ^= 0x10;
        check (! other.restore (broken.getData(), broken.getSize()) && other.source() != nullptr, "a damaged project changes nothing");
        check (! other.restore ("x", 1), "nor does rubbish");
        tahdistin::Session empty;
        juce::MemoryBlock none;
        empty.save (none);
        check (other.restore (none.getData(), none.getSize()) && other.source() == nullptr, "an empty one opens empty");
        settle (other);
    }
    {
        s.set (settingTiming, 0.9f);                    // saved while the workshop is busy
        s.remove ({ 0, seconds (s, 2.0) });
        juce::MemoryBlock early;
        s.save (early);
        tahdistin::Session other;
        other.restore (early.getData(), early.getSize());
        other.waitUntilReady();
        settle (s);
        pump (30);
        check (same (other.heard(), s.heard()), "also when it was saved in the middle of the work");
    }

    std::puts ("Ends");
    {
        // The same take after two seconds of waiting, and with three more at the end. Not quite silent, as in any room.
        AudioData a;
        a.sampleRate = 44100.0;
        a.channels = 1;
        Gauss random (3u);
        const int before = 2 * 44100;
        a.frames = before + made.audio.frames + 3 * 44100;
        for (int i = 0; i < a.frames; ++i)
            a.pcmFloat.push_back ((i >= before && i < before + made.audio.frames ? made.audio.at (0, i - before) : 0.0f) + (float) (0.0008 * random()));
        const juce::File longer = write (a, "longer.wav", 1);
        tahdistin::Session t;
        t.setSongBpm (110.0);
        t.load (longer);
        settle (t);
        check (t.cuts().length() == a.frames, "nothing is cut off by itself");
        t.setStartBar (3);
        const double beats = t.outcome()->sound->line;
        const int firstStrum = before + (int) (made.strums.front().seconds * 44100.0);
        check (t.trimEnds() && settle (t), "only when asked to");
        const tahdistin::Piece first = t.cuts().all().front(), last = t.cuts().all().back();
        check (first.from < firstStrum && first.from > firstStrum - 6000 && last.to > before + (int) (made.beats.back() * 44100.0) && last.to < a.frames - 44100,
               "keeps %.2f to %.2f s of %.2f", first.from / 44100.0, last.to / 44100.0, a.frames / 44100.0);
        check (t.outcome()->sure && std::abs (t.outcome()->correction.bpm - 110.0) < 0.01 && t.startBar() == 3
                   && std::abs (std::remainder (t.outcome()->sound->line - beats + first.from / 44100.0, 4 * 60.0 / 110.0)) < 0.02, "the count and the place in the song stay");
        check (t.knowsNoise() && ! t.trimEnds(), "it remembers the noise, and a second time there is nothing left");
        t.undo();
        check (t.cuts().length() == a.frames && ! t.knowsNoise(), "one step to undo");
        settle (t);
    }

    std::puts ("WAV");
    const juce::File out = s.writeWav (folder());
    double rate = 0.0;
    const auto got = read (out, rate);
    const AudioData* heard = s.heard();
    const int from = (int) std::lround (s.outcome()->sound->line * 44100.0);
    float most = 0.0f;
    for (int n = 500; n < got.getNumSamples(); ++n)
        most = std::max (most, std::abs (got.getSample (0, n) - heard->at (0, from + n)));
    check (got.getNumSamples() > 44100 && juce::approximatelyEqual (rate, 44100.0) && most < 1.0e-6f, "is what is heard, from a bar line on");
    check (out.getFileName().containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ().") && out.getFileName().startsWith ("saro"), "with a name of plain letters: %s", out.getFileName().toRawUTF8());
    check (s.writeWav (folder()) != out, "and never writes over another one");

    std::puts ("Recording");
    {
        tahdistin::Session r;
        r.setSongBpm (110.0);
        r.record (false);
        r.record (true);                                // now, not with the song
        SongTime time { true, 0.0, 110.0 };
        std::vector<float> in (1024), o (1024);
        auto feed = [&] (double start, double length2, bool playing)
        {
            time.playing = playing;
            for (int at = (int) (start * 44100.0), end = at + (int) (length2 * 44100.0); at < end; at += 512)
            {
                for (int i = 0; i < 512; ++i)
                    in[2 * (size_t) i] = in[2 * (size_t) i + 1] = made.audio.at (0, at + i);
                r.player.process (in.data(), o.data(), 512, time);
                if (playing)
                    time.beat += 512 / 44100.0 * 110.0 / 60.0;
                if ((at / 512) % 40 == 0)
                    pump (45);
            }
        };
        feed (0.0, 0.2, false);
        r.stopRecording();
        settle (r);
        check (r.source() == nullptr, "a slip of the finger is no take");

        // With the song: the take begins with beat 1 of the third bar.
        r.record (false);
        feed (0.0, 0.1, false);
        time.beat = 8.0;
        const double firstBeat = made.beats[(size_t) made.firstBar];
        feed (firstBeat, 16.0, true);
        feed (0.0, 0.1, false);
        pump (60);
        check (! r.isRecording() && settle (r) && r.source() != nullptr && std::abs (r.source()->recordedAt - 8.0) < 1.0e-9, "ends with the song");
        if (r.source() != nullptr)
        {
            check (r.outcome()->sure && r.startBar() == 3, "and lies in the bar it was played in (bar %d)", r.startBar());
            const auto lastStrum = [&] { return r.player.startBeat.load() + (r.outcome()->strums.back() - r.outcome()->sound->line) * 110.0 / 60.0; };
            const double was = lastStrum();
            r.remove ({ 0, (int) (4.8 * 60.0 / 110.0 * 44100.0) });
            settle (r);
            check (r.startBar() == 4 && std::abs (lastStrum() - was) < 0.02, "without its first bar the rest stays in its place (bar %d, %.3f beats off)", r.startBar(), lastStrum() - was);
            r.undo();
            settle (r);
            check (std::abs (r.source()->audio->at (0, 30000) - made.audio.at (0, (int) (firstBeat * 44100.0) + 30000)) < 1.0e-5f, "every sample where it was");
        }
    }

    folder().deleteRecursively();
    std::printf ("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
