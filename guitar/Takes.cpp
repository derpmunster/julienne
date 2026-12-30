#include "Takes.h"
#include "Correction.h"
#include "Semitones.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace julienne::guitar
{

namespace
{

// Where a take ends
constexpr double usualPause = 1.8;              // seconds, and at least this many times the distance of slow strums
constexpr double timesSlow = 2.5;
constexpr double pauses[] { 0.8, 1.0, 1.25, 1.5, 1.8, 2.3, 3.0, 4.0, 5.5, 8.0 };       // that are tried
constexpr double clearlyBetter = 0.25;          // by so much of the playing another pause has to explain the recording better

// Which takes are whole
constexpr double asLong = 0.15;                 // takes of the same piece differ by less than this
constexpr double leastWhole = 0.8, mostWhole = 1.35;    // of the usual length
constexpr double atOnce = 0.15;                 // seconds: a recording that begins with a strum may have begun in a take

// Which one is best
constexpr double farOff = 60.0;                 // ms: more than that is one mistake, however far it is
constexpr size_t mostCounted = 8;               // takes that say what the tempo is
constexpr double comparedEvery = 0.1;           // seconds
constexpr double hardlyApart = 0.008;           // so different are two takes with the same notes

struct Part
{
    size_t first = 0, end = 0;                  // strums
    double from = 0.0, to = 0.0;
    double length() const noexcept { return to - from; }
};

double middle (std::vector<double> v, double part = 0.5)
{
    if (v.empty())
        return 0.0;
    const auto at = v.begin() + (long) (part * (double) (v.size() - 1));
    std::nth_element (v.begin(), at, v.end());
    return *at;
}

std::vector<Part> split (const std::vector<Strum>& strums, double pause)
{
    std::vector<Part> out;
    for (size_t i = 0; i < strums.size(); ++i)
    {
        if (i == 0 || strums[i].seconds - strums[i - 1].seconds > pause)
            out.push_back ({ i, i, strums[i].seconds, 0.0 });
        out.back().end = i + 1;
        out.back().to = strums[i].seconds;
    }
    // A bump or a word between two takes isn't one.
    std::erase_if (out, [] (const Part& p) { return p.end - p.first < 3; });
    return out;
}

/** How long a whole take is. Long ones count for more: ten false starts are no reason to take the one that worked for too long. */
double usualLength (const std::vector<Part>& parts)
{
    double best = 0.0, most = -1.0;
    for (const Part& p : parts)
    {
        double sum = 0.0;
        std::vector<double> alike;
        for (const Part& q : parts)
            if (std::abs (q.length() / std::max (0.1, p.length()) - 1.0) < asLong)
            {
                sum += q.length() * q.length();
                alike.push_back (q.length());
            }
        if (sum > most)
        {
            most = sum;
            best = middle (alike);
        }
    }
    return best;
}

/** How much of the playing is takes that are as long as each other, 0 to 1. Fewer than least of them are a coincidence. */
double regularity (const std::vector<Part>& parts, int least)
{
    const double usual = usualLength (parts);
    double all = 0.0, same = 0.0;
    int count = 0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const double length = parts[i].length();
        const bool alike = std::abs (length / std::max (0.1, usual) - 1.0) < asLong;
        if (! alike && length < usual && (i == 0 || i + 1 == parts.size()))
            continue;                           // the recording began or ended in it
        all += length;
        if (alike)
        {
            same += length;
            ++count;
        }
    }
    return count < least || all <= 0.0 ? 0.0 : same / all;
}

/** How long the player waits between two takes. Usually far longer than between two strums. If the takes that come out of that
    have nothing in common, another pause may do better. */
double findPause (const std::vector<Strum>& strums)
{
    std::vector<double> apart;
    for (size_t i = 1; i < strums.size(); ++i)
        apart.push_back (strums[i].seconds - strums[i - 1].seconds);
    const double slow = middle (apart, 0.9), usual = std::max (usualPause, timesSlow * slow);
    double best = usual, most = regularity (split (strums, usual), 2) + clearlyBetter;
    for (const double p : pauses)
        if (p > 1.3 * slow)
            if (const double r = regularity (split (strums, p), 3); r > most)
            {
                most = r;
                best = p;
            }
    return best;
}

AudioData partOf (const AudioData& a, double from, double to)
{
    const int first = std::clamp ((int) (from * a.sampleRate), 0, a.frames), last = std::clamp ((int) (to * a.sampleRate), first, a.frames);
    AudioData out;
    out.sampleRate = a.sampleRate;
    out.channels = a.channels;
    out.frames = last - first;
    if (a.is16Bit())
        out.pcm16.assign (a.pcm16.begin() + (long) first * a.channels, a.pcm16.begin() + (long) last * a.channels);
    else
        out.pcmFloat.assign (a.pcmFloat.begin() + (long) first * a.channels, a.pcmFloat.begin() + (long) last * a.channels);
    return out;
}

/** One take by itself, with some air around it. */
struct Alone
{
    AudioData audio;
    std::vector<Strum> strums;

    Alone (const AudioData& a, const std::vector<Strum>& all, const Part& p)
    {
        const double begins = std::max (0.0, p.from - 0.1);
        const double end = p.end < all.size() ? all[p.end].seconds - 0.05 : a.frames / a.sampleRate;
        audio = partOf (a, begins, std::min (end, p.to + 1.0));
        for (size_t s = p.first; s < p.end; ++s)
        {
            strums.push_back (all[s]);
            strums.back().seconds -= begins;
        }
    }
};

/** Whether somebody still plays when the recording ends. */
bool endsInside (const AudioData& a, const Part& last, double usualApart)
{
    const double length = a.frames / a.sampleRate;
    if (length - last.to > std::max (0.5, 1.5 * usualApart))
        return false;
    const auto level = [&] (double from, double to)
    {
        double sum = 0.0;
        const int first = std::max (0, (int) (from * a.sampleRate)), end = std::min (a.frames, (int) (to * a.sampleRate));
        for (int i = first; i < end; ++i)
            sum += std::pow (0.5 * (a.at (0, i) + a.at (a.channels - 1, i)), 2.0);
        return std::sqrt (sum / std::max (1, end - first));
    };
    return level (length - 0.05, length) > 0.1 * level (last.from, last.to);        // not 20 dB softer yet
}

struct Tempo { double bpm = 0.0; int beatsInBar = 0; };

/** Every take is counted by itself, and then they vote. One that is played loosely is easily misunderstood, but the others
    hardly ever in the same way. */
Tempo vote (const std::vector<Alone>& takes, const std::vector<size_t>& whole, double asked, const std::function<bool()>& stop)
{
    struct Vote { double bpm, weight; int beatsInBar; };
    std::vector<Vote> votes;
    const size_t step = std::max<size_t> (1, (whole.size() + mostCounted - 1) / mostCounted);
    size_t counted = 0;
    for (size_t i = 0; i < whole.size() && ! stop(); i += step, ++counted)
    {
        const std::vector<Reading> readings = findBeats (takes[whole[i]].audio, takes[whole[i]].strums, asked);
        for (size_t r = 0; r < readings.size(); ++r)
            if (const double bpm = readings[r].bpm(); bpm > 0.0)
                votes.push_back ({ bpm, r == 0 ? (readings[r].sure ? 2.0 : 1.0) : 0.25, readings[r].beatsInBar });
    }
    Tempo out;
    double most = 0.0;
    for (const Vote& v : votes)
    {
        double sum = 0.0;
        std::vector<double> same;
        for (const Vote& w : votes)
            if (w.beatsInBar == v.beatsInBar && std::abs (w.bpm / v.bpm - 1.0) < 0.04)
            {
                sum += w.weight;
                same.push_back (w.bpm);
            }
        if (sum > most)
        {
            most = sum;
            out = { middle (same), v.beatsInBar };
        }
    }
    return most >= 0.5 * (double) counted ? out : Tempo {};
}

/** How far a strum usually is from where its neighbours want it, in ms. The player's own pattern is no mistake, nor is a tempo
    that slowly drifts. */
double unevenness (const Alone& take, const Tempo& tempo)
{
    std::vector<double> off;
    if (tempo.bpm > 0.0)
    {
        const Reading r = findBeats (take.audio, take.strums, tempo.bpm).front();
        if (r.beats.size() >= 4)
        {
            const Correction c = findCorrection (take.audio, take.strums, r, 0.0);
            for (size_t i = 1; i < c.moves.size(); ++i)
            {
                const Move &a = c.moves[i - 1], &b = c.moves[i];
                off.push_back (a.place < 0 || b.place < 0 ? 0.5 * farOff : std::min (farOff, 1000.0 * std::abs ((b.to - b.from) - (a.to - a.from))));
            }
        }
    }
    if (off.empty())
        return farOff;
    double sum = 0.0;
    for (const double x : off)
        sum += x;
    return sum / (double) off.size() / 1.41421356;          // two strums make one distance
}

using Notes = std::vector<std::array<double, 12>>;

/** What sounds in the take ten times a second, each moment as loud as any other. */
Notes notesOf (const Semitones& all, const Part& p)
{
    Notes out;
    const auto& rows = all.notes();
    for (double t = p.from; t <= p.to + 0.5; t += comparedEvery)
    {
        std::array<double, 12> sum {};
        const size_t first = (size_t) (t / all.seconds()), end = std::min (rows.size(), (size_t) ((t + comparedEvery) / all.seconds()) + 1);
        for (size_t n = first; n < end; ++n)
            for (size_t i = 0; i < 12; ++i)
                sum[i] += rows[n][i];
        double length = 1.0e-9;
        for (const double x : sum)
            length += x * x;
        for (double& x : sum)
            x /= std::sqrt (length);
        out.push_back (sum);
    }
    return out;
}

/** How different two takes are when one is stretched to fit the other, 0 to 1. */
double distance (const Notes& a, const Notes& b)
{
    constexpr double detour = 0.02;             // so that a wrong chord isn't simply passed by
    const int n = (int) a.size(), m = (int) b.size(), reach = std::max (20, std::abs (n - m) + std::max (n, m) / 10);
    constexpr double far = std::numeric_limits<double>::max() / 4.0;
    std::vector<double> before ((size_t) m + 1, far), now ((size_t) m + 1, far);
    before[0] = 0.0;
    for (int i = 1; i <= n; ++i)
    {
        std::fill (now.begin(), now.end(), far);
        const int around = (int) ((double) i * m / n);
        for (int j = std::max (1, around - reach); j <= std::min (m, around + reach); ++j)
        {
            double both = 0.0;
            for (size_t k = 0; k < 12; ++k)
                both += a[(size_t) i - 1][k] * b[(size_t) j - 1][k];
            now[(size_t) j] = 1.0 - both + std::min ({ before[(size_t) j - 1], before[(size_t) j] + detour, now[(size_t) j - 1] + detour });
        }
        std::swap (before, now);
    }
    return before[(size_t) m] / std::max (n, m);
}

} // namespace

/*  1. A pause ends a take (split, findPause).
    2. Whole takes are about as long as each other. What is far shorter was broken off, or the recording began or ended in it.
    3. They vote for the tempo and the bar.
    4. The best one is whole, evenly played, and has the notes that the others have: a wrong chord can be right on the beat. */
Takes findTakes (const AudioData& audio, const std::vector<Strum>& strums, double pause, double bpm, const std::function<bool()>& asked)
{
    const auto stop = [&asked] { return asked && asked(); };
    Takes out;
    if (strums.size() < 3)
        return out;
    out.pause = pause > 0.0 ? pause : findPause (strums);
    const std::vector<Part> parts = split (strums, out.pause);
    if (parts.empty())
        return out;

    const double usual = usualLength (parts);
    std::vector<double> apart;
    for (const Part& p : parts)
        for (size_t i = p.first + 1; i < p.end; ++i)
            apart.push_back (strums[i].seconds - strums[i - 1].seconds);
    std::vector<size_t> whole;
    std::vector<Alone> alone;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const Part& p = parts[i];
        FoundTake t;
        t.from = p.from;
        t.to = p.to;
        t.until = p.end < strums.size() ? strums[p.end].seconds : audio.frames / audio.sampleRate;
        t.strums = (int) (p.end - p.first);
        using Kind = FoundTake::Kind;
        const bool isShort = p.length() < leastWhole * usual;
        if (parts.size() > 1)
            t.kind = i + 1 == parts.size() && endsInside (audio, p, middle (apart, 0.9)) ? Kind::noEnd
                   : isShort && i == 0 && p.from < atOnce ? Kind::noStart
                   : isShort ? Kind::brokenOff
                   : p.length() > mostWhole * usual ? Kind::tooLong : Kind::whole;
        if (t.kind == Kind::whole)
            whole.push_back (i);
        alone.emplace_back (audio, strums, p);
        out.all.push_back (t);
    }
    if (whole.empty())
        return out;

    const Tempo tempo = vote (alone, whole, bpm, stop);
    out.bpm = tempo.bpm;
    out.beatsInBar = tempo.beatsInBar;
    for (const size_t i : whole)
        if (! stop())
            out.all[i].unevenMs = unevenness (alone[i], tempo);

    if (whole.size() > 2 && ! stop())
    {
        const Semitones semitones (audio);
        std::vector<Notes> notes;
        for (const size_t i : whole)
            notes.push_back (notesOf (semitones, parts[i]));
        std::vector<std::vector<double>> apartFrom (whole.size());
        for (size_t i = 0; i < whole.size(); ++i)
            for (size_t j = i + 1; j < whole.size(); ++j)
            {
                const double d = distance (notes[i], notes[j]);
                apartFrom[i].push_back (d);
                apartFrom[j].push_back (d);
            }
        std::vector<double> usually;
        for (const auto& d : apartFrom)
            usually.push_back (middle (d));
        const double all = std::max (hardlyApart, middle (usually));
        for (size_t i = 0; i < whole.size(); ++i)
            out.all[whole[i]].unlike = usually[i] / all;
    }

    for (const size_t i : whole)
    {
        FoundTake& t = out.all[i];
        t.points = std::max (1.0, 100.0 - 2.0 * t.unevenMs - 60.0 * std::max (0.0, t.unlike - 1.1));
        if (out.best < 0 || t.points > out.all[(size_t) out.best].points)
            out.best = (int) i;
    }
    return out;
}

} // namespace julienne::guitar
