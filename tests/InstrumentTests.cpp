/*
  ==============================================================================
    Julienne - InstrumentTests.cpp

    What lies between a host and the stretcher: tempo guesses, slices on keys,
    the pattern for the Piano roll, voices, and swapping loops while they play.
  ==============================================================================
*/
#include "Check.h"
#include "TestSounds.h"
#include "../engine/Instrument.h"
#include "../engine/TempoGuess.h"

#include <chrono>
#include <cstring>
#include <thread>

using namespace julienne;
using namespace julienne::tests;

namespace
{

/** Two beats of drums on 1/8 notes per bar half, repeated: kick, hat, snare, hat. */
std::vector<Part> drums (int bars, double bpm)
{
    std::vector<Part> parts;
    for (int i = 0; i < bars * 8; ++i)
        parts.push_back ({ i * 30.0 / bpm, "KhShKKSh"[i % 8] });
    return parts;
}

std::shared_ptr<const Sample> drumLoop (int bars, double bpm, double tail = 0.0, double rate = 44100.0)
{
    return std::make_shared<const Sample> (mix (drums (bars, bpm), bars * 240.0 / bpm + tail, rate, 2, true));
}

struct Output
{
    std::vector<float> left, right;
    explicit Output (int n) : left ((size_t) n), right ((size_t) n) {}

    double level (int from, int to) const
    {
        double sum = 0.0;
        for (int i = from; i < to; ++i)
            sum += (double) left[(size_t) i] * left[(size_t) i] + (double) right[(size_t) i] * right[(size_t) i];
        return std::sqrt (sum / std::max (1, to - from));
    }
};

void render (Instrument& i, Output& o, int from, int to, int block = 256)
{
    for (int at = from; at < to; at += block)
        i.render (o.left.data() + at, o.right.data() + at, std::min (block, to - at));
}

int soundingVoices (const Instrument& i)
{
    int n = 0;
    for (int s = 0; s < Instrument::slots; ++s)
        n += i.playing (s).key != Instrument::none;
    return n;
}

//==============================================================================
void testTempo()
{
    std::puts ("Finding the tempo");

    struct Name { const char* text; double bpm; };
    for (const Name& n : { Name { "break_140bpm.wav", 140 }, { "140 BPM Amen.wav", 140 }, { "Loop bpm-92.5 dusty.wav", 92.5 }, { "174 amen.wav", 174 },
                           { "drums_140_03.wav", 140 }, { "kit 90 120.wav", 0 }, { "SP1200 kick.wav", 0 }, { "loop_0007.wav", 0 }, { "chords.wav", 0 },
                           { "", 0 }, { "9999999999999999999999bpm.wav", 0 }, { "Vol 2 - 87bpm - Rhodes [Am].aiff", 87 } })
        check (std::abs (tempoInName (n.text) - n.bpm) < 1.0e-9, "\"%s\" says %g", n.text, tempoInName (n.text));

    int right = 0, total = 0;
    for (double bpm : { 78.0, 85.0, 93.0, 104.0, 120.0, 128.0, 140.0, 174.0 })
        for (int bars : { 1, 2, 4 })
        {
            const auto s = drumLoop (bars, bpm);
            const TempoGuess g = guessTempo (s->audio.frames, 44100.0, s->hits, { 0.0, 0, "loop.wav", bpm * 1.1 });
            right += std::abs (g.bpm - bpm) < 0.01 && g.from == TempoGuess::From::Length;
            ++total;
        }
    check (right == total, "the length alone gives %d of %d drum loops their tempo, in a song 10%% faster", right, total);

    const auto s = drumLoop (2, 400.0 / 3.0);
    auto guess = [&] (const TempoHints& h) { return guessTempo (s->audio.frames, 44100.0, s->hits, h).bpm; };
    check (std::abs (guess ({ 0.0, 0, "133bpm.wav", 120.0 }) - 400.0 / 3.0) < 0.01, "a rounded 133 in the name becomes %.2f, which the length gives exactly", guess ({ 0.0, 0, "133bpm.wav", 120.0 }));
    check (std::abs (guess ({ 0.0, 8, "loop 90bpm.wav", 120.0 }) - 400.0 / 3.0) < 0.01, "what the file says comes before its name");

    const auto tail = drumLoop (2, 140.0, 0.9);
    const double withTail = guessTempo (tail->audio.frames, 44100.0, tail->hits, { 0.0, 0, "x 140bpm.wav", 120.0 }).bpm;
    check (withTail == 140.0, "a tail after the last beat leaves the name's tempo alone: %g", withTail);

    const TempoGuess shot = guessTempo (20000, 44100.0, {}, { 0.0, 0, "kick.wav", 97.0 });
    check (shot.from == TempoGuess::From::Song && shot.bpm == 97.0, "a single hit takes the song's tempo, so it plays at its own speed");
}

//==============================================================================
void testSlices()
{
    std::puts ("Slices and pattern");

    const auto sample = drumLoop (2, 140.0, 0.6);
    const int recorded = (int) std::lround (2 * 240.0 / 140.0 * 44100.0);
    const auto loop = makeLoop (sample, recorded, 140.0, everyHit);

    check (loop->beats == 8 && loop->slices.size() == 16, "two bars of 1/8 notes: %d beats, %d slices", loop->beats, (int) loop->slices.size());
    bool onGrid = true, joined = loop->slices.back().end == loop->length;
    for (size_t i = 0; i < loop->slices.size(); ++i)
    {
        onGrid = onGrid && loop->slices[i].beat == 0.5 * (double) i;
        joined = joined && (i == 0 || loop->slices[i].start == loop->slices[i - 1].end);
    }
    check (onGrid && joined, "the notes sit on the grid, and the slices follow each other without a gap");

    const auto pattern = patternOf (*loop);
    double sum = 0.0;
    for (const PatternNote& n : pattern)
        sum += n.length;
    check (pattern.size() == 16 && pattern[0].key == 60 && pattern[15].key == 75 && std::abs (sum - 8.0) < 1.0e-9, "the pattern fills the loop, from C5 up");

    // A swung hat, 40 ms late, is no mistake: it keeps its place.
    std::vector<Part> swung = drums (1, 120.0);
    swung[3].seconds += 0.04;
    swung[5].seconds += 0.008;
    const auto s = makeLoop (std::make_shared<const Sample> (mix (swung, 2.0, 44100.0, 1, true)), 88200, 120.0, everyHit);
    check (s->slices.size() == 8 && std::abs (s->slices[3].beat - 1.58) < 0.01 && s->slices[5].beat == 2.5,
           "a hit 40 ms off the grid stays there (%.2f), one that is 8 ms off goes on the line (%.2f)", s->slices[3].beat, s->slices[5].beat);

    // Too many hits.
    std::vector<Part> roll;
    for (int i = 0; i < 128; ++i)
        roll.push_back ({ i * 0.0625, 't', i % 2 == 0 ? 1.0f : 0.3f });
    const auto many = makeLoop (std::make_shared<const Sample> (mix (roll, 8.0, 44100.0, 1, true)), 352800, 120.0, everyHit);
    int loud = 0;
    for (const Slice& c : many->slices)
        loud += (int) std::lround (c.start / 44100.0 / 0.0625) % 2 == 0;
    check (many->slices.size() == 64 && loud >= 60, "of 128 hits the 64 strongest stay (%d slices, %d of them loud)", (int) many->slices.size(), loud);

    // As many as asked for, always on hits, and one more moves none of the others.
    bool counts = true, onHits = true, nested = true;
    std::vector<int> fewer { 0 };
    for (int n = fewestSlices; n <= 16; ++n)
    {
        const auto l = makeLoop (sample, recorded, 140.0, n);
        std::vector<int> now;
        for (const Slice& x : l->slices)
        {
            now.push_back (x.start);
            const double half = x.start / 44100.0 * 140.0 / 30.0;
            onHits = onHits && std::abs (half - std::round (half)) < 0.02;
        }
        counts = counts && (int) now.size() == n && l->most == 16;
        nested = nested && std::includes (now.begin(), now.end(), fewer.begin(), fewer.end());
        fewer = std::move (now);
    }
    check (counts && onHits && nested, "2 to 16 slices of 16 hits: as many as asked for, each on a hit, and one more moves none of the others");
    check (makeLoop (sample, recorded, 140.0, 32)->slices.size() == 16, "no more slices than there are hits");

    // Kicks that are played before the beat, and nothing on it: the slices start on them.
    std::vector<Part> pushed;
    std::vector<double> kicks { 0.0, 0.875, 2.0, 2.875 };
    for (double at : kicks)
        pushed.push_back ({ at, 'K' });
    for (double at : { 0.5, 1.5, 2.5, 3.5 })
        pushed.push_back ({ at, 'S' });
    for (int i = 0; i < 16; ++i)
        pushed.push_back ({ 0.125 + i * 0.25, 'h', 0.25f });
    const auto offBeat = makeLoop (std::make_shared<const Sample> (mix (pushed, 4.0, 44100.0, 1, true)), 176400, 120.0, 8);
    bool found = offBeat->slices.size() == 8;
    for (const Slice& x : offBeat->slices)
        found = found && std::any_of (pushed.begin(), pushed.begin() + 8, [&] (const Part& p) { return std::abs (x.start / 44100.0 - p.seconds) < 0.003; });
    check (found && offBeat->slices[2].beat == 1.75, "kicks before the beat: every slice starts with a kick or a snare, and the note is where it was played (%.2f)", offBeat->slices[2].beat);

    // A stick right before the blow belongs to it.
    std::vector<Part> flam { { 0.0, 'K' }, { 1.0, 'h', 0.3f }, { 1.012, 'S' } };
    const auto stick = makeLoop (std::make_shared<const Sample> (mix (flam, 2.0, 44100.0, 1, true)), 88200, 120.0, 2);
    check (stick->slices.size() == 2 && std::abs (stick->slices[1].start / 44100.0 - 1.0) < 0.003, "a slice doesn't end in the attack of the next one (%.3f s)", stick->slices.back().start / 44100.0);

    const auto held = std::make_shared<const Sample> (mix ({ { 0.0, 'C' } }, 8.0, 44100.0, 1, true));
    const auto chord = makeLoop (held, 352800, 120.0, 8);
    bool lines = chord->slices.size() == 8;
    for (const Slice& x : chord->slices)
        lines = lines && x.beat == std::round (x.beat);
    check (lines, "one long chord is cut on the beats");

    {   // A held note that only wavers is not hit again, however many slices are asked for.
        AudioData held = mix ({ { 0.0, 'K' }, { 1.0, 'C' } }, 4.0, 44100.0, 1, false);
        const auto one = std::make_shared<const Sample> (std::move (held), std::vector<Hit> { { 0, 1.0f }, { 44100, 1.0f }, { 70000, 0.2f }, { 101000, 0.2f } });
        const auto many = makeLoop (one, 176400, 120.0, mostAskedFor);
        const bool faint = std::any_of (many->slices.begin(), many->slices.end(), [] (const Slice& s) { return std::abs (s.start - 70000) < 1500 || std::abs (s.start - 101000) < 1500; });
        check (! faint && many->slices.size() > 1, "no slice starts where a sound only wavers (%d slices)", (int) many->slices.size());
    }

    // Projects from before 0.0.8.
    const auto before = [&] (const Loop& of, double bpm, double section) { return makeLoop (of.sample, (int) std::lround (of.length), bpm, standardSlices, oldCuts (*of.sample, of.length, bpm, section)); };
    bool same = true;
    for (double section : oldSections)
        if (section > 0.0)
        {
            const auto l = before (*loop, 140.0, section);
            same = same && (int) l->slices.size() == (int) (8.0 / section);
            for (size_t k = 0; k < l->slices.size(); ++k)
                same = same && l->slices[k].beat == section * (double) k;
        }
    check (same && before (*loop, 140.0, 0.0)->slices.size() == 16 && before (*chord, 120.0, 1.0)->slices.size() == 16 && before (*chord, 120.0, 0.125)->slices.size() == 64,
           "an old project gets the cuts it had, on the lines or at every hit");
    check (onKey (*loop, 59).end == loop->length && onKey (*loop, 60).start == 0 && onKey (*loop, 58).end == 0 && onKey (*loop, 76).end == 0, "B4 plays the loop, C5 the first slice, keys without a slice nothing");
}

//==============================================================================
void testNotes()
{
    std::puts ("Notes");

    const auto sample = drumLoop (2, 140.0);
    const auto loop = makeLoop (sample, sample->audio.frames, 140.0, everyHit);

    {   // Slices played one after the other at the loop's tempo are the loop.
        Instrument i;
        i.setSampleRate (44100.0);
        i.setTempo (140.0);
        i.setLoop (loop);
        Output o (loop->length + 2000);
        int handle = Instrument::none, at = 0;
        for (const PatternNote& n : patternOf (*loop))
        {
            const int start = onKey (*loop, n.key).start;
            render (i, o, at, start);
            i.noteOff (handle);
            handle = i.noteOn (n.key, {}, false);
            at = start;
        }
        render (i, o, at, loop->length);
        double difference = 0.0, power = 0.0;
        for (int k = 0; k < loop->length - 200; ++k)
        {
            const double x = sample->audio.at (0, k);
            difference += (o.left[(size_t) k] - x) * (o.left[(size_t) k] - x);
            power += x * x;
        }
        check (10.0 * std::log10 (difference / power) < -28.0, "the slices in a row at the loop's own tempo give the loop back (what differs is at %.0f dB)", 10.0 * std::log10 (difference / power));
        render (i, o, loop->length, loop->length + 2000);
        check (soundingVoices (i) == 0, "and every voice is free afterwards");
    }

    {   // The whole loop keeps time for a hundred rounds, whatever the block size.
        Instrument i;
        i.setSampleRate (48000.0);
        i.setTempo (105.0);
        i.setLoop (loop);
        i.noteOn (wholeLoopKey, {}, false);
        const double round = 8 * 60.0 / 105.0 * 48000.0;
        const int n = (int) (round * 100.0) + 3000;
        Output o (n);
        render (i, o, 0, n, 441);
        // The first kick again, a hundred rounds later.
        const int from = (int) std::lround (round * 100.0);
        int best = 0;
        double most = -1.0;
        for (int lag = -200; lag <= 200; ++lag)
        {
            double sum = 0.0;
            for (int k = 0; k < 2000; ++k)
                sum += (double) o.left[(size_t) k] * o.left[(size_t) (from + lag + k)];
            if (sum > most)
            {
                most = sum;
                best = lag;
            }
        }
        check (std::abs (best) <= 1, "after 100 rounds at 105 BPM the loop is %d samples off", best);
    }

    {   // Gain, pan, pitch.
        Instrument i;
        i.setSampleRate (44100.0);
        i.setTempo (140.0);
        i.setLoop (loop);
        Output full (8000), half (8000);
        i.noteOn (60, { 1.0f, 1.0f, 0.0f }, false);
        render (i, full, 0, 8000);
        i.silence();
        i.noteOn (60, { 0.5f, 0.0f, 0.0f }, false);
        render (i, half, 0, 8000);
        double worst = 0.0;
        bool right = false;
        for (size_t k = 0; k < 8000; ++k)
        {
            worst = std::max (worst, (double) std::abs (half.left[k] - 0.5f * full.left[k]));
            right = right || half.right[k] != 0.0f;
        }
        check (worst < 1.0e-6 && ! right, "volume and pan are exact from the first sample");

        // A slide of an octave while the note sounds.
        AudioData tone;
        tone.frames = 44100 * 4;
        for (int k = 0; k < tone.frames; ++k)
            tone.pcm16.push_back ((int16_t) std::lround (12000.0 * std::sin (2.0 * pi * 220.0 * k / 44100.0)));
        const auto sine = std::make_shared<const Sample> (std::move (tone));
        i.setLoop (makeLoop (sine, sine->audio.frames, 120.0, 1));
        i.setTempo (100.0);
        const int note = i.noteOn (60, {}, false);
        auto pitch = [&]
        {
            Output o (44100);
            render (i, o, 0, 44100);
            int crossings = 0;
            for (size_t k = 4411; k < 44100; ++k)
                crossings += (o.left[k] > 0.0f) != (o.left[k - 1] > 0.0f);
            return crossings / 2.0 / 0.9;
        };
        const double before = pitch();
        i.setLevels (note, { 1.0f, 1.0f, 1200.0f });
        const double after = pitch();
        check (std::abs (before - 220.0) < 3.0 && std::abs (after - 440.0) < 5.0, "a slide of 1200 cents takes %.0f Hz to %.0f Hz", before, after);
    }
}

//==============================================================================
void testShapes()
{
    std::puts ("Attack, decay and reverse");

    const auto sample = drumLoop (1, 120.0);
    const auto loop = makeLoop (sample, 88200, 120.0, 4);

    {   // The loop's pitch does what bending the note does, also when it changes while the note sounds.
        auto bent = [&] (bool byLoop)
        {
            Instrument i;
            i.setSampleRate (44100.0);
            i.setTempo (100.0);
            i.setLoop (loop);
            const int note = i.noteOn (wholeLoopKey, {}, true);
            Output o (44100);
            int at = 0;
            for (const int semitones : { 0, 7, -12, 3 })
            {
                if (byLoop)
                    i.setPitch (semitones);
                else
                    i.setLevels (note, { 1.0f, 1.0f, 100.0f * (float) semitones });
                render (i, o, at, at + 11025);
                at += 11025;
            }
            return o;
        };
        const Output loops = bent (true), notes = bent (false);
        check (loops.left == notes.left && loops.level (33000, 44000) > 0.0, "Pitch moves the whole loop, also while it plays");
    }

    // One slice alone, from the start of its note.
    auto play = [&] (int slice, double bpm, int frames, int block = 256)
    {
        Instrument i;
        i.setSampleRate (44100.0);
        i.setTempo (bpm);
        i.setLoop (loop);
        i.noteOn (firstSliceKey + slice, {}, true);
        Output o (frames);
        render (i, o, 0, frames, block);
        return o;
    };
    auto set = [&] (int slice, Shape shape)
    {
        Slice& s = loop->slices[(size_t) slice];
        s.shape = shape;
        s.reversed = nullptr;
        if (shape.reverse)
        {
            loop->reversed.push_back (reverse (*sample, s.start, s.end));
            s.reversed = loop->reversed.back().get();
        }
    };

    bool right = true;
    for (float c : { -1.0f, -0.4f, 0.0f, 0.4f, 1.0f })
    {
        const Shape s { 0.1f, 0.2f, false, c, c };
        right = right && s.gainAt (0.0) == 0.0 && std::abs (s.gainAt (0.0999999) - 1.0) < 1.0e-3 && std::abs (s.gainAt (0.1) - 1.0) < 1.0e-6
                && std::abs (s.gainAt (0.3)) < 1.0e-6 && s.gainAt (9.0) <= 1.0e-9
                && (c > 0.0f) == (s.gainAt (0.05) > 0.5001) && (c > 0.0f) == (s.gainAt (0.2) < 0.4999)
                && (c < 0.0f) == (s.gainAt (0.05) < 0.4999) && (c < 0.0f) == (s.gainAt (0.2) > 0.5001);
        for (int k = 0; k < 300; ++k)
            right = right && (k < 100) == (s.gainAt ((k + 1) * 0.001) > s.gainAt (k * 0.001));
    }
    check (right, "curves bend the line both ways, and it still starts at silence, reaches full level and ends in silence");

    for (double bpm : { 120.0, 80.0 })
    {
        set (1, {});
        const Output plain = play (1, bpm, 22050);
        const Shape shape { 0.05f, 0.2f, false, -0.5f, 0.5f };
        set (1, shape);
        const Output shaped = play (1, bpm, 22050, 177);
        double worst = 0.0;
        for (int k = 0; k < 22050; ++k)
            worst = std::max (worst, std::abs (shaped.left[(size_t) k] - plain.left[(size_t) k] * shape.gainAt (k / 44100.0)));
        check (worst < 0.002 && shaped.level (0, 200) < 0.1 * plain.level (0, 200) + 1.0e-6 && shaped.level (11100, 22050) <= 0.0,
               "at %.0f BPM: 50 ms up, 200 ms down, then silence (off by %.5f)", bpm, worst);
    }
    {
        Instrument i;
        i.setSampleRate (44100.0);
        i.setTempo (120.0);
        i.setLoop (loop);
        const int h = i.noteOn (firstSliceKey + 1, {}, true);
        Output o (12000);
        render (i, o, 0, 12000);
        check (i.finished (h), "a slice that has decayed frees its voice");
    }

    for (int slice : { 0, 1, 2, 3 })
    {
        set (slice, { 0.0f, 0.0f, true });
        const Slice s = loop->slices[(size_t) slice];
        const int length = s.end - s.start;
        const Output same = play (slice, 120.0, length);
        float worst = 0.0f;
        for (int k = 700; k < length - 200; ++k)
            worst = std::max (worst, std::abs (same.left[(size_t) k] - sample->audio.at (0, s.end - 1 - k)));

        // In a slower or faster song: the swell is the recorded one, and it stops on time.
        double off = 0.0;
        bool ends = true;
        for (double bpm : { 90.0, 60.0, 160.0 })
        {
            const int longer = (int) std::lround (length * 120.0 / bpm);
            const Output o = play (slice, bpm, longer + 4410);
            double now = 0.0, before = 0.0;
            for (int k = 200; k < 2205; ++k)
            {
                const double x = o.left[(size_t) (longer - k)], y = sample->audio.at (0, s.start + k - 1);
                now += x * x;
                before += y * y;
            }
            off = std::max (off, std::abs (10.0 * std::log10 (now / before)));
            ends = ends && o.level (longer + 600, longer + 4410) <= 0.0;
        }
        check (worst < 1.0e-6f && off < 1.0 && ends, "slice %d backwards: exact at its own tempo, and at 60 to 160 BPM its last 50 ms are as loud (%.2f dB off) and stop on time", slice + 1, off);
    }

    // The tempo changes on the way.
    {
        Instrument i;
        i.setSampleRate (44100.0);
        i.setTempo (120.0);
        i.setLoop (loop);
        i.noteOn (firstSliceKey, {}, true);
        Output o (44100);
        render (i, o, 0, 5120);
        const float at = i.playing (0).position;
        i.setTempo (80.0);
        render (i, o, 5120, 44100);
        const int length = loop->slices[0].end, end = 5120 + (int) ((length - 5120) * 1.5);
        check (std::abs (at - (float) (length - 5120)) < 200.0f && o.level (end - 1000, end - 100) > 0.05 && o.level (end + 700, 44100) <= 0.0,
               "it follows a tempo change, and its playhead runs backwards");
    }
}

//==============================================================================
void testVoices()
{
    std::puts ("Voices");

    std::vector<Part> chord { { 0.0, 'C' } };
    const auto sample = std::make_shared<const Sample> (mix (chord, 8.0, 44100.0, 2, true));
    const auto loop = makeLoop (sample, sample->audio.frames, 120.0, everyHit);
    Instrument i;
    i.setSampleRate (44100.0);
    i.setTempo (100.0);
    i.setLoop (loop);
    Output o (44100);

    std::vector<int> handles;
    for (int k = 0; k < 50; ++k)
    {
        handles.push_back (i.noteOn (60, { 0.02f, 0.02f, 0.0f }, true));
        render (i, o, k * 100, k * 100 + 100);
    }
    render (i, o, 5000, 6000);
    int over = 0;
    for (int h : handles)
        over += i.finished (h);
    check (soundingVoices (i) == 32 && over == 18, "50 held notes: %d sound, %d were given back", soundingVoices (i), over);
    check (i.finished (handles[0]) && ! i.finished (handles.back()), "the oldest went first");

    for (int h : handles)
        i.kill (h);
    render (i, o, 6000, 7000);
    check (soundingVoices (i) == 0 && o.level (6700, 7000) == 0.0, "killed notes fade out and are gone");

    // An old handle must not touch the note that now has its slot.
    const int fresh = i.noteOn (60, {}, true);
    for (int h : handles)
        i.kill (h);
    render (i, o, 7000, 9000);
    check (! i.finished (fresh) && soundingVoices (i) == 1, "a late call for an old note leaves the new one alone");
    i.kill (fresh);

    int taken = 0;
    for (int k = 0; k < 200; ++k)
        taken += i.noteOn (60, { 0.01f, 0.01f, 0.0f }, false) != Instrument::none;
    render (i, o, 9000, 12000);
    check (taken >= 60 && soundingVoices (i) == 32, "200 notes at the same moment: %d taken, %d sound", taken, soundingVoices (i));
    i.silence();
    render (i, o, 12000, 13000);
    check (soundingVoices (i) == 0, "a flush empties everything");

    // No click when a loud chord is stolen, released or replaced.
    Output quiet (30000);
    i.setTempo (90.0);
    const int held = i.noteOn (60, {}, true);
    render (i, quiet, 0, 15000);
    i.setLoop (makeLoop (drumLoop (1, 120.0), 88200, 120.0, everyHit));
    render (i, quiet, 15000, 30000);
    double step = 0.0;
    for (size_t k = 14000; k < 16000; ++k)
        step = std::max (step, (double) std::abs (quiet.left[k] - quiet.left[k - 1]));
    double usual = 0.0;
    for (size_t k = 5000; k < 14000; ++k)
        usual = std::max (usual, (double) std::abs (quiet.left[k] - quiet.left[k - 1]));
    check (i.finished (held) && step < usual * 1.2, "a new loop fades the old one out (largest step %.3f, usually %.3f)", step, usual);
    i.kill (held);
    render (i, quiet, 0, 512);
    check (i.tidy() == 0, "and the old one is freed once it is silent");
}

//==============================================================================
void testTempoChange()
{
    std::puts ("Tempo changes");

    const auto sample = drumLoop (2, 120.0);
    Instrument i;
    i.setSampleRate (44100.0);
    i.setTempo (120.0);
    i.setLoop (makeLoop (sample, sample->audio.frames, 120.0, everyHit));
    i.noteOn (wholeLoopKey, {}, false);

    // One bar at 120, then 90 without a new note: the kick on beat 5 comes after 2 s, the snare one beat later.
    Output o (44100 * 5);
    render (i, o, 0, 88200, 147);
    i.setTempo (90.0);
    render (i, o, 88200, (int) o.left.size(), 147);
    const int snare = 88200 + (int) std::lround (60.0 / 90.0 * 44100.0);
    check (o.level (snare, snare + 600) > 4.0 * o.level (snare - 700, snare - 100), "a held loop follows from 120 to 90 BPM, the next snare is on time");

    // Fixing the loop's own tempo with x2 is heard at once and keeps the notes playing.
    i.setLoop (makeLoop (sample, sample->audio.frames, 240.0, everyHit));
    Output after (2000);
    render (i, after, 0, 2000);
    check (soundingVoices (i) == 1, "correcting the BPM doesn't cut the note off");
}

//==============================================================================
void testThreads()
{
    std::puts ("Threads");

    // A producer who does everything at once, for two seconds: notes, edits and tempo from two threads against the audio.
    std::vector<std::shared_ptr<const Loop>> loops;
    for (double bpm : { 100.0, 140.0 })
    {
        const auto s = drumLoop (1, bpm);
        for (int count : { standardSlices, everyHit })
        {
            const auto l = makeLoop (s, s->audio.frames, bpm, count);
            for (size_t k = 0; k < l->slices.size(); k += 3)
            {
                Slice& slice = l->slices[k];
                slice.shape = { 0.01f, 0.1f, true };
                l->reversed.push_back (reverse (*s, slice.start, slice.end));
                slice.reversed = l->reversed.back().get();
            }
            loops.push_back (l);
        }
    }
    std::weak_ptr<const Sample> watched = loops[0]->sample;

    auto i = std::make_unique<Instrument>();
    i->setLoop (loops[0]);
    std::atomic<bool> stop { false };
    std::atomic<int> played { 0 };

    std::thread notes ([&]
    {
        std::mt19937 r (5);
        std::vector<int> mine;
        while (! stop)
        {
            const int h = i->noteOn (58 + (int) (r() % 12), { 0.1f, 0.1f, (float) (r() % 200) }, true);
            if (h != Instrument::none)
                mine.push_back (h);
            if (mine.size() > 20 || h == Instrument::none)
            {
                i->noteOff (mine.front());
                i->kill (mine.front());
                mine.erase (mine.begin());
            }
            ++played;
            std::this_thread::sleep_for (std::chrono::microseconds (100));
        }
        for (int h : mine)
            i->kill (h);
    });
    std::thread edits ([&]
    {
        std::mt19937 r (6);
        while (! stop)
        {
            i->setLoop (loops[r() % loops.size()]);
            i->setTempo (80.0 + r() % 100);
            std::this_thread::sleep_for (std::chrono::microseconds (300));
        }
    });

    std::vector<float> l (256), r (256);
    bool fine = true;
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::seconds (2))
    {
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        i->render (l.data(), r.data(), 256);
        for (float x : l)
            fine = fine && std::abs (x) < 20.0f;
    }
    stop = true;
    notes.join();
    edits.join();
    for (int b = 0; b < 4; ++b)
        i->render (l.data(), r.data(), 256);

    check (fine && played > 100, "%d notes and constant edits from other threads: the sound stays sane", played.load());
    i->setLoop (nullptr);
    i->render (l.data(), r.data(), 256);
    check (i->tidy() == 0 && soundingVoices (*i) == 0, "nothing is left behind");
    loops.clear();
    check (watched.expired(), "and the memory is given back");
}

//==============================================================================
void testBudget()
{
    std::puts ("Within the budget");

    const auto sample = drumLoop (4, 140.0);
    Instrument i;
    i.setSampleRate (48000.0);
    i.setTempo (105.0);
    std::vector<float> l (512), r (512);
    i.setLoop (makeLoop (sample, sample->audio.frames, 140.0, everyHit));
    auto time = [&] (int blocks)
    {
        const auto start = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
            i.render (l.data(), r.data(), 512);
        return std::chrono::duration<double> (std::chrono::steady_clock::now() - start).count() / (blocks * 512 / 48000.0) * 100.0;
    };

    const double idle = time (20000);
    check (idle < 0.05, "idle takes %.4f%% of one core", idle);

    std::vector<int> handles (8);
    const long before = allocations;
    for (int& h : handles)
        h = i.noteOn (wholeLoopKey, { 0.1f, 0.1f, 0.0f }, true);
    const double busy = time (1000);
    for (int h : handles)
        i.kill (h);
    i.setSampleRate (96000.0);
    time (10);
    check (allocations == before, "no memory is allocated by notes, playing or a new sample rate (%ld allocations)", allocations - before);
    check (busy < 5.0, "eight stretched loops take %.1f%% of one core here (limit 5)", busy);
    check (sizeof (Instrument) < 400000, "the instrument itself takes %d KB", (int) (sizeof (Instrument) / 1024));
}

//==============================================================================
/** Slices of a wash, played one after the other as the Piano roll does, sound like the whole loop. */
void testCarryOn()
{
    std::puts ("Slices that follow each other");

    const auto sample = std::make_shared<const Sample> (bigRoom (true, 44100.0));
    const std::shared_ptr<const Loop> loop = makeLoop (sample, sample->audio.frames, 120.0);
    check (sample->layers.wash && loop->slices.size() == 8, "a wash of %d slices", (int) loop->slices.size());

    const double perBeat = 44100.0 * 60.0 / 92.0;
    const int length = (int) (15.5 * perBeat);
    const auto pattern = patternOf (*loop);
    auto startOf = [&] (int n) { return (int) std::lround ((pattern[(size_t) (n % 8)].beat + n / 8 * loop->beats) * perBeat); };
    auto play = [&] (bool chopped, int pause)
    {
        Instrument i;
        i.setLoop (loop);
        i.setTempo (92.0);
        Output o (length);
        int at = 0, handle = chopped ? Instrument::none : i.noteOn (wholeLoopKey, {}, false);
        for (int n = 0; chopped && at < length; ++n)
        {
            // The note that ends is let go of in the same block that the next one begins in.
            handle = i.noteOn (firstSliceKey + n % 8, {}, false);
            const int to = std::min (length, startOf (n + 1));
            render (i, o, at, std::max (at, to - pause), 64);
            i.noteOff (handle);
            render (i, o, std::max (at, to - pause), to, 64);
            at = to;
        }
        if (! chopped)
            render (i, o, 0, length, 64);
        return o;
    };
    const Output whole = play (false, 0), chopped = play (true, 0), apart = play (true, 1300);

    // The softest 6 ms around every join. The cuts sit on the hits and the notes on the grid, so the loop gets a little more room.
    auto softest = [] (const Output& o, int from, int to)
    {
        double least = 1.0e9;
        for (int at = from; at < to; at += 50)
            least = std::min (least, o.level (at, at + 265));
        return least + 1.0e-6;
    };
    auto worst = [&] (const Output& o)
    {
        double most = 0.0;
        for (int n = 1; startOf (n) + 1200 < length; ++n)
        {
            const int join = startOf (n);
            most = std::max (most, 20.0 * std::log10 (softest (whole, join - 1600, join + 1200) / softest (o, join - 900, join + 500)));
        }
        return most;
    };
    float steepest = 0.0f, reference = 0.0f;
    for (size_t i = 1; i < whole.left.size(); ++i)
    {
        steepest = std::max (steepest, std::abs (chopped.left[i] - chopped.left[i - 1]));
        reference = std::max (reference, std::abs (whole.left[i] - whole.left[i - 1]));
    }
    check (worst (chopped) < 9.0 && worst (apart) > 20.0, "played one by one there is no gap between them (%.1f dB softer than the whole loop at most, and %.1f dB when they are let go of early)", worst (chopped), worst (apart));
    check (steepest < 1.2f * reference, "and no click (steepest step %.2f)", steepest / reference);
}

} // namespace

/** Runs everything, or only the group named on the command line. */
int main (int argc, char** argv)
{
    struct Group { const char* name; void (*run)(); };
    const Group groups[] = { { "tempo", testTempo }, { "slices", testSlices }, { "notes", testNotes }, { "carry on", testCarryOn }, { "shapes", testShapes }, { "voices", testVoices },
                             { "change", testTempoChange }, { "threads", testThreads }, { "budget", testBudget } };
    bool found = false;
    for (const Group& g : groups)
        if (argc < 2 || std::strcmp (argv[1], g.name) == 0)
        {
            g.run();
            found = true;
        }
    std::printf ("%d failed\n", failures);
    return found ? failures : 1;
}
