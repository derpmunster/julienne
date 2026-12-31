/*
  ==============================================================================
    Julienne - GuitarTests.cpp

    Measures how well the strums and the beats of guitar takes are found.

      julienne_guitar_tests                      checks the measuring itself, in some seconds
      julienne_guitar_tests made-up              the made-up takes in 3/4, 6/8 and 4/4
      julienne_guitar_tests takes                checks how it finds takes in a long recording
      julienne_guitar_tests rehearsals           long recordings with many takes: are they found, and the best one?
      julienne_guitar_tests <GuitarSet folder>   real guitarists; see guitar/README.md

    --adjusting     the takes to work with (this is the standard)
    --judging       the takes that only tell how good it is. Don't look at them while adjusting
    --solos         solos instead of rhythm guitar
    --tempo         the song's tempo is known
    --loose         played less evenly: every strum off by about 20 ms, the tempo drifting by 3%
    --elsewhere     starts from another strum, not on the first beat of a bar
    --true-strums   the beat finder gets the true strums, to see what it does with a perfect list
    --seed N        other random numbers for --loose and --elsewhere
    --takes         a line for every take
    --write FOLDER  writes the takes as they were heard, as WAV
    --gate          the judging set with the song's tempo known, each take starting elsewhere: is the beat good enough to go on?
    --correct       how close the corrected strums come to the player's own pattern, and slipped loudness to what it was
    --sound         how clean the corrected takes sound: clicks, strokes that come twice, dips
    --rehearsals    every sixth take is played eight times in one recording, each time loosened in another way: is the best one found?
    --pause S       seconds between two takes of a rehearsal, up to three times as many
    --table         the table of the first version again, and the numbers now next to it (judging set)
  ==============================================================================
*/
#include "CorrectionScore.h"
#include "GuitarSet.h"
#include "MadeUp.h"
#include "Rehearsal.h"
#include "Score.h"
#include "SoundScore.h"

#include "../../guitar/Takes.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>

using namespace julienne;
using namespace julienne::tests;

namespace
{

struct Options
{
    std::string from;
    bool judging = false, solos = false, tempo = false, loose = false, elsewhere = false, trueStrums = false, takes = false, table = false, gate = false, correct = false, sound = false, rehearsals = false;
    double pause = 2.0;
    unsigned seed = 0;
    std::string write;
};

struct Source
{
    int count = 0;
    std::function<Take (int)> read;
};

Take prepare (Take take, int index, const Options& options)
{
    // The table was made with these seeds, so with others the loosened rows change a little.
    const unsigned seed = 11 + 2 * (unsigned) (index % 6) + 1000 * options.seed;
    if (options.loose)
        take = loosen (std::move (take), 0.020, 0.03, seed);
    if (options.elsewhere)
        take = startElsewhere (std::move (take), 7000 + 1000 * options.seed + (unsigned) index);
    return take;
}

void write (const Take& take, const std::string& folder)
{
    std::filesystem::create_directories (folder);
    std::vector<float> sound ((size_t) take.audio.frames);
    for (int i = 0; i < take.audio.frames; ++i)
        sound[(size_t) i] = take.audio.at (0, i);
    tools::writeWav ((std::filesystem::path (folder) / (take.name + ".wav")).string(), sound, sound, (int) take.audio.sampleRate);
}

/** Does the work for every take, on all processors. */
void forEveryTake (int count, const std::function<void (int)>& each)
{
    std::atomic<int> next { 0 };
    std::mutex guard;
    std::string problem;
    auto work = [&]
    {
        for (int i; (i = next++) < count;)
            try
            {
                each (i);
            }
            catch (const std::exception& e)
            {
                const std::lock_guard lock (guard);
                problem = e.what();
            }
    };
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::max (1u, std::thread::hardware_concurrency()); ++i)
        threads.emplace_back (work);
    for (std::thread& t : threads)
        t.join();
    if (! problem.empty())
        throw std::runtime_error (problem);
}

std::vector<guitar::Strum> strumsOf (const Take& take, const Options& options)
{
    std::vector<double> starts;
    for (const TrueStrum& s : take.strums)
        starts.push_back (s.seconds);
    return options.trueStrums ? guitar::measureStrums (take.audio, starts) : guitar::findStrums (take.audio);
}

std::vector<Score> measure (const Source& source, const Options& options)
{
    std::vector<Score> out ((size_t) source.count);
    forEveryTake (source.count, [&] (int i)
    {
        const Take take = prepare (source.read (i), i, options);
        const std::vector<guitar::Strum> strums = strumsOf (take, options);
        out[(size_t) i] = score (take, strums, guitar::findBeats (take.audio, strums, options.tempo ? 60.0 / take.beatLength() : 0.0));
        if (! options.write.empty())
            write (take, options.write);
    });
    return out;
}

/** The goal before anyone listens: half of the strums within 10 ms of the player's own pattern and 90% within 30 ms,
    in takes whose beat is right. */
void measureCorrection (const Source& source, const Options& options)
{
    std::vector<CorrectionScore> scores ((size_t) source.count);
    forEveryTake (source.count, [&] (int i)
    {
        Take played = prepare (source.read (i), i, [&] { Options o = options; o.loose = o.elsewhere = false; return o; }());
        Take take = prepare (played, i, options);
        const std::vector<double> slips = unsettle (take, 40 + (unsigned) i + 1000 * options.seed);
        const std::vector<guitar::Strum> strums = strumsOf (take, options);
        const guitar::Reading reading = guitar::findBeats (take.audio, strums, options.tempo ? 60.0 / take.beatLength() : 0.0).front();
        scores[(size_t) i] = scoreCorrection (played, take, reading, guitar::findCorrection (take.audio, strums, reading), slips);
    });

    std::vector<double> before, after, slipsBefore, slipsAfter, touched;
    int right = 0, understood = 0, good = 0, worse = 0, loudness = 0, clear = 0, found = 0;
    for (const CorrectionScore& s : scores)
    {
        const double half = partOf (s.after, 0.5), most = partOf (s.after, 0.9);
        if (options.takes)
            std::printf ("  %-24s %-11s %-9s middle %3.0f ms off, 90%% %3.0f, then %3.0f and %3.0f  %d of %d strums have a place%s\n", s.name.c_str(), s.beatRight ? "beat right" : "beat wrong",
                         s.understood ? "" : "untouched", partOf (s.before, 0.5), partOf (s.before, 0.9), half, most, s.clear, s.strums, s.loudness ? ", loudness" : "");
        if (! s.beatRight)
            continue;
        ++right;
        if (! s.understood)
            continue;
        ++understood;
        good += half <= 10.0 && most <= 30.0;
        worse += half > partOf (s.before, 0.5) + 1.0;
        clear += s.clear;
        found += s.strums;
        before.insert (before.end(), s.before.begin(), s.before.end());
        after.insert (after.end(), s.after.begin(), s.after.end());
        if (! s.loudness)
            continue;
        ++loudness;
        slipsBefore.insert (slipsBefore.end(), s.slipsBefore.begin(), s.slipsBefore.end());
        slipsAfter.insert (slipsAfter.end(), s.slipsAfter.begin(), s.slipsAfter.end());
        touched.insert (touched.end(), s.touched.begin(), s.touched.end());
    }
    std::printf ("%d takes, the beat is right in %d, and %d of these are corrected\n", source.count, right, understood);
    std::printf ("  timing     middle strum %.0f ms from the player's pattern, 90%% within %.0f; corrected %.1f and %.1f (goal: 10 and 30)\n",
                 partOf (before, 0.5), partOf (before, 0.9), partOf (after, 0.5), partOf (after, 0.9));
    std::printf ("  takes      %d reach the goal on their own, %d have a worse middle strum than before\n", good, worse);
    std::printf ("  places     %d of %d found strums have one, the others follow\n", clear, found);
    std::printf ("  loudness   judged in %d takes; strums that slipped are %.1f dB off in the middle, then %.1f; the others are changed by %.1f, 90%% by less than %.1f\n",
                 loudness, partOf (slipsBefore, 0.5), partOf (slipsAfter, 0.5), partOf (touched, 0.5), partOf (touched, 0.9));
}

/** The defects that moving strums can leave behind. The beat doesn't have to be right for that. */
void measureSound (const Source& source, const Options& options)
{
    std::vector<SoundScore> scores ((size_t) source.count);
    forEveryTake (source.count, [&] (int i)
    {
        const Take take = prepare (source.read (i), i, options);
        const std::vector<guitar::Strum> strums = strumsOf (take, options);
        const guitar::Correction correction = guitar::findCorrection (take.audio, strums, guitar::findBeats (take.audio, strums, options.tempo ? 60.0 / take.beatLength() : 0.0).front());
        if (! correction.clear)
            return;
        const guitar::Plan plan = guitar::Splicer (take.audio, correction).plan (1.0, 1.0);
        scores[(size_t) i] = scoreSound (take.audio, guitar::render (take.audio, plan), correction, plan, 1.0);
    });

    SoundScore all;
    int takes = 0, stuck = 0, dips = 0, steps = 0;
    for (const SoundScore& s : scores)
    {
        takes += s.strums > 0;
        all.joins += s.joins;
        all.clicksBefore += s.clicksBefore;
        all.clicksAfter += s.clicksAfter;
        all.newClicks += s.newClicks;
        all.strums += s.strums;
        all.changed += s.changed;
        all.twice += s.twice;
        for (const double d : s.off)
            stuck += d > 5.0;
        for (const double d : s.dips)
            dips += d > 3.0;
        for (const double d : s.steps)
            steps += d > 6.0;
    }
    std::printf ("%d takes corrected at 100%%: %d strums, %d joins\n", takes, all.strums, all.joins);
    std::printf ("  clicks     %d in the recordings, %d in the results, %d of them new\n", all.clicksBefore, all.clicksAfter, all.newClicks);
    std::printf ("  strums     %d with a changed beginning, %d strokes that come twice, %d more than 5 ms from their place for lack of room\n", all.changed, all.twice, stuck);
    std::printf ("  joins      %d dip or swell by more than 3 dB, %d change the color by more than 6 dB\n", dips, steps);
}

struct Sum
{
    int takes = 0, right = 0, halfOff = 0, halfOrDouble = 0, wrong = 0, tight = 0, oneClick = 0, wrongButSure = 0, sure = 0, sureAndRight = 0, bars = 0;
    int strums = 0, found = 0, split = 0, extra = 0;
};

Sum add (const std::vector<Score>& scores)
{
    Sum sum;
    for (const Score& s : scores)
    {
        ++sum.takes;
        sum.right += s.beats == Beats::right;
        sum.halfOff += s.beats == Beats::halfOff;
        sum.halfOrDouble += s.beats == Beats::halfOrDouble;
        sum.wrong += s.beats == Beats::wrong;
        sum.tight += std::lround (s.after) < (long) tight;
        sum.oneClick += s.oneClick;
        sum.wrongButSure += s.sure && ! s.oneClick;
        sum.sure += s.sure;
        sum.sureAndRight += s.sure && s.beats == Beats::right;
        sum.bars += s.barRight;
        sum.strums += s.strums;
        sum.found += s.found;
        sum.split += s.split;
        sum.extra += s.extra;
    }
    return sum;
}

const char* nameOf (Beats b)
{
    return b == Beats::right ? "right" : b == Beats::halfOff ? "half a beat off" : b == Beats::halfOrDouble ? "half or double tempo" : "wrong";
}

void printTakes (const std::vector<Score>& scores)
{
    for (const Score& s : scores)
        std::printf ("  %-24s %5.1f BPM, found %5.1f  %-20s %s%s%s  middle strum %3.0f ms off, then %.0f  strums %d of %d, %d split, %d extra\n",
                     s.name.c_str(), s.trueBpm, s.bpm, nameOf (s.beats), s.oneClick ? "click " : "      ", s.barRight ? "bar " : "    ", s.sure ? "      " : "unsure",
                     s.before, std::min (s.after, 9999.0), s.found, s.strums, s.split, s.extra);
}

void print (const char* name, const Sum& s)
{
    std::printf ("%s: %d takes\n", name, s.takes);
    std::printf ("  beats          %d right, %d half a beat off, %d at half or double tempo, %d wrong\n", s.right, s.halfOff, s.halfOrDouble, s.wrong);
    std::printf ("  with a click   %d right at once or with one of %d suggestions; %d of the others don't say that they are unsure\n", s.oneClick, suggestions, s.wrongButSure);
    std::printf ("  sure           about %d, and %d of these are right at once\n", s.sure, s.sureAndRight);
    std::printf ("  bars           %d with the right length and start\n", s.bars);
    std::printf ("  strums         %d of %d found within 50 ms (%.0f%%), %d split, %d where there is none\n", s.found, s.strums, 100.0 * s.found / std::max (1, s.strums), s.split, s.extra);
    std::printf ("  tight          %d with the middle strum within %.0f ms after snapping\n", s.tight, tight);
}

Source realTakes (const GuitarSet& set, const Options& options)
{
    const std::vector<std::string> names = set.names (options.judging, options.solos);
    Source out;
    out.count = (int) names.size();
    out.read = [&set, names] (int i) { return set.read (names[(size_t) i]); };
    return out;
}

/** What the first version reached on 2026-12-27, on the judging set. */
void printTable (const GuitarSet& set, Options options)
{
    struct Row { const char* name; bool solos, loose, tempo; int was[5]; };
    constexpr Row rows[] = {
        { "Rhythm, as recorded",              false, false, false, { 13, 5, 5, 11, 21 } },
        { "Rhythm, as recorded, tempo given", false, false, true,  { 17, 6, 0, 11, 23 } },
        { "Rhythm, loosened",                 false, true,  false, { 12, 5, 3, 14, 17 } },
        { "Rhythm, loosened, tempo given",    false, true,  true,  { 15, 5, 0, 14, 16 } },
        { "Solos, as recorded",               true,  false, false, {  9, 5, 3, 18, 19 } },
    };
    options.judging = true;
    std::puts ("The first version in brackets.");
    std::printf ("%-34s %12s %12s %12s %12s %12s\n", "", "right", "half off", "half/double", "wrong", "tight");
    for (const Row& row : rows)
    {
        options.solos = row.solos;
        options.loose = row.loose;
        options.tempo = row.tempo;
        const Sum s = add (measure (realTakes (set, options), options));
        std::printf ("%-34s", row.name);
        const int now[] = { s.right, s.halfOff, s.halfOrDouble, s.wrong, s.tight };
        for (int i = 0; i < 5; ++i)
            std::printf ("     %2d (%2d)", now[i], row.was[i]);
        std::printf ("   of %d\n", s.takes);
    }
}

// ------------------------------------------------------------------ is the measuring right?

int failures = 0;

void check (bool ok, const std::string& what)
{
    std::printf ("  %s  %s\n", ok ? "pass" : "FAIL", what.c_str());
    failures += ok ? 0 : 1;
}

guitar::Reading truthOf (const Take& take)
{
    guitar::Reading out;
    out.beats = take.beats;
    out.beatsInBar = take.beatsInBar;
    out.firstBar = take.firstBar;
    return out;
}

std::vector<guitar::Reading> only (const guitar::Reading& reading) { return std::vector<guitar::Reading> (1, reading); }

void checkMeasuring()
{
    std::puts ("Verdicts");
    std::vector<double> truth;
    for (int i = 0; i < 60; ++i)
        truth.push_back (0.3 + 0.5 * i);
    auto changed = [&] (double start, double factor)
    {
        std::vector<double> out;
        for (double t = 0.3 + start; t < truth.back() + 0.01; t += 0.5 * factor)
            out.push_back (t);
        return out;
    };
    check (judge (changed (0.02, 1.0), truth) == Beats::right, "20 ms late is right");
    check (judge (changed (0.25, 1.0), truth) == Beats::halfOff, "between the beats is half a beat off");
    check (judge (changed (0.0, 0.5), truth) == Beats::halfOrDouble, "twice as many beats");
    check (judge (changed (0.5, 2.0), truth) == Beats::halfOrDouble, "every second beat");
    check (judge (changed (0.0, 1.1), truth) == Beats::wrong, "a tenth slower is wrong");
    check (judge (changed (0.0, 1.5), truth) == Beats::wrong, "two beats for three is wrong");
    check (judge ({}, truth) == Beats::wrong, "no beats at all is wrong");

    std::puts ("Made-up takes, answered by someone who knows");
    int right = 0, bars = 0, wrongBars = 0, split = 0, extra = 0, missed = 0, inTime = 0, moved = 0;
    std::vector<Take> takes = madeUpTakes (false);
    for (Take& t : madeUpTakes (true))
        takes.push_back (std::move (t));
    for (size_t i = 0; i < takes.size(); ++i)
    {
        const Take& take = takes[i];
        std::vector<double> starts;
        for (const TrueStrum& s : take.strums)
            starts.push_back (s.seconds);
        std::vector<guitar::Strum> strums = guitar::measureStrums (take.audio, starts);
        guitar::Reading perfect = truthOf (take);
        const Score s = score (take, strums, only (perfect));
        right += s.beats == Beats::right;
        bars += s.barRight;
        inTime += s.after < 5.0;
        missed += s.strums - s.found;

        // Every strum a second time, 30 ms later, and one where nothing is.
        for (size_t n = strums.size(); n-- > 0;)
            strums.insert (strums.begin() + (std::ptrdiff_t) n + 1, { strums[n].seconds + 0.030, 1.0, 0.0 });
        strums.push_back ({ take.seconds() - 0.1, 1.0, 0.0 });
        perfect.firstBar = (perfect.firstBar + 1) % take.beatsInBar;
        const Score worse = score (take, strums, only (perfect));
        split += worse.split == worse.strums;
        extra += worse.extra == 1;
        wrongBars += ! worse.barRight;

        // The truth has to move along with the sound.
        const Take other = startElsewhere (take, (unsigned) i);
        const Score cut = score (other, guitar::measureStrums (other.audio, { 1.0 }), only (truthOf (other)));
        const double lead = other.strums.front().seconds;
        double before = 0.0, after = 0.0;
        for (int n = 0; n < 1000; ++n)
        {
            before = std::max (before, (double) std::abs (other.audio.at (0, (int) ((lead - 0.012) * other.audio.sampleRate) - n)));
            after = std::max (after, (double) std::abs (other.audio.at (0, (int) (lead * other.audio.sampleRate) + n)));
        }
        moved += cut.barRight && cut.before < 25.0 && before == 0.0 && after > 0.01;
    }
    const int all = (int) takes.size();
    auto of = [all] (int n) { return std::to_string (n) + " of " + std::to_string (all) + " takes: "; };
    check (right == all, of (right) + "the true beats are right");
    check (bars == all, of (bars) + "so are the bars");
    check (wrongBars == all, of (wrongBars) + "one beat later the bars are wrong");
    check (missed == 0, "the true strums are all found");
    check (split == all, of (split) + "a strum found twice is a split one");
    check (extra == all, of (extra) + "a strum where nothing is played is an extra one");
    check (inTime == all, of (inTime) + "snapped to the true beats, the middle strum is within 5 ms");
    check (moved == all, of (moved) + "starting elsewhere, sound and truth still belong together");
}

/** On clean takes the strum finder has no excuse. */
void checkStrums()
{
    std::puts ("The strum finder on the made-up takes");
    std::vector<Take> takes = madeUpTakes (false);
    for (Take& t : madeUpTakes (true))
        takes.push_back (std::move (t));

    Sum sum;
    std::vector<double> off;
    int sameInStereo = 0;
    for (const Take& take : takes)
    {
        const std::vector<guitar::Strum> strums = guitar::findStrums (take.audio);
        const Score s = score (take, strums, only (truthOf (take)));
        sum.strums += s.strums;
        sum.found += s.found;
        sum.split += s.split;
        sum.extra += s.extra;
        for (const TrueStrum& t : take.strums)
        {
            double nearest = 1.0;
            for (const guitar::Strum& found : strums)
                nearest = std::min (nearest, std::abs (found.seconds - t.seconds));
            off.push_back (1000.0 * nearest);
        }

        // Twice as loud and only on the left: nothing about the playing has changed.
        AudioData left;
        left.sampleRate = take.audio.sampleRate;
        left.channels = 2;
        left.frames = take.audio.frames;
        left.pcmFloat.assign ((size_t) left.frames * 2, 0.0f);
        for (int i = 0; i < left.frames; ++i)
            left.pcmFloat[(size_t) i * 2] = 2.0f * take.audio.at (0, i);
        sameInStereo += guitar::findStrums (left).size() == strums.size();
    }
    std::sort (off.begin(), off.end());
    const double nearlyAll = off[off.size() * 99 / 100];
    check (sum.found >= 0.99 * sum.strums, std::to_string (sum.found) + " of " + std::to_string (sum.strums) + " strums found, the soft ones between ringing strings too");
    check (sum.split == 0, std::to_string (sum.split) + " split");
    check (sum.extra <= 0.01 * sum.strums, std::to_string (sum.extra) + " where there is none");
    check (nearlyAll < 5.0, "99 of 100 begin within 5 ms of the truth (" + std::to_string (nearlyAll) + ")");
    check (sameInStereo == (int) takes.size(), std::to_string (sameInStereo) + " takes have as many strums on one side of a stereo recording");

    AudioData silence;
    silence.frames = 100000;
    silence.pcmFloat.assign (100000, 0.0f);
    check (guitar::findStrums (silence).empty() && guitar::findStrums (AudioData {}).empty(), "none in silence, and none in nothing");
}

/** Finding the takes in long recordings, and the best one. */
struct Rehearsed { int all = 0, pieces = 0, found = 0, additional = 0, kinds = 0, best = 0, nearlyBest = 0, wrongBest = 0, tempo = 0, bar = 0; };

struct Rehearsals
{
    int count = 0;
    std::function<Rehearsal (int)> play;
    std::function<std::string (int)> name;
};

Rehearsals madeUpRehearsals (bool judging, unsigned seed, int count, double least, double most)
{
    const std::vector<Pattern> all = patterns (judging);
    return { (int) (2 * all.size()),
             [=] (int i) { const Pattern& p = all[(size_t) i / 2]; return rehearse (p, i % 2 == 0 ? p.slow : p.fast, 1000 * seed + (unsigned) i + (judging ? 500 : 1), count, 20.0, least, most); },
             [=] (int i) { return std::string (all[(size_t) i / 2].name); } };
}

/** A real take again and again, each time loosened in another way. */
Rehearsals realRehearsals (const GuitarSet& set, bool judging, unsigned seed, int count, double least, double most)
{
    const std::vector<std::string> names = set.names (judging, false);
    constexpr size_t every = 6;
    return { (int) (names.size() / every),
             [&set, names, seed, count, least, most] (int i)
             {
                 const Take take = set.read (names[every * (size_t) i + seed % every]);
                 Rehearsal out = rehearse ([&take] (int, bool) { return take; }, 1000 * seed + (unsigned) i, count, least, most, false);
                 out.bpm = 60.0 / take.beatLength();
                 out.beatsInBar = take.beatsInBar;
                 return out;
             },
             [names, seed] (int i) { return names[every * (size_t) i + seed % every]; } };
}

Rehearsed measureRehearsals (const Rehearsals& all, bool print)
{
    std::vector<std::string> lines ((size_t) all.count);
    Rehearsed out;
    std::mutex guard;
    forEveryTake (all.count, [&] (int i)
    {
        const Rehearsal r = all.play (i);
        const double bpm = r.bpm;
        const auto began = std::chrono::steady_clock::now();
        const guitar::Takes t = guitar::findTakes (r.audio, guitar::findStrums (r.audio));
        const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count();
        int found = 0, kinds = 0, best = -1;
        std::string row;
        for (size_t k = 0; k < r.takes.size(); ++k)
            for (size_t f = 0; f < t.all.size(); ++f)
                if ((k == 0 || std::abs (t.all[f].from - r.takes[k].from) < 0.3) && (k + 1 == r.takes.size() || std::abs (t.all[f].to - r.takes[k].to) < 2.0)
                    && t.all[f].from < r.takes[k].to && t.all[f].to > r.takes[k].from)
                {
                    ++found;
                    kinds += (t.all[f].kind == guitar::FoundTake::Kind::whole) == r.takes[k].whole;
                    if ((int) f == t.best)
                        best = (int) k;
                    if (r.takes[k].whole)
                        row += " " + std::to_string ((int) (1000.0 * r.takes[k].jitter)) + (r.takes[k].wrong ? "w" : "") + ((int) k == r.best ? "*" : "") + ":" + std::to_string ((int) t.all[f].unevenMs) + "/" + std::to_string ((int) (100 * t.all[f].unlike));
                }
        const std::lock_guard lock (guard);
        ++out.all;
        out.pieces += (int) r.takes.size();
        out.found += found;
        out.additional += (int) t.all.size() - found;
        out.kinds += kinds;
        out.best += best == r.best;
        out.wrongBest += best >= 0 && r.takes[(size_t) best].wrong;
        const bool tempo = std::abs (t.bpm / bpm - 1.0) < 0.04;
        out.tempo += tempo;
        out.bar += tempo && t.beatsInBar == r.beatsInBar;
        char line[300];
        std::snprintf (line, sizeof line, "  %-22s %4.0f s, %2d of %2d takes, %d more, pause %.1f, best %s, %5.1f in %d (%5.1f in %d), %.1f s ", all.name (i).c_str(), r.audio.frames / r.audio.sampleRate, found, (int) r.takes.size(),
                       (int) t.all.size() - found, t.pause, best == r.best ? "right" : best < 0 ? "none " : "WRONG", t.bpm, t.beatsInBar, bpm, r.beatsInBar, took);
        lines[(size_t) i] = line + row;
    });
    if (print)
        for (const std::string& l : lines)
            std::puts (l.c_str());
    std::printf ("  %d recordings: %d of %d takes found, %d that are none, %d rightly called whole or not, the best one %d times (the one with the wrong chord %d times), the tempo %d, with the bar %d\n",
                 out.all, out.found, out.pieces, out.additional, out.kinds, out.best, out.wrongBest, out.tempo, out.bar);
    return out;
}

/** The recordings of 18 rehearsals are made up, and everybody's numbers are known. */
void checkTakes()
{
    std::puts ("The takes in a long recording");
    const Rehearsed r = measureRehearsals (madeUpRehearsals (false, 0, 8, 2.0, 6.0), false);
    check (r.found >= 0.98 * r.pieces && r.additional <= 2, std::to_string (r.found) + " of " + std::to_string (r.pieces) + " are found");
    check (r.kinds >= 0.98 * r.pieces, std::to_string (r.kinds) + " are rightly called whole or not");
    check (r.best >= r.all - 2, std::to_string (r.best) + " of " + std::to_string (r.all) + " times the best one is chosen");
    check (r.wrongBest <= 1, "and " + std::to_string (r.wrongBest) + " times one with a wrong chord");
    check (r.tempo >= 14, std::to_string (r.tempo) + " times they agree on the tempo");

    const Rehearsal one = rehearse (patterns (false).front(), 100.0, 5, 4, 8.0);
    const auto strums = guitar::findStrums (one.audio);
    AudioData silence;
    silence.frames = 100000;
    silence.pcmFloat.assign (100000, 0.0f);
    check (guitar::findTakes (silence, {}).all.empty(), "none in silence");
    const guitar::Takes single = guitar::findTakes (one.audio, strums, 60.0);
    check (single.all.size() == 1 && single.best == 0, "and one when no pause is long enough");
    const guitar::Takes stopped = guitar::findTakes (one.audio, strums, 0.0, 0.0, [] { return true; });
    check (stopped.all.size() == 4, "it can be stopped");
}

void checkBeats()
{
    std::puts ("The beat finder on the made-up takes, the tempo given");
    std::vector<Take> takes = madeUpTakes (false);
    for (Take& t : madeUpTakes (true))
        takes.push_back (std::move (t));

    Sum sum;
    int inOrder = 0, sameOnTheRight = 0, offBy = 0;
    for (const Take& take : takes)
    {
        const double bpm = 60.0 / take.beatLength();
        const std::vector<guitar::Strum> strums = guitar::findStrums (take.audio);
        const std::vector<guitar::Reading> readings = guitar::findBeats (take.audio, strums, bpm);
        const Score s = score (take, strums, readings);
        sum.right += s.beats == Beats::right;
        sum.oneClick += s.oneClick;
        inOrder += std::all_of (readings.begin(), readings.end(), [&] (const guitar::Reading& r)
        {
            return r.firstBar >= 0 && r.firstBar < r.beatsInBar && r.beats.front() >= -0.07 && r.beats.back() <= take.seconds() + 0.07
                   && std::adjacent_find (r.beats.begin(), r.beats.end(), [] (double a, double b) { return b <= a + 0.05; }) == r.beats.end();
        });

        // Played 3% slower than the song.
        offBy += score (take, strums, guitar::findBeats (take.audio, strums, 1.03 * bpm)).oneClick;

        AudioData right;
        right.sampleRate = take.audio.sampleRate;
        right.channels = 2;
        right.frames = take.audio.frames;
        right.pcmFloat.assign ((size_t) right.frames * 2, 0.0f);
        for (int i = 0; i < right.frames; ++i)
            right.pcmFloat[(size_t) i * 2 + 1] = take.audio.at (0, i);
        const guitar::Reading other = guitar::findBeats (right, strums, bpm).front();
        sameOnTheRight += other.firstBar == readings.front().firstBar && other.beats == readings.front().beats;
    }
    const int all = (int) takes.size();
    auto of = [all] (int n) { return std::to_string (n) + " of " + std::to_string (all) + " takes: "; };
    check (sum.right >= all - 3, of (sum.right) + "the beats are right at once");
    check (sum.oneClick == all, of (sum.oneClick) + "or with a click");
    check (offBy == all, of (offBy) + "also when the song is 3% faster than the take");
    check (inOrder == all, of (inOrder) + "the beats are in order and inside the take");
    check (sameOnTheRight == all, of (sameOnTheRight) + "the same on one side of a stereo recording");

    // What nobody can count must not end in a crash, and never in being sure.
    int unsure = 0, tried = 0;
    for (const double length : { 0.0, 0.3, 1.5, 4.0 })
        for (const int strums : { 0, 1, 9, 40 })
            for (const double bpm : { 0.0, 3.0, 40.0, 120.0, 900.0 })
            {
                AudioData silence;
                silence.frames = (int) (length * silence.sampleRate);
                silence.pcmFloat.assign ((size_t) silence.frames, 0.0f);
                std::vector<guitar::Strum> list;
                Gauss random (7);
                for (int i = 0; i < strums; ++i)
                    list.push_back ({ length * random.uniform(), 1.0, 0.0 });
                std::sort (list.begin(), list.end(), [] (const guitar::Strum& a, const guitar::Strum& b) { return a.seconds < b.seconds; });
                const std::vector<guitar::Reading> readings = guitar::findBeats (silence, list, bpm);
                ++tried;
                unsure += ! readings.empty() && ! readings.front().sure;
            }
    check (unsure == tried, std::to_string (unsure) + " of " + std::to_string (tried) + " empty, short and senseless takes are unsure");
}

void checkCorrection()
{
    std::puts ("Every count that is offered or typed");
    {
        const std::vector<Take> takes = madeUpTakes (false);
        std::mutex guard;
        int counts = 0, answered = 0;
        forEveryTake ((int) takes.size(), [&] (int index)
        {
            const Take& take = takes[(size_t) index];
            const std::vector<guitar::Strum> strums = guitar::findStrums (take.audio);
            for (const double typed : { 0.0, 60.0 / take.beatLength(), 97.0 })
                for (const guitar::Reading& r : guitar::findBeats (take.audio, strums, typed))
                {
                    const guitar::Correction c = guitar::findCorrection (take.audio, strums, r);
                    const bool good = c.bpm > 0.0 && std::isfinite (c.bpm) && c.moves.size() == strums.size()
                                      && std::all_of (c.moves.begin(), c.moves.end(), [] (const guitar::Move& m) { return std::isfinite (m.to) && std::isfinite (m.grid) && m.to >= 0.0; });
                    const std::lock_guard lock (guard);
                    ++counts;
                    answered += good;
                }
        });
        check (answered == counts, std::to_string (answered) + " of " + std::to_string (counts) + " have beats to work with");
    }

    std::puts ("The correction, on a list of strums where every mistake is known");
    // Eight bars of eighths at 120. Every off-beat is 20 ms late, because that is how this player plays.
    constexpr double beat = 0.5, late = 0.020;
    AudioData silence;
    silence.frames = (int) (17.0 * silence.sampleRate);
    silence.pcmFloat.assign ((size_t) silence.frames, 0.0f);
    guitar::Reading reading;
    for (int i = 0; i <= 32; ++i)
        reading.beats.push_back (0.3 + beat * i);
    std::vector<guitar::Strum> list;
    for (int i = 0; i < 64; ++i)
        list.push_back ({ 0.3 + 0.5 * beat * i + (i % 2 == 1 ? late : 0.0), i % 2 == 0 ? 1.0 : 0.7, 0.0 });
    list[20].seconds += 0.040;
    list[33].seconds -= 0.035;
    list.insert (list.begin() + 41, { list[40].seconds + 0.070, 0.3, 0.0 });        // a scratch right after a strum
    const guitar::Correction known = guitar::findCorrection (silence, list, reading);
    double worst = 0.0, scratch = 1.0;
    for (size_t i = 0; i < known.moves.size(); ++i)
    {
        const int eighth = (int) i - (i > 41 ? 1 : 0);
        const double to = known.moves[i].to - known.moves[0].to;
        if (i == 41)
            scratch = std::abs (to - (known.moves[40].to - known.moves[0].to) - 0.070);
        else
            worst = std::max (worst, std::abs (to - 0.5 * beat * eighth - (eighth % 2 == 1 ? late : 0.0)));
    }
    check (known.moves.size() == list.size() && worst < 0.004, "two strums 40 and 35 ms off come back, and the late off-beats stay late (" + std::to_string (1000.0 * worst) + " ms)");
    check (known.moves.size() == list.size() && known.moves[41].place < 0 && scratch < 0.001, "a scratch has no place and goes along with its strum");
    check (std::abs (known.bpm - 120.0) < 1.0e-9, "the tempo is 120");
    double offGrid = 0.0;
    for (size_t i = 0; i < known.moves.size(); ++i)
        if (i != 41)
            offGrid = std::max (offGrid, std::abs (known.moves[i].grid - known.firstBar - 0.5 * beat * ((int) i - (i > 41 ? 1 : 0))));
    check (known.moves.size() == list.size() && offGrid < 1.0e-6, "with the extreme setting every one of them is exactly on the grid, the late off-beats too");
    check (known.moves.size() == list.size() && std::abs (known.moves[41].grid - known.moves[40].grid - 0.070) < 1.0e-6, "and the scratch still goes along with its strum");

    // Nothing but eighths. One comes so early that a sixteenth is nearer, and somebody adds a real sixteenth.
    std::vector<guitar::Strum> even;
    for (int i = 0; i < 64; ++i)
        even.push_back ({ 0.3 + 0.5 * beat * i, i % 2 == 0 ? 1.0 : 0.7, 0.0 });
    even[33].seconds -= 0.067;
    even.insert (even.begin() + 51, { even[50].seconds + 0.115, 0.7, 0.0 });
    const auto placeOf = [&] (const guitar::Correction& c, size_t i) { return c.moves.size() == even.size() ? (c.moves[i].grid - c.firstBar) / beat : 0.0; };
    const guitar::Correction now = guitar::findCorrection (silence, even, reading), then = guitar::findCorrection (silence, even, reading, 0.0, guitar::Rules::upTo031);
    check (std::abs (placeOf (now, 33) - 16.5) < 1.0e-6, "an early eighth among eighths goes to its own place, and not to the sixteenth before it");
    check (std::abs (placeOf (now, 51) - 25.25) < 1.0e-6, "a sixteenth that was meant stays one");
    check (std::abs (placeOf (then, 33) - 16.25) < 1.0e-6, "a project from before sounds as it did");

    // Loose sixteenths: five of them and a pause, over and over. The second one is late, the fourth too. That is how the owner's
    // guitarist played, and up to 0.6.0 they came out as long and short ones in turn.
    {
        constexpr double off[] { 0.0, 0.050, 0.015, 0.030, -0.045 };
        std::vector<guitar::Strum> riff;
        std::vector<double> places;
        Gauss loose (11);
        for (int half = 0; half < 16; ++half)
            for (int i = 0; i < 5; ++i)
            {
                places.push_back (2.0 * half + 0.25 * i);
                riff.push_back ({ 0.3 + 0.7 * places.back() + off[i] + 0.015 * std::clamp (loose(), -2.0, 2.0), 1.0, 0.0 });
            }
        guitar::Reading slow;
        for (int i = 0; i <= 32; ++i)
            slow.beats.push_back (0.3 + 0.7 * i);
        AudioData quiet = silence;
        quiet.frames = (int) (24.0 * quiet.sampleRate);
        quiet.pcmFloat.assign ((size_t) quiet.frames, 0.0f);
        auto wrong = [&] (guitar::Rules rules)
        {
            const guitar::Correction c = guitar::findCorrection (quiet, riff, slow, 0.0, rules);
            int out = 0;
            for (size_t i = 0; i < c.moves.size(); ++i)
                out += std::abs ((c.moves[i].grid - c.moves[0].grid) * c.bpm / 60.0 - places[i]) > 0.01;
            return out;
        };
        const int before = wrong (guitar::Rules::upTo060), after = wrong (guitar::Rules::now);
        check (after == 0 && before > 0, std::to_string (after) + " of 80 loose sixteenths go to a wrong place, up to 0.6.0 " + std::to_string (before));
    }

    std::puts ("What rings between two strums that move");
    {
        // A chord that rings through: no strum hides anything, so its loudness and its pitch must hold.
        AudioData chord;
        chord.channels = 2;
        chord.frames = 88200;
        for (int n = 0; n < chord.frames; ++n)
            for (int c = 0; c < 2; ++c)
            {
                double x = 0.0;
                for (const double hz : { 82.4, 123.5, 164.8, 659.3, 1318.5 })
                    x += 0.15 * std::sin (6.283185307 * hz * n / chord.sampleRate + hz * (1 + c));
                chord.pcmFloat.push_back ((float) x);
            }
        guitar::Correction c;
        for (const auto& [from, to] : { std::pair { 0.1, 0.1 }, { 0.5, 0.53 }, { 0.7, 0.70 }, { 1.0, 0.985 }, { 1.4, 1.44 } })
            c.moves.push_back ({ from, to, 6.0, -1, to, 9.0 });
        c.loudness = true;
        auto loudness = [] (const AudioData& a, long at)
        {
            double sum = 1.0e-12;
            for (long n = at; n < at + 1323; ++n)
                sum += a.at (0, (int) n) * a.at (0, (int) n);
            return 10.0 * std::log10 (sum);
        };
        auto uneven = [&] (guitar::Rules rules)
        {
            const AudioData a = guitar::Stretcher (chord, c, rules).render (1.0, 0.0);
            double least = 99.0, most = -99.0;
            for (long at = 8820; at + 8820 < a.frames; at += 441)
            {
                least = std::min (least, loudness (a, at));
                most = std::max (most, loudness (a, at));
            }
            return most - least;
        };
        const double before = uneven (guitar::Rules::upTo060), after = uneven (guitar::Rules::now);
        check (after < 3.0 && after < before, "a chord swells and dips by " + std::to_string (after) + " dB, with Julienne's stretcher by " + std::to_string (before));

        auto peak = [] (const AudioData& a) { return *std::max_element (a.pcmFloat.begin(), a.pcmFloat.end()); };
        check (peak (guitar::Stretcher (chord, c).render (1.0, 1.0)) <= 0.9801f && peak (guitar::corrected (chord, c, 1.0, 1.0)) <= 0.9801f
                   && peak (guitar::corrected (chord, c, 1.0, 1.0, true, guitar::Rules::upTo060)) > 1.0f, "raised by 9 dB it stays below full scale, which it didn't up to 0.6.0");
    }

    std::puts ("The correction on the made-up takes, played loosely");
    std::vector<Take> takes = madeUpTakes (false);
    std::vector<double> half, most, slipsBefore, slipsAfter, touched;
    int right = 0, inOrder = 0, asPlayed = 0, asCorrected = 0, clicks = 0, changed = 0, twice = 0, strokes = 0, asPlayedToo = 0, onGrid = 0, offTheGrid = 0, stretchClicks = 0;
    bool tidy = true;
    std::mutex guard;
    forEveryTake ((int) takes.size(), [&] (int index)
    {
        const size_t i = (size_t) index;
        Take take = loosen (takes[i], 0.015, 0.02, (unsigned) i + 1);
        const std::vector<double> slips = unsettle (take, (unsigned) i + 60);
        const std::vector<guitar::Strum> strums = guitar::findStrums (take.audio);
        const guitar::Reading found = guitar::findBeats (take.audio, strums, 60.0 / take.beatLength()).front();
        const guitar::Correction correction = guitar::findCorrection (take.audio, strums, found);
        const CorrectionScore s = scoreCorrection (takes[i], take, found, correction, slips);
        const guitar::Splicer splicer (take.audio, correction);
        const AudioData same = guitar::corrected (take.audio, correction, 0.0, 0.0), full = guitar::render (take.audio, splicer.plan (1.0, 1.0));
        const std::vector<guitar::Strum> again = guitar::findStrums (full);
        const guitar::Stretcher stretcher (take.audio, correction);
        const AudioData still = stretcher.render (0.0, 0.0), extreme = stretcher.render (1.0, 1.0);

        const std::lock_guard lock (guard);
        inOrder += std::is_sorted (correction.moves.begin(), correction.moves.end(), [] (const guitar::Move& a, const guitar::Move& b) { return a.to < b.to; });
        asPlayed += same.pcmFloat == take.audio.pcmFloat;
        asPlayedToo += still.pcmFloat == take.audio.pcmFloat;
        if (! s.beatRight || ! s.understood)
            return;
        ++right;
        half.push_back (partOf (s.after, 0.5));
        most.push_back (partOf (s.after, 0.9));
        slipsBefore.insert (slipsBefore.end(), s.slipsBefore.begin(), s.slipsBefore.end());
        slipsAfter.insert (slipsAfter.end(), s.slipsAfter.begin(), s.slipsAfter.end());
        touched.insert (touched.end(), s.touched.begin(), s.touched.end());

        // The sound has to be where the list says.
        std::vector<double> off;
        for (const guitar::Move& m : correction.moves)
        {
            double nearest = 1.0;
            for (const guitar::Strum& a : again)
                nearest = std::min (nearest, std::abs (a.seconds - m.to));
            off.push_back (nearest);
        }
        asCorrected += partOf (off, 0.9) < 0.005;

        // The extreme setting: the recording's own attack, at the very sample.
        const double rate = take.audio.sampleRate;
        for (size_t m = 0; m < correction.moves.size(); ++m)
        {
            const guitar::Move& move = correction.moves[m];
            if (m > 0 && move.from - correction.moves[m - 1].from < 0.031)
                continue;                                                   // one that goes along with another
            const int from = (int) std::lround (move.from * rate), to = (int) std::lround (move.grid * rate);
            double both = 0.0, one = 1.0e-20, other = 1.0e-20;
            for (int n = 0; n < (int) (0.02 * rate); ++n)
            {
                const double a = take.audio.at (0, from + n), b = extreme.at (0, to + n);
                both += a * b;
                one += a * a;
                other += b * b;
            }
            ++onGrid;
            offTheGrid += both < 0.999 * std::sqrt (one * other) - 1.0e-9;
        }
        stretchClicks += std::max (0, (int) clicksIn (extreme).size() - (int) clicksIn (take.audio).size());

        for (const double timing : { 1.0, 0.6, 0.25 })
        {
            const guitar::Plan plan = splicer.plan (timing, 1.0);
            const SoundScore sound = scoreSound (take.audio, guitar::render (take.audio, plan), correction, plan, timing);
            clicks += sound.newClicks;
            changed += sound.changed;
            twice += sound.twice;
            strokes += sound.strums;
            long end = 0, shift = 0;
            for (const guitar::Join& j : plan.joins)
            {
                tidy = tidy && j.at >= end && j.fade > 0 && j.at + std::min (shift, j.shift) >= 0 && j.at + j.fade + std::max (shift, j.shift) <= take.audio.frames;
                end = j.at + j.fade;
                shift = j.shift;
            }
            tidy = tidy && plan.frames + shift == take.audio.frames && end <= plan.frames;
        }
    });
    const int all = (int) takes.size();
    auto of = [] (int n, int count) { return std::to_string (n) + " of " + std::to_string (count) + " takes: "; };
    check (right >= all - 3, of (right, all) + "the beat is right and the take is corrected");
    check (partOf (half, 1.0) <= 10.0 && partOf (most, 1.0) <= 30.0, "in each of them half of the strums are within 10 ms of the pattern and 90% within 30 (at worst " + std::to_string (partOf (half, 1.0)) + " and " + std::to_string (partOf (most, 1.0)) + ")");
    check (partOf (slipsAfter, 0.5) < 0.5 * partOf (slipsBefore, 0.5), "strums that slipped in loudness: " + std::to_string (partOf (slipsBefore, 0.5)) + " dB off, then " + std::to_string (partOf (slipsAfter, 0.5)));
    check (partOf (touched, 0.5) < 0.5, "the others are left alone (" + std::to_string (partOf (touched, 0.5)) + " dB in the middle)");
    check (inOrder == all, of (inOrder, all) + "no strum overtakes another");
    check (asPlayed == all, of (asPlayed, all) + "with both at 0% the recording comes back, sample by sample");
    check (asCorrected == right, of (asCorrected, right) + "at 100% the strums sound where they belong");
    check (clicks == 0, std::to_string (clicks) + " clicks at 100, 60 and 25% that the recordings don't have");
    check (changed == 0, std::to_string (changed) + " of " + std::to_string (strokes) + " strums begin differently than in the recording");
    check (twice <= strokes / 100, std::to_string (twice) + " of " + std::to_string (strokes) + " strums are followed by a stroke that nobody played");
    check (tidy, "no crossfade reaches into the next one or out of the recording");

    check (asPlayedToo == all, of (asPlayedToo, all) + "the extreme setting at 0% gives the recording back as well, sample by sample");
    check (offTheGrid <= onGrid / 200, std::to_string (offTheGrid) + " of " + std::to_string (onGrid) + " strums aren't exactly on the grid with their own attack at 100%");
    check (stretchClicks <= right / 4, std::to_string (stretchClicks) + " clicks more than in the recordings");

    // Does the click counter hear what it should?
    AudioData cut = takes[0].audio;
    const int middle = cut.frames / 2, gone = (int) (0.0031 * cut.sampleRate);
    const size_t clean = clicksIn (cut).size();
    int heard = 0;
    for (int i = 0; i < 10; ++i)
    {
        AudioData broken = cut;
        const int at = middle + i * (int) (0.11 * cut.sampleRate);
        broken.pcmFloat.erase (broken.pcmFloat.begin() + at * broken.channels, broken.pcmFloat.begin() + (at + gone) * broken.channels);
        broken.frames -= gone;
        heard += clicksIn (broken).size() > clean;
    }
    check (heard >= 8, std::to_string (heard) + " of 10 hard cuts of 3 ms are counted as clicks");

    int survived = 0, tried = 0;
    Gauss random (3);
    for (const int count : { 0, 1, 7, 8, 40, 200 })
        for (const int beats : { 0, 1, 4, 30 })
        {
            guitar::Reading senseless;
            for (int i = 0; i < beats; ++i)
                senseless.beats.push_back (0.5 * i);
            std::vector<guitar::Strum> strums;
            for (int i = 0; i < count; ++i)
                strums.push_back ({ 17.0 * random.uniform(), random.uniform(), 0.0 });
            std::sort (strums.begin(), strums.end(), [] (const guitar::Strum& a, const guitar::Strum& b) { return a.seconds < b.seconds; });
            const guitar::Correction c = guitar::findCorrection (silence, strums, senseless);
            const AudioData sound = guitar::corrected (silence, c, 1.0, 1.0);
            ++tried;
            survived += (c.moves.empty() || c.moves.size() == strums.size()) && sound.frames > 0 && sound.frames < 2 * silence.frames
                        && std::all_of (c.moves.begin(), c.moves.end(), [] (const guitar::Move& m) { return std::isfinite (m.to) && std::isfinite (m.gain) && m.to >= 0.0; });
        }
    check (survived == tried, std::to_string (survived) + " of " + std::to_string (tried) + " senseless takes don't end in nonsense");
}

} // namespace

int main (int count, char** arguments)
{
    if (count < 2)
    {
        checkMeasuring();
        checkStrums();
        checkBeats();
        checkCorrection();
        std::printf ("%s: %d failed\n", failures == 0 ? "All good" : "NOT GOOD", failures);
        return failures;
    }

    if (count == 2 && std::string (arguments[1]) == "takes")
    {
        checkTakes();
        std::printf ("%s: %d failed\n", failures == 0 ? "All good" : "NOT GOOD", failures);
        return failures;
    }

    try
    {
        Options options;
        for (int i = 1; i < count; ++i)
        {
            const std::string a = arguments[i];
            auto value = [&]() -> std::string
            {
                if (i + 1 >= count)
                    throw std::runtime_error (a + " needs a value");
                return arguments[++i];
            };
            if (a == "--judging")           options.judging = true;
            else if (a == "--adjusting")    options.judging = false;
            else if (a == "--solos")        options.solos = true;
            else if (a == "--tempo")        options.tempo = true;
            else if (a == "--loose")        options.loose = true;
            else if (a == "--elsewhere")    options.elsewhere = true;
            else if (a == "--true-strums")  options.trueStrums = true;
            else if (a == "--takes")        options.takes = true;
            else if (a == "--correct")      options.correct = true;
            else if (a == "--sound")        options.sound = true;
            else if (a == "--table")        options.table = true;
            else if (a == "--gate")         options.gate = options.judging = options.tempo = options.elsewhere = true;
            else if (a == "--rehearsals")   options.rehearsals = true;
            else if (a == "--pause")        options.pause = std::stod (value());
            else if (a == "--seed")         options.seed = (unsigned) std::stoul (value());
            else if (a == "--write")        options.write = value();
            else if (a.rfind ("--", 0) == 0 || ! options.from.empty())
                throw std::runtime_error ("what is " + a + "?");
            else
                options.from = a;
        }

        if (options.from == "made-up")
        {
            const std::vector<Take> takes = madeUpTakes (options.judging);
            Source source;
            source.count = (int) takes.size();
            source.read = [&takes] (int i) { return takes[(size_t) i]; };
            if (options.correct || options.sound)
            {
                (options.correct ? measureCorrection : measureSound) (source, options);
                return 0;
            }
            const std::vector<Score> scores = measure (source, options);
            if (options.takes)
                printTakes (scores);
            for (const char* signature : { "3-4", "6-8", "4-4" })
            {
                std::vector<Score> some;
                std::copy_if (scores.begin(), scores.end(), std::back_inserter (some), [&] (const Score& s) { return s.name.rfind (signature, 0) == 0; });
                print ((std::string ("Made up, ") + signature[0] + "/" + signature[2]).c_str(), add (some));
            }
            return 0;
        }

        if (options.from == "rehearsals")
        {
            measureRehearsals (madeUpRehearsals (options.judging, options.seed, 8, options.pause, 3.0 * options.pause), options.takes);
            return 0;
        }

        const GuitarSet set (options.from);
        if (options.rehearsals)
        {
            measureRehearsals (realRehearsals (set, options.judging, options.seed, 8, options.pause, 3.0 * options.pause), options.takes);
            return 0;
        }
        if (options.table)
        {
            printTable (set, options);
            return 0;
        }
        if (options.correct || options.sound)
        {
            (options.correct ? measureCorrection : measureSound) (realTakes (set, options), options);
            return 0;
        }
        const std::vector<Score> scores = measure (realTakes (set, options), options);
        if (options.takes)
            printTakes (scores);
        const Sum sum = add (scores);
        print (options.solos ? "Solos" : "Rhythm", sum);
        if (options.gate && ! options.solos)
            std::printf ("Gate 1 is %s: it needs at least 28 right with a click, and at most 2 of the others that don't say they are unsure\n",
                         sum.oneClick >= 28 && sum.wrongButSure <= 2 ? "passed" : "not passed");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf (stderr, "%s\n", e.what());
        return 1;
    }
}
