/*
  ==============================================================================
    Tahdistin - EngineTests.cpp

      tahdistin_tests [cuts|ends|player|recording|workshop]
  ==============================================================================
*/
#include "../Check.h"

#include "../../tahdistin/Ends.h"
#include "../../tahdistin/Workshop.h"
#include "../guitar/MadeUp.h"

#include <cstring>
#include <random>

using namespace julienne;
using namespace julienne::tests;
using namespace julienne::tahdistin;

namespace
{

using tahdistin::Piece;                             // Julienne's tests have things of the same name
using tahdistin::Sound;

constexpr double rate = 44100.0;

/** Every sample says which one it is. */
AudioData ramp (int frames)
{
    AudioData a;
    a.sampleRate = rate;
    a.channels = 1;
    a.frames = frames;
    for (int i = 0; i < frames; ++i)
        a.pcmFloat.push_back ((float) i);
    return a;
}

std::shared_ptr<const AudioData> sine (double seconds, double hz, float loud, double sampleRate = rate)
{
    auto a = std::make_shared<AudioData>();
    a->sampleRate = sampleRate;
    a->channels = 1;
    a->frames = (int) (seconds * sampleRate);
    for (int i = 0; i < a->frames; ++i)
        a->pcmFloat.push_back (loud * (float) std::sin (6.283185307179586 * hz * i / sampleRate));
    return a;
}

//==============================================================================
void cuts()
{
    std::puts ("cuts");
    const AudioData r = ramp (100000);
    Cuts c (r.frames);
    c.remove (10000, 20000);
    check (c.length() == 90000 && c.inRecording (9999) == 9999 && c.inRecording (10000) == 20000, "what comes after a cut moves up");
    c.remove (5000, 15000);
    check (c.length() == 80000 && c.inRecording (5000) == 25000, "a cut across an earlier one");
    check (c.inTake (25000) == 5000 && c.inTake (12000) == -1, "and back to the recording");
    check (c.joins() == std::vector<int> { 5000 }, "one join is left of the two");
    check (c.changes (r.frames) == std::vector<Change> { { Change::Kind::cut, 5000, 5000, 20000 } } && Cuts (r.frames).changes (r.frames).empty(), "and it says how much went there");

    const AudioData out = c.render (r, 1000);
    bool same = out.frames == 81000;
    for (int i = 0; i < out.frames && same; ++i)
        if (i < 1000)
            same = out.at (0, i) == 0.0f;
        else if (std::abs (i - 6000) > 140)
            same = out.at (0, i) == (float) c.inRecording (i - 1000);
    check (same, "all other samples are untouched, after the silence");

    c = Cuts (r.frames);
    c.silence (30000, 40000);
    c.fadeOut (50000, 60000);
    c.fadeIn (0, 10000);
    check (c.changes (r.frames) == std::vector<Change> { { Change::Kind::fadeIn, 0, 10000, 0 }, { Change::Kind::silence, 30000, 40000, 0 }, { Change::Kind::fadeOut, 50000, 60000, 0 } }, "all three are changes");
    const AudioData faded = c.render (r, 0);
    check (c.length() == r.frames && faded.at (0, 35000) == 0.0f && faded.at (0, 45000) == 45000.0f, "silence keeps the time");
    check (std::abs (faded.at (0, 55000) - 27500.0f) < 10.0f && std::abs (faded.at (0, 5000) - 2500.0f) < 2.0f && faded.at (0, 70000) == 70000.0f, "half as loud in the middle of a fade");
    c.fadeOut (55000, 60000);
    check (std::abs (c.render (r, 0).at (0, 57500) - 57500.0f * 0.25f * 0.5f) < 100.0f, "a fade over a fade");

    c = Cuts (r.frames);
    c.keepOnly (20000, 30000);
    check (c.length() == 10000 && c.inRecording (0) == 20000, "keep only a part");
    check (c.changes (r.frames) == std::vector<Change> { { Change::Kind::cut, 0, 0, 20000 }, { Change::Kind::cut, 10000, 10000, 70000 } }, "both ends are changes");
    c.remove (-5, 1000000);
    check (c.length() == 0 && c.render (r, 100).frames == 100, "nothing left");

    // Joining two places of a loud low note must not click.
    const auto s = sine (3.0, 82.4, 0.8f);
    Cuts j (s->frames);
    j.remove (40000, 71234);
    const AudioData joined = j.render (*s, 0);
    float steepest = 0.0f;
    for (int i = 1; i < joined.frames; ++i)
        steepest = std::max (steepest, std::abs (joined.at (0, i) - joined.at (0, i - 1)));
    check (steepest < 0.03f, "a join is soft (steepest step %.3f, the note itself 0.009)", steepest);

    // Whatever is done, the pieces stay in order and inside the recording.
    std::mt19937 dice (5);
    bool good = true;
    for (int round = 0; round < 300 && good; ++round)
    {
        Cuts x (5000);
        for (int k = 0; k < 12; ++k)
        {
            const int a = (int) (dice() % 5500) - 200, b = a + (int) (dice() % 900) - 50, before = x.length();
            switch (dice() % 4)
            {
                case 0: x.remove (a, b); break;
                case 1: x.silence (a, b); break;
                case 2: x.fadeIn (a, b); break;
                default: x.fadeOut (a, b); break;
            }
            good = good && x.length() <= before;
        }
        int last = 0;
        for (const Piece& p : x.all())
        {
            good = good && p.from >= last && p.to > p.from && p.to <= 5000 && p.in >= 0.0f && p.in <= 1.0f && p.out >= 0.0f && p.out <= 1.0f;
            last = p.to;
        }
        for (int i = 0; i < x.length(); i += 7)
            good = good && x.inTake (x.inRecording (i)) == i;
    }
    check (good, "300 takes cut at random stay whole");
}

//==============================================================================
/** A host with a song. */
struct Song
{
    Player& player;
    SongTime time { true, 0.0, 120.0 };
    int block = 512;
    double sampleRate = rate;
    float inputLoud = 0.0f;
    long allocated = 0;

    /** Interleaved stereo. */
    std::vector<float> run (double seconds)
    {
        const int frames = (int) (seconds * sampleRate);
        std::vector<float> in ((size_t) frames * 2 + 4096, inputLoud), out ((size_t) frames * 2 + 4096, 9.0f);
        const long before = allocations;
        for (int at = 0; at < frames; at += block)
        {
            player.process (in.data() + 2 * at, out.data() + 2 * at, block, time);
            if (time.playing)
                time.beat += block / sampleRate * time.bpm / 60.0;
        }
        allocated += allocations - before;
        out.resize ((size_t) frames * 2);
        return out;
    }
};

std::shared_ptr<Sound> soundOf (std::shared_ptr<const AudioData> a)
{
    auto s = std::make_shared<Sound>();
    s->recorded = s->clean = s->paced = std::move (a);
    s->takeBegins = 0.25;
    s->steady = s->played = { 0.25, 0.5, {}, 0 };
    return s;
}

float steepest (const std::vector<float>& out)
{
    float most = 0.0f;
    for (size_t i = 2; i < out.size(); i += 2)
        most = std::max (most, std::abs (out[i] - out[i - 2]));
    return most;
}

void player()
{
    std::puts ("player");
    const auto take = std::make_shared<AudioData> (ramp (200000));      // 4.5 s
    auto scaled = std::make_shared<AudioData> (*take);
    for (float& x : scaled->pcmFloat)
        x /= 200000.0f;

    {
        Player p;
        p.publish (soundOf (scaled));
        p.startBeat = 4.0;                          // two seconds into the song
        Song song { p };
        song.inputLoud = 0.5f;
        const auto out = song.run (8.0);
        // The bar line at 0.25 s of the take is at 2 s of the song.
        const auto at = [&] (double t) { return out[2 * (size_t) (t * rate)]; };
        check (at (1.0) == 0.5f && at (7.0) == 0.5f, "before and after the take the input goes on");
        check (std::abs (at (3.0) * 200000.0f - 1.25f * (float) rate) < 2.0f, "in the song's place to the sample (%.1f off)", at (3.0) * 200000.0f - 1.25f * (float) rate);
        check (song.allocated == 0, "nothing allocated (%ld)", song.allocated);

        song.time.beat = 5.0;                       // the song jumps back
        const auto again = song.run (1.0);
        check (std::abs (again[2 * 22050] * 200000.0f - 1.25f * (float) rate) < 2.0f, "follows a jump");
        song.time.playing = false;
        const auto stopped = song.run (0.5);
        check (stopped.back() == 0.5f, "stops with the song");
    }
    {
        // FL tells the position in ticks, and the tempo may move. The take has to go on without a seam.
        Player p;
        p.publish (soundOf (sine (30.0, 110.0, 0.5f)));
        Song song { p };
        song.time.beat = 0.0;
        double exact = 0.0;
        std::vector<float> in (1024, 0.0f), out (1024), all;
        for (int i = 0; i < 2000; ++i)
        {
            SongTime t { true, std::floor (exact * 96.0) / 96.0, 120.0 + (i > 800 ? 0.01 * (i - 800) : 0.0) };
            p.process (in.data(), out.data(), 512, t);
            exact += 512 / rate * t.bpm / 60.0;
            if (i > 10)
                all.insert (all.end(), out.begin(), out.end());
        }
        const float most = steepest (all);
        check (most < 0.5f * 6.2832f * 110.0f / (float) rate * 1.05f, "smooth while the position comes in ticks and the tempo moves (%.4f)", most);
    }
    {
        // Switching the correction on and off, and new sounds while it plays.
        Player p;
        const auto a = sine (20.0, 110.0, 0.5f), b = sine (20.0, 164.8, 0.5f);
        auto s = soundOf (a);
        s->paced = b;
        p.publish (s);
        Song song { p };
        song.run (0.5);
        std::vector<float> all;
        for (int i = 0; i < 40; ++i)
        {
            p.version = i % 2 == 0 ? Version::clean : Version::paced;
            const auto part = song.run (1024.0 / rate);
            all.insert (all.end(), part.begin(), part.end());
            auto next = soundOf (i % 3 == 0 ? a : b);
            p.publish (next);
            p.tidy();
        }
        check (steepest (all) < 0.03f, "no click while switching (%.4f)", steepest (all));
        std::weak_ptr<const Sound> old = [&] { auto x = soundOf (a); p.publish (x); song.run (0.1); return std::weak_ptr<const Sound> (x); }();
        p.publish (nullptr);
        p.tidy();
        check (! old.expired(), "a sound that is still heard stays");
        song.run (0.2);
        p.tidy();
        check (old.expired(), "and goes when it has faded out");
    }
    {
        Player p;                                   // another rate than the take's
        p.publish (soundOf (sine (10.0, 440.0, 0.5f)));
        p.setSampleRate (48000.0);
        Song song { p };
        song.sampleRate = 48000.0;
        const auto out = song.run (3.0);
        double off = 0.0;
        for (int i = 48000; i < 96000; ++i)
            off = std::max (off, std::abs (out[2 * (size_t) i] - 0.5 * std::sin (6.283185307179586 * 440.0 * (0.25 + i / 48000.0))));
        check (off < 0.002, "at 48 kHz the pitch and place are the same (%.5f off)", off);
    }
    {
        Player p;                                   // listening without the song
        p.publish (soundOf (sine (2.0, 110.0, 0.5f)));
        Song song { p };
        song.time.playing = false;
        p.click = true;
        p.listen (1.0);
        const auto out = song.run (0.5);
        check (p.isListening() && std::abs (p.position() - 1.49) < 0.03, "plays from the place that was clicked (%.2f)", p.position());
        float peak = 0.0f;
        for (const float x : out)
            peak = std::max (peak, std::abs (x));
        check (peak > 0.6f, "with a click");
        song.run (1.0);
        check (! p.isListening() && p.position() < 0.0, "ends with the take");
        p.listen (0.0);
        song.run (0.1);
        song.time.playing = true;
        song.run (0.1);
        check (! p.isListening(), "the song goes first");
        p.withSong = false;
        song.inputLoud = 0.25f;
        check (song.run (0.2).back() == 0.25f, "and without \"Play with song\" the input is heard");
        check (song.allocated == 0, "nothing allocated");
    }
    {
        // Two threads: new sounds all the time while the other one plays them.
        Player p;
        std::atomic<bool> stop { false };
        std::thread audio ([&]
        {
            std::vector<float> in (256, 0.0f), out (256);
            SongTime t { true, 0.0, 120.0 };
            while (! stop)
            {
                p.process (in.data(), out.data(), 128, t);
                t.beat = t.beat > 4.0 ? 0.0 : t.beat + 0.01;
            }
        });
        for (int i = 0; i < 3000; ++i)
        {
            p.publish (i % 10 == 9 ? nullptr : soundOf (sine (0.05, 200.0, 0.5f)));
            p.tidy();
        }
        stop = true;
        audio.join();
        check (true, "3000 sounds handed over while playing");
    }
}

//==============================================================================
void recording()
{
    std::puts ("recording");
    Player p;
    Song song { p };
    song.time.playing = false;
    p.record (true);
    song.inputLoud = 0.1f;
    song.run (0.5);
    std::vector<float> got;
    p.readRecorded (got);
    check (got.empty() && p.recording() == Player::Recording::waiting, "waits for the song");
    song.time.playing = true;
    song.time.beat = 8.0;
    song.inputLoud = 0.2f;
    song.block = 441;
    for (int i = 0; i < 30; ++i)
    {
        song.run (0.1);
        p.readRecorded (got);
    }
    check (got.size() == 2 * 132300 && got.front() == 0.2f && p.recordedFrom() == 8.0, "every sample from the song's first (%zu)", got.size() / 2);
    song.time.playing = false;
    song.run (0.1);
    p.readRecorded (got);
    check (p.recording() == Player::Recording::off && got.size() == 2 * 132300, "ends with the song");

    p.record (false);
    song.run (0.1);
    check (p.recording() == Player::Recording::on && p.recordedFrom() < 0.0, "or right now, without the song");
    song.run (20.0);
    check (p.recording() == Player::Recording::full, "stops when nobody reads");
    check (std::abs (p.inputLevel() - 0.2f) < 0.001f, "shows the input's level");
    check (song.allocated == 0, "nothing allocated");
}

//==============================================================================
/** How far the strums of a take are from an even grid of eighths, in ms: the middle and nine of ten. */
std::pair<double, double> strayed (const std::vector<double>& strums, double bpm, double line)
{
    std::vector<double> off;
    for (const double s : strums)
        off.push_back (1000.0 * std::abs (std::remainder (s - line, 30.0 / bpm)));
    std::sort (off.begin(), off.end());
    return off.empty() ? std::pair (999.0, 999.0) : std::pair (off[off.size() / 2], off[off.size() * 9 / 10]);
}

void workshop()
{
    std::puts ("workshop");
    const auto all = patterns (false);
    const auto made = makeUp (all[0], 110.0, 7u);
    const auto recording = std::make_shared<const AudioData> (made.audio);

    Player p;
    std::atomic<int> told { 0 };
    Workshop w (p, [&] { ++told; });
    Order o;
    o.recording = recording;
    o.cuts = Cuts (recording->frames);
    o.songBpm = 110.0;
    w.order (o);
    check (w.busy(), "works on its own thread");
    w.waitUntilDone();
    auto first = w.outcome();
    check (first != nullptr && first->sound != nullptr && first->sure && first->analysis->fitsSong && std::abs (first->correction.bpm - 110.0) < 1.0e-6, "finds the beat, and it fits the song");
    if (first == nullptr || ! first->sure)
        return;
    const auto before = [&] { std::vector<double> x; for (const auto& m : first->correction.moves) x.push_back (m.from); return x; }();
    const auto [was, wasMost] = strayed (before, 110.0, first->sound->steady.line);
    const auto [is, isMost] = strayed (first->strums, 110.0, first->sound->steady.line);
    check (is < 0.6 * was, "strums are closer to the beat: %.0f instead of %.0f ms in the middle, %.0f instead of %.0f for nine of ten", is, was, isMost, wasMost);
    const int inBar = first->beatsInBar;
    check (first->strums.front() - first->sound->steady.line > -0.02 && first->strums.front() - first->sound->steady.line < inBar * 60.0 / 110.0, "its first bar begins at or before the first strum");

    auto timed = [&] (const Order& x)
    {
        const auto t = std::chrono::steady_clock::now();
        w.order (x);
        w.waitUntilDone();
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t).count();
    };
    o.timing = 0.0f;
    o.loudness = 0.0f;
    timed (o);
    check (w.outcome()->sound->paced == w.outcome()->sound->clean, "at 0 it is the take as it was played");
    o.timing = 0.5f;
    const double knob = timed (o);
    check (knob < 400.0 && w.outcome()->analysis == first->analysis, "turning Timing doesn't look for the beat again (%.0f ms)", knob);
    o.timing = 1.0f;
    o.extreme = true;
    timed (o);
    const auto [ex, exMost] = strayed (w.outcome()->strums, 110.0, w.outcome()->sound->steady.line);
    check (exMost < 1.5, "extreme: every strum on the grid (%.1f, %.1f ms)", ex, exMost);
    o.extreme = false;
    o.amounts.noise = 0.5f;
    timed (o);
    check (w.outcome()->analysis == first->analysis && w.outcome()->sound->clean != w.outcome()->sound->recorded, "cleaning keeps the beat");
    o.amounts = {};

    // Cutting: the count stays, whichever way it gets there.
    const Count count { first->analysis, first->reading, first->beatsInBar, first->firstBar, true };
    const double beat = 60.0 / first->analysis->readings[(size_t) first->reading].bpm();
    const auto barOf = [&] (const Outcome& x) { return std::remainder (x.sound->steady.line, inBar * 60.0 / x.correction.bpm); };
    Cuts tail = o.cuts;
    tail.remove ((int) (0.6 * recording->frames), recording->frames);
    const auto kept = carried (count, o.cuts, tail, rate);
    check (kept != nullptr && kept->strums.size() < first->analysis->strums.size() && kept->strums.size() > 10, "deleting the tail needs no new listening");
    Order t = o;
    t.cuts = tail;
    t.known = kept;
    const double quick = timed (t);
    check (w.outcome()->sure && std::abs (barOf (*w.outcome()) - barOf (*first)) < 0.02, "and the bars stay (%.0f ms, %.3f s)", quick, barOf (*w.outcome()) - barOf (*first));

    const auto& beats = first->analysis->readings[(size_t) first->reading].beats;
    const auto frame = [&] (int b) { return (int) std::lround ((beats[(size_t) b] - 0.02) * rate); };
    Cuts middle = o.cuts;
    middle.remove (frame (first->firstBar + 2 * inBar), frame (first->firstBar + 3 * inBar));
    const auto whole = carried (count, o.cuts, middle, rate);
    check (whole != nullptr && whole->readings[(size_t) first->reading].firstBar == first->firstBar, "nor does cutting out a whole bar");
    Cuts stumbling = o.cuts;
    stumbling.remove (frame (first->firstBar + 4), frame (first->firstBar + 6) + (int) (0.4 * beat * rate));
    t = o;
    t.cuts = stumbling;
    t.known = carried (count, o.cuts, stumbling, rate);
    timed (t);
    const auto after = w.outcome();
    const auto [on, onMost] = strayed (after->strums, 110.0, after->sound->steady.line);
    check (after->sure && onMost < 12.0, "after a join off the beat, what follows is brought back onto the beat (%.0f, %.0f ms)", on, onMost);

    // Without the song: its own tempo. A wrong song tempo must not matter.
    o.songBpm = 137.0;
    timed (o);
    check (! w.outcome()->analysis->fitsSong && std::abs (w.outcome()->correction.bpm - 110.0) < 1.0, "a song at another tempo doesn't confuse it (%.2f)", w.outcome()->correction.bpm);
    o.fitBpm = 114.0;
    timed (o);
    check (std::abs (w.outcome()->correction.bpm - 114.0) < 1.0e-6 && strayed (w.outcome()->strums, 114.0, w.outcome()->sound->steady.line).first < 5.0, "fitted to 114 (%.0f ms)", strayed (w.outcome()->strums, 114.0, w.outcome()->sound->steady.line).first);
    o.fitBpm = 0.0;

    // Orders in quick succession: only the last one counts, and nothing gets stuck.
    for (int i = 0; i < 60; ++i)
    {
        o.timing = (float) i / 59.0f;
        o.amounts.peaks = i % 7 == 0 ? 0.3f : 0.0f;
        w.order (o);
        if (i % 9 == 0)
            std::this_thread::sleep_for (std::chrono::milliseconds (30));
    }
    w.waitUntilDone();
    check (! w.busy() && w.outcome()->sure && told > 0, "60 changes in a row end with the last one");
    w.clear();
    w.waitUntilDone();
    check (w.outcome() == nullptr, "cleared");

    // Things that are no music.
    for (const double seconds : { 0.0001, 0.02, 0.6, 3.0 })
    {
        auto nothing = std::make_shared<AudioData>();
        nothing->sampleRate = rate;
        nothing->channels = 2;
        nothing->frames = std::max (1, (int) (seconds * rate));
        nothing->pcm16.assign ((size_t) nothing->frames * 2, 0);
        Order x;
        x.recording = nothing;
        x.cuts = Cuts (nothing->frames);
        x.amounts = { 0.5f, 0.5f, 0.5f };
        x.songBpm = 120.0;
        x.withSong = true;
        w.order (x);
        w.waitUntilDone();
        check (w.outcome() != nullptr && ! w.outcome()->sure, "%.4f s of silence", seconds);
    }
}

//==============================================================================
void ends()
{
    std::puts ("ends");
    const auto all = patterns (false);
    // How loud the noise is, compared with the playing: none, a quiet room, a hissing amplifier, a phone in a loud room.
    // The odd ones are hum as well.
    for (const double noise : { 0.0, -50.0, -30.0, -29.0, -20.0, -19.0, -12.0, -11.0 })
        for (const size_t which : { (size_t) 0, (size_t) 5, (size_t) 6, all.size() - 1 })
        {
            const auto made = makeUp (all[which], all[which].slow, 40u + (unsigned) which);
            Gauss random (9u);
            const int before = (int) (2.0 * rate), after = (int) (3.0 * rate), playing = made.audio.frames;
            const int began = (int) ((made.strums.front().seconds - 0.005) * rate);     // it has some noise of its own before that
            double power = 0.0;
            for (int i = 0; i < playing; ++i)
                power += made.audio.at (0, i) * made.audio.at (0, i) / playing;
            const double gain = noise < 0.0 ? std::sqrt (power) * std::pow (10.0, noise / 20.0) : 0.0;
            AudioData a;
            a.sampleRate = rate;
            a.channels = 1;
            a.frames = before + playing + after;
            for (int i = 0; i < a.frames; ++i)
            {
                const int n = i - before;
                double x = n >= began && n < playing ? made.audio.at (0, n) : 0.0;
                if (n >= 0)                                             // the last chord is let ring, for 0.4 s by a factor of e
                    x *= std::exp (-std::max (0.0, n - (made.beats.back() + 0.2) * rate) / (0.4 * rate));
                x += (int) noise % 2 != 0 ? 0.3 * gain * random() + 1.3 * gain * std::sin (6.283185307 * 50.0 * i / rate) : gain * random();
                for (const double pop : { 0.7, 1.4, a.frames / rate - 0.6 })    // on the way to the guitar, and back
                    if (const int k = i - (int) (pop * rate); k >= 0 && k < 900)
                        x += 0.12 * random() * std::exp (-k / 200.0);
                a.pcmFloat.push_back ((float) x);
            }
            const Ends e = findEnds (a);
            const double early = before / rate + made.strums.front().seconds - e.from / rate, late = e.to / rate - before / rate - made.beats.back();
            check (early > 0.0 && early < 0.12 && late > 0.9 && e.to < a.frames - after / 3 && (e.noiseTo > e.noiseFrom) == (noise < 0.0),
                   "%s, noise at %.0f dB: begins %.3f s before the first strum, ends %.1f s after the last, noise from %.1f to %.1f", made.name.c_str(), noise, early, late, e.noiseFrom / rate, e.noiseTo / rate);
            Cuts c (a.frames);
            c.fadeOut (e.to - e.fade, e.to);
            c.keepOnly (e.from, e.to);
            AudioData alone;
            if (e.noiseTo > e.noiseFrom)
                alone = Cuts (std::vector<Piece> { { e.noiseFrom, e.noiseTo } }).render (a, 0);
            const AudioData once = c.render (a, 0);
            const Ends again = findEnds (once, e.noiseTo > e.noiseFrom ? &alone : nullptr);
            check (again.from == 0 && again.fade == 0 && ! again.unclear, "and there is nothing more to take off (%.2f, %.2f)", again.from / rate, (once.frames - again.to) / rate);
        }
    {
        // Playing up to both ends, in noise: nothing may go, also not a last chord that rings on.
        const auto made = makeUp (all[6], 92.0, 3u);
        Gauss random (4u);
        for (const double noise : { 0.0, 0.003, 0.012, 0.03 })
        {
            AudioData a;
            a.sampleRate = rate;
            a.channels = 1;
            const int from = (int) ((made.strums.front().seconds - 0.01) * rate), to = (int) (made.beats.back() * rate), ring = (int) (2.5 * rate);
            a.frames = to - from + ring;
            for (int i = 0; i < a.frames; ++i)
            {
                const int late = i - (to - from);
                const double x = late < 0 ? 0.55 * made.audio.at (0, from + i) : 0.25 * std::pow (10.0, -6.0 * late / rate / 20.0) * std::sin (6.283185307 * 110.0 * late / rate);
                a.pcmFloat.push_back ((float) (x + noise * random()));
            }
            const Ends e = findEnds (a);
            check (e.from == 0 && e.to == a.frames && e.fade == 0, "no empty ends in noise of %.3f: %.2f to %.2f of %.2f s stay", noise, e.from / rate, e.to / rate, a.frames / rate);
        }
        // Noise as loud as the playing: that can't be told apart, and it says so.
        AudioData a = made.audio;
        a.pcmFloat.insert (a.pcmFloat.begin(), (size_t) (3.0 * rate), 0.0f);
        a.frames += (int) (3.0 * rate);
        for (float& x : a.pcmFloat)
            x = (float) (0.2 * x + 0.05 * random());
        const Ends e = findEnds (a);
        check (e.from == 0 && e.fade == 0 && e.unclear, "noise as loud as the playing is left, and called unclear");
    }
    for (const double seconds : { 0.0001, 0.5, 5.0 })
    {
        AudioData nothing;
        nothing.sampleRate = rate;
        nothing.channels = 2;
        nothing.frames = std::max (1, (int) (seconds * rate));
        nothing.pcm16.assign ((size_t) nothing.frames * 2, 0);
        const Ends e = findEnds (nothing);
        check (e.from == 0 && e.to == nothing.frames && e.fade == 0, "%.4f s of silence stay as they are", seconds);
    }
}

} // namespace

int main (int argc, char** argv)
{
    const auto wants = [&] (const char* group) { return argc < 2 || std::strcmp (argv[1], group) == 0; };
    if (wants ("cuts")) cuts();
    if (wants ("ends")) ends();
    if (wants ("player")) player();
    if (wants ("recording")) recording();
    if (wants ("workshop")) workshop();
    std::printf ("%d failed\n", failures);
    return failures == 0 ? 0 : 1;
}
