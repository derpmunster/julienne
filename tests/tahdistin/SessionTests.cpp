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
#include "PhoneRecording.h"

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
    const auto asLoaded = s.outcome();
    float changed = 0.0f;
    for (int n = 0; n < made.audio.frames; ++n)
        changed = std::max (changed, std::abs (s.heard()->at (0, n + (int) (tahdistin::leadSeconds * 44100.0)) - made.audio.at (0, n)));
    check (changed < 1.0e-6f && ! s.isDetected() && ! s.isQuantized() && ! s.canQuantize() && asLoaded->analysis->readings.empty() && edits > 0, "stays as it came in, and nobody has looked for the beat");
    s.quantize (true);
    check (! s.isQuantized() && ! s.canUndo(), "without a count there is nothing to quantize");
    s.detect();
    settle (s);
    check (s.outcome()->sure && std::abs (s.outcome()->correction.bpm - 110.0) < 0.01 && s.canQuantize(), "Detect knows the beat");
    check (! s.isQuantized() && same (s.heard(), asLoaded->sound->clean.get()), "and moves nothing");
    {
        // The beats of the take as it was played are the player's own, and those of the quantized one are even.
        double furthest = 0.0;
        const Pulse& p = s.pulse();
        for (const double b : made.beats)
            furthest = std::max (furthest, std::abs (p.timeOf (std::round (p.beatAt (b + tahdistin::leadSeconds))) - b - tahdistin::leadSeconds));
        check (furthest < 0.06 && std::abs (p.beatAt (p.timeOf (7.3)) - 7.3) < 1.0e-6 && std::abs (p.beatAt (p.timeOf (-2.5)) + 2.5) < 1.0e-6, "its beats follow the player (%.0f ms at most)", 1000.0 * furthest);
    }
    s.quantize (true);
    check (s.isQuantized() && s.heard() == s.outcome()->sound->paced.get() && ! same (s.heard(), asLoaded->sound->clean.get()), "Quantize moves the strums, at once");
    settle (s);
    s.undo();
    check (! s.isQuantized() && s.isDetected(), "undone");
    s.redo();
    settle (s);
    check (s.isQuantized(), "and redone");
    s.load (folder().getChildFile ("nothing.wav"));
    check (settle (s) && s.problem().isNotEmpty() && s.source() != nullptr, "a file that can't be read leaves the take alone");

    std::puts ("A phone's recording");
    {
        // A name that would be another one if it were read as an address.
        const juce::File phone = folder().getChildFile (juce::String::fromUTF8 ("\xc3\x84\xc3\xa4ni #1 50%20.m4a")), broken = folder().getChildFile ("broken.m4a");
        juce::MemoryOutputStream bytes;
        check (juce::Base64::convertFromBase64 (bytes, phoneRecording) && phone.replaceWithData (bytes.getData(), bytes.getDataSize()) && broken.replaceWithText ("no sound at all"), "written");
        tahdistin::Session t;
        t.load (broken);
        check (settle (t) && t.source() == nullptr && t.problem().contains ("broken.m4a can't be read"), "a broken one says so");
        t.load (phone);
        settle (t);
       #if JUCE_WINDOWS
        check (t.source() != nullptr && t.problem().isEmpty(), "opens %s", t.problem().toRawUTF8());
        if (t.source() != nullptr)
        {
            const AudioData& a = *t.source()->audio;
            const auto power = [&] (double from, double hz)             // how much of this note there is in 0.2 s
            {
                double x = 0.0, y = 0.0;
                for (int n = (int) (from * a.sampleRate); n < (int) ((from + 0.2) * a.sampleRate); ++n)
                {
                    x += a.at (0, n) * std::cos (6.283185307 * hz * n / a.sampleRate);
                    y += a.at (0, n) * std::sin (6.283185307 * hz * n / a.sampleRate);
                }
                return std::sqrt (x * x + y * y) / (0.1 * a.sampleRate);
            };
            int begins = 0;
            while (begins < a.frames && std::abs (a.at (0, begins)) < 0.05f)
                ++begins;
            check (a.channels == 1 && juce::approximatelyEqual (a.sampleRate, 48000.0) && std::abs (a.frames / 48000.0 - 1.5) < 0.1, "%.2f s in mono at 48 kHz", a.frames / a.sampleRate);
            check (std::abs (begins / 48000.0 - 0.3) < 0.06 && power (0.4, 220.0) > 0.1 && power (0.4, 330.0) < 0.02 && power (1.0, 330.0) > 0.1, "with its two notes, the first after %.3f s", begins / 48000.0);
            juce::MemoryBlock block;
            t.save (block);
            tahdistin::Session other;
            check (other.restore (block.getData(), block.getSize()) && settle (other) && same (other.heard(), t.heard()), "and a project keeps it");
        }
       #else
        check (t.source() == nullptr && t.problem().contains ("can't be read"), "only Windows brings the decoder");
       #endif
    }

    std::puts ("Cutting");
    const auto full = s.outcome();
    const int length = s.cuts().length();
    s.remove ({ length - seconds (s, 5.0), length });
    check (s.cuts().length() == length - seconds (s, 5.0) && ! s.isShown(), "the tail goes at once");
    settle (s);
    check (s.isShown() && s.outcome()->sure && std::abs (s.outcome()->sound->steady.line - full->sound->steady.line) < 0.02, "the count stays");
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
    const auto afresh = [&]
    {
        while (s.canUndo())
            s.undo();
        settle (s);
        s.detect();
        settle (s);
        s.quantize (true);
        settle (s);
    };
    afresh();

    std::puts ("Places");
    double off = 0.0;
    for (int f = seconds (s, 1.0); f < length - seconds (s, 1.0); f += 3001)
        off = std::max (off, std::abs (s.toTake (s.toHeard (f)) - f) / 44100.0);
    check (off < 0.001, "what is heard and what was recorded belong together (%.5f s)", off);
    const auto phrase = s.stretchAt (length / 2);
    check (phrase.any() && phrase.from < length / 2 && phrase.to > length / 2, "a double-click takes what plays there");

    std::puts ("Beat");
    const double line = s.outcome()->sound->steady.line;
    s.moveBar (1);
    settle (s);
    check (std::abs (std::remainder (s.outcome()->sound->steady.line - line - 60.0 / 110.0, 4 * 60.0 / 110.0)) < 0.02, "the bar moves by a beat");
    check (! s.isQuantized() && s.heard() == s.outcome()->sound->clean.get(), "and the strums go back until Quantize is pressed again");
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
    settle (s);
    s.setSongBpm (110.0);
    s.setBeatsInBar (3);
    settle (s);
    check (! s.isDetected() && s.beatsInBar() == 3 && s.outcome()->analysis->readings.empty(), "the beats in a bar can be chosen first");
    s.detect();
    settle (s);
    check (juce::roundToInt (s.outcome()->correction.beatsInBar) == 3 && ! s.isQuantized(), "and Detect keeps them");
    s.undo();
    s.setBpm (110.0);
    settle (s);
    check (s.outcome()->sure && juce::roundToInt (s.outcome()->correction.beatsInBar) == 3 && ! s.isQuantized(), "a typed tempo too");
    afresh();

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

    {
        // A project from 0.2.0, where a take was paced as soon as it came in, or not with Pacing off.
        for (const bool on : { true, false })
        {
            settle (s);
            juce::MemoryBlock now;
            s.save (now);
            juce::ValueTree old = tahdistin::unseal (now.getData(), now.getSize());
            old.setProperty ("on", on ? 1.0f : 0.0f, nullptr);
            old.getChildWithName ("Take").removeProperty ("listens", nullptr);
            old.getChildWithName ("Take").removeProperty ("evenBars", nullptr);
            const juce::MemoryBlock sealed = tahdistin::seal (old);
            tahdistin::Session other;
            check (other.restore (sealed.getData(), sealed.getSize()) && settle (other), "a project from 0.2.0 opens");
            check (same (other.heard(), on ? s.outcome()->sound->paced.get() : s.outcome()->sound->clean.get()) && other.isQuantized() == on
                       && juce::exactlyEqual (other.pulse().line, s.outcome()->sound->steady.line), "and sounds as before, in the same place, with Pacing %s", on ? "on" : "off");
        }
    }
    {
        tahdistin::Session t;
        t.load (wav);
        settle (t);
        t.set (settingNoise, 0.6f);
        t.set (settingTiming, 0.7f);
        t.load (wav);
        settle (t);
        check (t.get (settingNoise) <= 0.0f && t.get (settingTiming) > 0.6f && same (t.heard(), t.outcome()->sound->recorded.get()), "the next take isn't cleaned like the one before");
        t.undo();
        settle (t);
        check (t.get (settingNoise) > 0.5f, "which has its cleaning back when it comes back");
    }

    std::puts ("A count that the strums don't keep to");
    {
        // All six notes of a slow 6/8. The found counts and a tempo from nowhere have to give beats, all of them.
        const auto slow = makeUp (*std::find_if (all.begin(), all.end(), [] (const Pattern& p) { return std::string (p.name) == "6-8 picked"; }), 57.0, 65u);
        tahdistin::Session t;
        t.load (write (slow.audio, "slow.wav", 1));
        settle (t);
        t.detect();
        settle (t);
        const int counts = (int) t.outcome()->analysis->readings.size();
        int good = 0;
        for (int i = 0; i < counts; ++i)
        {
            t.chooseReading (i);
            settle (t);
            good += t.outcome()->sure && t.canQuantize() && t.outcome()->correction.bpm > 0.0;
        }
        check (counts > 1 && good == counts, "%d of %d offered counts can be quantized", good, counts);
        for (const double typed : { 57.0, 71.3, 133.0 })
        {
            t.setBpm (typed);
            settle (t);
            check (t.outcome()->sure && t.canQuantize() && std::abs (t.outcome()->correction.bpm / typed - 1.0) < 0.08, "typed %.1f gives %.1f", typed, t.outcome()->correction.bpm);
        }
    }

    std::puts ("Licks");
    {
        // Two seconds, as of a lick: too few beats to follow.
        AudioData lick;
        lick.sampleRate = 44100.0;
        lick.channels = 1;
        lick.frames = 2 * 44100;
        const int begins = (int) (made.beats[(size_t) made.firstBar] * 44100.0) - 500;
        for (int i = 0; i < lick.frames; ++i)
            lick.pcmFloat.push_back (made.audio.at (0, begins + i));
        tahdistin::Session t;
        t.load (write (lick, "lick.wav", 1));
        settle (t);
        t.detect();
        settle (t);
        const auto& found = t.outcome()->analysis->readings;
        check (! t.outcome()->sure && t.canQuantize() && std::any_of (found.begin(), found.end(), [] (const auto& r) { return std::abs (r.bpm() / 110.0 - 1.0) < 0.05; }), "the right tempo is among the %d suggestions", (int) found.size());
        t.setBpm (110.0);
        settle (t);
        check (t.outcome()->sure && std::abs (t.outcome()->correction.bpm - 110.0) < 1.0e-9 && ! t.isQuantized(), "a typed tempo is taken");
        t.quantize (true);
        settle (t);
        double off = 0.0;
        for (const auto& m : t.outcome()->correction.moves)
            off = std::max (off, std::abs (std::remainder ((m.to - t.outcome()->correction.firstBar) * 110.0 / 60.0, 0.25)));
        check (t.isQuantized() && off < 1.0e-6 && ! same (t.heard(), t.outcome()->sound->clean.get()), "and Quantize puts every strum on it");
        juce::MemoryBlock block;
        t.save (block);
        tahdistin::Session other;
        check (other.restore (block.getData(), block.getSize()) && settle (other) && same (other.heard(), t.heard()), "a project keeps that");
        t.remove ({ 60000, lick.frames });
        settle (t);
        check (t.outcome() != nullptr && t.isShown(), "and it can be cut");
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
        t.detect();
        settle (t);
        check (t.cuts().length() == a.frames, "nothing is cut off by itself");
        t.setStartBar (3);
        const double beats = t.outcome()->sound->steady.line;
        const int firstStrum = before + (int) (made.strums.front().seconds * 44100.0);
        check (t.trimEnds() && settle (t), "only when asked to");
        const tahdistin::Piece first = t.cuts().all().front(), last = t.cuts().all().back();
        check (first.from < firstStrum && first.from > firstStrum - 6000 && last.to > before + (int) (made.beats.back() * 44100.0) && last.to < a.frames - 44100,
               "keeps %.2f to %.2f s of %.2f", first.from / 44100.0, last.to / 44100.0, a.frames / 44100.0);
        check (t.outcome()->sure && std::abs (t.outcome()->correction.bpm - 110.0) < 0.01 && t.startBar() == 3
                   && std::abs (std::remainder (t.outcome()->sound->steady.line - beats + first.from / 44100.0, 4 * 60.0 / 110.0)) < 0.02, "the count and the place in the song stay");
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
    const int from = (int) std::lround (s.pulse().line * 44100.0);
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
            check (! r.isDetected() && r.startBar() == 3 && std::abs (r.player.startBeat - 8.0) < 1.0e-9, "and lies exactly where it was played (bar %d)", r.startBar());
            r.detect();
            settle (r);
            const double strays = r.player.startBeat + (tahdistin::leadSeconds - r.pulse().line) * 110.0 / 60.0;
            check (r.outcome()->sure && r.startBar() == 3 && std::abs (strays - 8.0) < 1.0e-3, "also when its beat is known (%.4f)", strays);
            r.quantize (true);
            settle (r);
            check (r.isQuantized() && r.startBar() == 3 && std::abs (r.player.startBeat - 8.0) < 1.0e-9, "quantized, its bars are the song's (bar %d)", r.startBar());
            const auto lastStrum = [&] { return r.player.startBeat.load() + (r.outcome()->strums.back() - r.outcome()->sound->steady.line) * 110.0 / 60.0; };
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
