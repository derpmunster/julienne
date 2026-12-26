#include "ShortSounds.h"
#include "Fft.h"

#include <complex>
#include <numeric>

namespace julienne
{

namespace
{

constexpr double pi = 3.14159265358979323846;

double decibels (double power) { return 10.0 * std::log10 (power + 1.0e-13); }

/** 0 up to `from`, 1 from `to` on. */
double ramp (double x, double from, double to) { return std::clamp ((x - from) / (to - from), 0.0, 1.0); }

struct Line { double slope = 0.0, scatter = 0.0; };         // dB per second, and dB around it

Line fitLine (const float* y, int n, double seconds)
{
    if (n < 3)
        return {};
    const double middle = 0.5 * (n - 1);
    double mean = 0.0, xy = 0.0, xx = 0.0, rest = 0.0;
    for (int i = 0; i < n; ++i)
        mean += y[i] / n;
    for (int i = 0; i < n; ++i)
    {
        xy += (i - middle) * (y[i] - mean);
        xx += (i - middle) * (i - middle);
    }
    const double slope = xy / xx;
    for (int i = 0; i < n; ++i)
    {
        const double off = y[i] - mean - slope * (i - middle);
        rest += off * off / n;
    }
    return { slope / seconds, std::sqrt (rest) };
}

/** How the level goes on after an attack: a fall, and maybe a knee where something else takes over. */
struct Shape
{
    int peak = 0, knee = 0;         // positions in the curve
    bool hasKnee = false;
    double fall = 0.0;              // dB from the peak to the knee
    double rate = 0.0;              // dB per second on the way there
    double after = 0.0;             // dB per second from the knee to the end
    double scatter = 0.0;           // how far the curve strays from a straight fall, dB
    double early = 0.0;             // rate of the first half against the whole
    int swell = 0;                  // where the level begins to rise again, or the end
};

/** curve: level in dB, one value every `seconds`; the attack peaks within the first `look` seconds.
    rise: dB that can't be chance any more. */
Shape measure (const std::vector<float>& curve, double seconds, double look, double rise)
{
    const int n = (int) curve.size();
    Shape s;
    if (n < 5)
        return s;

    s.peak = (int) (std::max_element (curve.begin(), curve.begin() + std::clamp ((int) (look / seconds) + 1, 1, n)) - curve.begin());
    s.knee = s.swell = n - 1;
    if (n - s.peak < 5)
        return s;

    // The loudest that is still to come. It never rises, and beating strings don't make it wobble.
    std::vector<double> ahead ((size_t) n);
    ahead[(size_t) n - 1] = curve[(size_t) n - 1];
    for (int i = n - 2; i >= 0; --i)
        ahead[(size_t) i] = std::max ((double) curve[(size_t) i], ahead[(size_t) i + 1]);

    // Something soft that nobody took for a hit may come in later on. It has to be on time as well.
    double lowest = curve[(size_t) s.peak];
    int bottom = s.peak;
    for (int i = s.peak; i < n; ++i)
    {
        if (curve[(size_t) i] > lowest + rise)
        {
            s.swell = bottom;
            break;
        }
        if (curve[(size_t) i] < lowest)
        {
            lowest = curve[(size_t) i];
            bottom = i;
        }
    }

    // The knee is the point furthest below the straight line from the peak to the end.
    const double top = ahead[(size_t) s.peak], whole = top - ahead[(size_t) n - 1];
    double deepest = 0.0;
    int at = n - 1;
    for (int i = s.peak; i < n; ++i)
    {
        const double below = top - whole * (i - s.peak) / (n - 1 - s.peak) - ahead[(size_t) i];
        if (below > deepest)
        {
            deepest = below;
            at = i;
        }
    }
    s.hasKnee = deepest > std::max (4.0, 0.25 * whole) && at - s.peak >= 3;
    if (s.hasKnee)
        s.knee = at;

    const int length = s.knee - s.peak + 1;
    const Line line = fitLine (curve.data() + s.peak, length, seconds);
    s.fall = top - ahead[(size_t) s.knee];
    s.rate = -line.slope;
    s.scatter = line.scatter;
    s.early = -fitLine (curve.data() + s.peak, std::max (4, (length + 1) / 2), seconds).slope / std::max (5.0, s.rate);
    s.after = n - s.knee > 4 ? -fitLine (curve.data() + s.knee, n - s.knee, seconds).slope : 0.0;
    return s;
}

/** How fast a sound fades, dB per second. Rougher than a line, and hard to fool. */
struct Fade
{
    double whole = 0.0;             // the last third against the first
    double first = 0.0;             // 150 ms after the hit against 40 ms after it

    /** A piano or an electric piano loses its edge at first and then sings on. */
    double rate() const { return std::max (whole, 0.4 * first); }
};

Fade measureFade (const std::vector<float>& curve, int peak, double seconds)
{
    auto level = [&] (int from, int to)
    {
        double sum = 0.0;
        for (int i = from; i < to; ++i)
            sum += std::pow (10.0, 0.1 * curve[(size_t) i]);
        return decibels (sum / (to - from));
    };

    Fade f;
    const int n = (int) curve.size(), third = (n - peak) / 3;
    if (third < 1)
        return f;
    f.whole = (level (peak, peak + third) - level (n - third, n)) / ((n - peak - third) * seconds);

    const int a = (int) (0.020 / seconds), b = (int) (0.065 / seconds) + 1, c = (int) (0.120 / seconds), d = std::min (n, (int) (0.180 / seconds));
    f.first = d > c ? (level (a, b) - level (c, d)) / (0.5 * (c + d - a - b) * seconds) : f.whole;
    return f;
}

/** What counts as a fall, layer by layer. A string may take its time; noise that takes its time is a cymbal. */
struct Limits
{
    double look;                    // seconds
    double held, falls;             // dB per second: slower than the first is held, faster than the second is a clear fall
    double vague, clear;            // the fall in units of its scatter
    double rise;                    // dB: something new comes in
};

constexpr Limits bassLimits  { 0.050, 12.0, 30.0,  2.0, 3.5, 6.0 };
constexpr Limits bodyLimits  { 0.050, 8.0,  22.0,  2.0, 3.5, 6.0 };
constexpr Limits noiseLimits { 0.008, 60.0, 100.0, 3.0, 5.0, 8.0 };

double howSure (const Shape& s, const Limits& l, double seconds)
{
    // A note that is held first and let go later is not a pluck, unless it is over in no time.
    const double steady = std::max (ramp (s.early, 0.2, 0.5), ramp (-s.knee * seconds, -0.2, -0.12));
    return ramp (s.rate, l.held, l.falls) * ramp (s.fall / (s.scatter + 0.7), l.vague, l.clear) * steady;
}

/** A fall of a few dB can be chance. It counts in full if most sounds of the loop do the same. */
class Evidence
{
public:
    void add (double sure, double fall, double seconds)
    {
        const double weight = std::min (seconds, 0.3);
        sum += sure * weight;
        all += weight;
        entries.push_back ({ sure, fall });
    }

    double at (size_t i) const
    {
        const double common = all > 0.0 ? sum / all : 0.0;
        return entries[i].sure * std::max (ramp (entries[i].fall, 5.0, 10.0), ramp (common, 0.3, 0.6));
    }

private:
    struct Entry { double sure, fall; };
    std::vector<Entry> entries;
    double sum = 0.0, all = 0.0;
};

/** Is this a loop of struck or plucked strings, bars, keys? One such note may fade so slowly, or beat so
    much, that nothing can be said about it. All of them together leave no doubt. */
class Instrument
{
public:
    /** steady: negative if the sound was too short to tell. */
    void add (const Fade& fade, double steady, double seconds)
    {
        if (seconds < 0.08)
            return;
        wholes.push_back (fade.whole);
        firsts.push_back (fade.first);
        if (steady >= 0.0)
            likeness.push_back (steady);
    }

    /** They fade, they do so from the start, where an organ is only let go of at the end,
        and they keep their tones, which a voice or a bow does not. */
    double struck()
    {
        if (wholes.size() < 3)
            return 0.0;
        const Fade usual { median (wholes), median (firsts) };
        return ramp (usual.rate(), 5.0, 11.0) * ramp (usual.first, 0.0, 6.0) * (likeness.empty() ? 1.0 : ramp (median (likeness), 0.87, 0.91));
    }

    /** How sure a single note of such an instrument can be to fade by itself. */
    static double fades (const Fade& fade) { return ramp (fade.rate(), 2.0, 8.0); }

private:
    static double median (std::vector<double>& x)
    {
        std::nth_element (x.begin(), x.begin() + (int) x.size() / 2, x.end());
        return x[x.size() / 2];
    }

    std::vector<double> wholes, firsts, likeness;
};

/** A slow fall is only believed in a loop of struck strings. */
double believe (double rate, const Limits& l, double struck)
{
    return rate * ramp (rate, l.held + struck * (1.0 - l.held), l.falls + struck * (6.0 - l.falls));
}

/** How fast a sound falls beyond its knee, or goes on falling if it has none. */
double rateBeyond (const Shape& s, const Limits& l, double struck = 0.0)
{
    return believe (s.hasKnee ? s.after : s.rate, l, struck);
}

float nepers (double decibels) { return (float) (decibels * 0.11512925); }         // natural log, as the voices count
double perSample (double decibelsPerSecond, double sampleRate) { return decibelsPerSecond * 0.11512925 / sampleRate; }

//==============================================================================
/** Reads a tonal layer in windows, through whichever segment a position belongs to. */
class Spectrum
{
public:
    Spectrum (const TonalLayer& l, double sampleRate, double seconds, const std::vector<double>& edges)
        : layer (l), rate (sampleRate / l.step), size (std::clamp (1 << (int) std::lround (std::log2 (rate * seconds)), 32, 1024)), fft (size),
          re ((size_t) size), im ((size_t) size), scratch ((size_t) size * 2)
    {
        for (double hz : edges)
            bin.push_back (std::clamp ((int) std::lround (hz * size / rate), 1, size / 2));
    }

    int length() const noexcept { return size; }            // on the layer's grid

    /** Power per band of the samples from..from+n of one segment. */
    void measure (const TonalLayer::Segment& segment, int from, int n, float* bands)
    {
        n = std::min (n, size);
        std::fill (re.begin(), re.end(), 0.0f);
        std::fill (im.begin(), im.end(), 0.0f);
        layer.copy (segment, from, n, re.data(), im.data());
        if (n != windowed)
        {
            window.resize ((size_t) n);
            for (int i = 0; i < n; ++i)
                window[(size_t) i] = (float) ((0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / n)) * std::sqrt (1.0 / (0.375 * n * size)));
            windowed = n;
        }
        for (int i = 0; i < n; ++i)
        {
            re[(size_t) i] *= window[(size_t) i];
            im[(size_t) i] *= window[(size_t) i];
        }
        fft.forward (re.data(), im.data(), scratch.data());

        for (size_t b = 0; b + 1 < bin.size(); ++b)
        {
            float power = 0.0f;
            for (int k = bin[b]; k < std::max (bin[b + 1], bin[b] + 1); ++k)
            {
                const size_t p = (size_t) k, m = (size_t) (size - k);
                power += re[p] * re[p] + im[p] * im[p] + re[m] * re[m] + im[m] * im[m];
            }
            bands[b] = power;
        }
    }

    /** Magnitudes of the last measurement, from the first band to the last. */
    void magnitudes (std::vector<float>& out) const
    {
        for (int k = bin.front(); k < bin.back(); ++k)
        {
            const size_t p = (size_t) k, m = (size_t) (size - k);
            out.push_back (std::sqrt (re[p] * re[p] + im[p] * im[p] + re[m] * re[m] + im[m] * im[m]));
        }
    }

    /** The last measurement itself, left and right one after the other for every bin. */
    void channels (std::vector<std::complex<float>>& out) const
    {
        for (int k = bin.front(); k < bin.back(); ++k)
        {
            const size_t p = (size_t) k, m = (size_t) (size - k);
            out.push_back ({ 0.5f * (re[p] + re[m]), 0.5f * (im[p] - im[m]) });
            out.push_back ({ 0.5f * (im[p] + im[m]), 0.5f * (re[m] - re[p]) });
        }
    }

    int count() const noexcept { return bin.back() - bin.front(); }

private:
    const TonalLayer& layer;
    double rate;
    int size, windowed = 0;
    Fft fft;
    std::vector<float> re, im, scratch, window;
    std::vector<int> bin;
};

/** What a hit changes in a layer. Powers. */
struct Change
{
    bool restarts = false;
    uint16_t bands = 0;                     // those that get clearly louder
    double was = 0.0, is = 0.0, fresh = 0.0;
};

/** before, after: milliseconds to compare on either side of the hits. */
std::vector<Change> findChanges (const TonalLayer& layer, const std::vector<Anchor>& anchors, Spectrum& spectrum, int bands, double sampleRate, double before, double after)
{
    const double ms = sampleRate * 0.001 / layer.step;
    const int gap = (int) (3.0 * ms), first = (int) (after * 0.15 * ms);
    std::vector<Change> changes (anchors.size());
    size_t segment = 0;

    for (size_t i = 0; i < anchors.size(); ++i)
    {
        Change& c = changes[i];
        const int at = anchors[i].position / layer.step;
        c.restarts = segment < layer.segments.size() && layer.segments[segment].start == anchors[i].position;
        const TonalLayer::Segment& older = layer.segments[segment > 0 ? segment - 1 : 0];
        segment += c.restarts;
        const TonalLayer::Segment& now = layer.segments[segment - 1];

        float was[Piece::bands] = {}, is[Piece::bands] = {};
        if (i > 0)
            spectrum.measure (c.restarts ? older : now, at - gap - (int) (before * ms), (int) (before * ms), was);
        spectrum.measure (now, at + first, (int) (after * ms), is);

        for (int b = 0; b < bands; ++b)
        {
            c.was += was[b];
            c.is += is[b];
            c.fresh += std::max (0.0f, is[b] - 1.26f * was[b]);
            if (is[b] > 1.6f * was[b])
                c.bands |= (uint16_t) (1u << b);
        }
    }
    return changes;
}

/** Cuts a layer into pieces: at its restarts, where a hit adds something new to a sound that goes on,
    and where a new sound anywhere puts an end to it, as the next note of a melody does.
    A hat over a bass note does none of that, so the note doesn't have to wait for it. */
void cutPieces (TonalLayer& layer, const std::vector<Anchor>& anchors, const std::vector<Change>& changes, const std::vector<double>& arrives)
{
    double loudest = 0.0;
    for (size_t i = 0; i < anchors.size(); ++i)
    {
        const Change& c = changes[i];
        loudest = std::max (loudest, c.is);
        const double heard = 1.0e-4 * loudest;
        const bool joins = c.fresh > 0.1 * c.is && c.is > heard;
        const bool ends = c.is < 0.16 * c.was && c.was > heard && arrives[i] > 0.05 * c.was;
        if (! (c.restarts || joins || ends))
            continue;

        Piece piece;
        piece.start = anchors[i].position;
        piece.beat = anchors[i].beat;
        piece.restarts = c.restarts;
        piece.fresh = c.bands;
        layer.pieces.push_back (piece);
    }
}

int endOf (const TonalLayer& layer, size_t piece)
{
    return piece + 1 < layer.pieces.size() ? layer.pieces[piece + 1].start : layer.segments.back().end;
}

//==============================================================================
/** The level of a piece over time in dB, all bands together and each for itself. */
struct Course
{
    std::vector<float> total, level[Piece::bands];
};

Course follow (const TonalLayer& layer, size_t piece, Spectrum& spectrum, int bands, int hop)
{
    Course course;
    const int start = layer.pieces[piece].start / layer.step, length = (endOf (layer, piece) - layer.pieces[piece].start) / layer.step;
    const TonalLayer::Segment& segment = layer.segments[(size_t) layer.segmentAt (layer.pieces[piece].start)];

    for (int at = 0; at + spectrum.length() <= length; at += hop)
    {
        float power[Piece::bands];
        spectrum.measure (segment, start + at, spectrum.length(), power);
        double sum = 0.0;
        for (int b = 0; b < bands; ++b)
        {
            sum += power[b];
            course.level[b].push_back ((float) decibels (power[b]));
        }
        course.total.push_back ((float) decibels (sum));
    }
    return course;
}

/** How a band of a piece ends. */
struct Tail
{
    double level = -130.0;                  // dB, at the very end
    double rate = 0.0;                      // dB per second
    bool known = false, flat = false;
    bool own = false;                       // it is the long tail of a kick
};

Tail tailOf (const std::vector<float>& level, int from, double seconds)
{
    const int n = (int) level.size() - from;
    if (n < 5)
        return {};
    Tail tail;
    const Line line = fitLine (level.data() + from, n, seconds);
    double mean = 0.0;
    for (int i = 0; i < n; ++i)
        mean += level[(size_t) (from + i)] / n;
    tail.rate = -line.slope;
    tail.level = mean - 0.5 * (n - 1) * seconds * tail.rate;
    tail.known = true;
    tail.flat = tail.rate * std::max (0.05, (n - 1) * seconds) < 3.0;       // dB. In a few milliseconds nothing falls far
    return tail;
}

using Tails = std::array<Tail, Piece::bands>;

/** The level of what lies under a piece in one band: a held note, the room. The pieces nearby that end
    flat show it. The louder of the two next ones counts, because a hole is worse than a long tail. */
double groundAt (const std::vector<Piece>& pieces, const std::vector<Tails>& tails, size_t piece, size_t band, double reach)
{
    double ground = -130.0;
    for (int direction : { -1, 1 })
        for (int q = (int) piece; q >= 0 && q < (int) tails.size() && std::abs (pieces[(size_t) q].start - pieces[piece].start) < reach; q += direction)
            if (const Tail& tail = tails[(size_t) q][band]; tail.known && tail.flat)
            {
                ground = std::max (ground, tail.level - (tail.own ? 12.0 : 0.0));
                break;
            }
    return ground;
}

/** Where a falling curve has come down to the ground: from there on it is the sound underneath. */
int touchdown (const std::vector<float>& level, int from, double ground)
{
    int i = from;
    while (i + 1 < (int) level.size() && level[(size_t) i] > ground + 1.5)
        ++i;
    return i;
}

//==============================================================================
/** How the pitch of a bass sound moves, from one rising zero crossing to the next. */
struct Pitch
{
    double start = 0.0, settled = 0.0;      // Hz
    int length = 0;                         // source samples until it has settled
};

Pitch followPitch (const TonalLayer& layer, const TonalLayer::Segment& segment, int start, int end, double sampleRate)
{
    const int from = start / layer.step, n = std::min ((end - start) / layer.step, (int) (0.4 * sampleRate / layer.step));
    if (n < 8)
        return {};
    std::vector<float> left ((size_t) n), right ((size_t) n);
    layer.copy (segment, from, n, left.data(), right.data());

    struct Period { double at, hz, level; };
    std::vector<Period> periods;
    double last = -1.0, energy = 0.0, loudest = 0.0;
    for (int i = 1; i < n; ++i)
    {
        const double a = left[(size_t) i - 1] + right[(size_t) i - 1], b = left[(size_t) i] + right[(size_t) i];
        energy += b * b;
        if (a < 0.0 && b >= 0.0)
        {
            const double at = i - 1 + a / (a - b);
            if (last >= 0.0)
            {
                periods.push_back ({ 0.5 * (at + last), sampleRate / layer.step / (at - last), std::sqrt (energy / (at - last)) });
                loudest = std::max (loudest, periods.back().level);
            }
            last = at;
            energy = 0.0;
        }
    }
    while (! periods.empty() && periods.back().level < 0.2 * loudest)       // the tail may be anything
        periods.pop_back();
    if (periods.size() < 3)
        return periods.empty() ? Pitch {} : Pitch { periods.front().hz, periods.back().hz, 0 };

    // Where it ends up: the median of the last third.
    std::vector<double> late;
    for (size_t i = periods.size() - std::max<size_t> (2, periods.size() / 3); i < periods.size(); ++i)
        late.push_back (periods[i].hz);
    std::nth_element (late.begin(), late.begin() + (int) late.size() / 2, late.end());

    Pitch out { periods.front().hz, late[late.size() / 2], 0 };
    for (const Period& p : periods)
        if (p.hz > 1.06 * out.settled)
            out.length = (int) (p.at * layer.step);
        else
            break;
    return out;
}

/** Level of a bass sound every 5 ms, over windows long enough to hold a whole wave. */
constexpr double bassStep = 0.005;

std::vector<float> bassLevel (const TonalLayer& layer, int start, int end, double sampleRate)
{
    const double rate = sampleRate / layer.step;
    const int n = (end - start) / layer.step, half = std::max (2, (int) (0.010 * rate));
    std::vector<float> left ((size_t) n), right ((size_t) n), out;
    layer.copy (layer.segments[(size_t) layer.segmentAt (start)], start / layer.step, n, left.data(), right.data());

    for (int k = 0; (int) (k * bassStep * rate) < n; ++k)
    {
        const int at = (int) (k * bassStep * rate);
        double sum = 0.0, weight = 0.0;
        for (int i = std::max (0, at - half); i <= std::min (n - 1, at + half); ++i)
        {
            const double x = (double) (i - at) / (half + 1), w = 1.0 - x * x;
            sum += w * (left[(size_t) i] * left[(size_t) i] + right[(size_t) i] * right[(size_t) i]);
            weight += w;
        }
        out.push_back ((float) decibels (sum / weight));
    }
    return out;
}

/** What one layer says about a sound. */
struct Verdict
{
    float sure = 0.0f;                      // that it is a kick, a pluck, a drum
    float level = -130.0f;                  // dB, where it is loudest
};

std::vector<Verdict> measureBass (TonalLayer& layer, Spectrum& spectrum, double sampleRate, double struck)
{
    struct Sounding
    {
        Shape shape;
        Pitch pitch;
        Fade fade;
        std::vector<float> level;           // all of it, every bassStep
        float top = -130.0f;
        double dives = 0.0;                 // how sure it is that the pitch drops...
        double drops = 0.0;                 // ...and the level with it
        bool deep = false;
    };
    std::vector<Sounding> sounds;
    std::vector<Tails> tails;               // two bands: below and above 100 Hz
    Evidence evidence;
    float loudest = -130.0f;
    const int hop = spectrum.length() / 8;
    const double hopSeconds = hop * layer.step / sampleRate, middle = 0.5 * spectrum.length() * layer.step / sampleRate;

    for (size_t p = 0; p < layer.pieces.size(); ++p)
    {
        const Piece& piece = layer.pieces[p];
        const int end = endOf (layer, p);
        Sounding s;
        s.level = bassLevel (layer, piece.start, end, sampleRate);
        s.shape = measure (s.level, bassStep, bassLimits.look, bassLimits.rise);
        s.fade = measureFade (s.level, s.shape.peak, bassStep);
        s.top = s.level.empty() ? -130.0f : s.level[(size_t) s.shape.peak];
        loudest = std::max (loudest, s.top);
        evidence.add (howSure (s.shape, bassLimits, bassStep), s.shape.fall, (end - piece.start) / sampleRate);

        // A drum skin gives a pitch that drops while the level falls. It may ring for as long as it likes.
        s.pitch = followPitch (layer, layer.segments[(size_t) layer.segmentAt (piece.start)], piece.start, end, sampleRate);
        const bool low = s.pitch.settled > 20.0 && s.pitch.settled < 130.0;
        if (low)
            s.dives = ramp (s.pitch.start / s.pitch.settled, 1.12, 1.3);
        s.drops = s.dives * ramp (s.shape.rate, 0.0, 6.0);

        const Course course = follow (layer, p, spectrum, 2, hop);
        const int frames = (int) course.total.size(), least = std::max (5, (int) (0.1 / hopSeconds));
        const int from = std::clamp (s.shape.hasKnee ? (int) ((s.shape.knee * bassStep - middle) / hopSeconds) : frames / 2, 0, std::max (0, frames - least));

        // Most of a kick is below 100 Hz, whatever its tail and the drums around it do to the pitch.
        s.deep = low || (frames > 0 && course.level[0][0] > course.level[1][0]);

        Tails tail;
        for (size_t b = 0; b < 2; ++b)
        {
            tail[b] = tailOf (course.level[b], from, hopSeconds);

            // A long 808 is not something that lies under the kicks. It is one, and so is what rings on of it.
            const bool kick = low && s.pitch.start > 1.35 * s.pitch.settled && ! s.shape.hasKnee && b == (s.pitch.settled < 100.0 ? 0 : 1) && tail[b].level > s.top - 8.0;
            const bool older = ! piece.restarts && p > 0 && tails[p - 1][b].own && tail[b].level > tails[p - 1][b].level - 8.0;
            tail[b].own = kick || older;
        }
        tails.push_back (tail);
        sounds.push_back (std::move (s));
    }

    std::vector<Verdict> kicks;
    for (size_t p = 0; p < layer.pieces.size(); ++p)
    {
        Piece& piece = layer.pieces[p];
        const Sounding& s = sounds[p];
        const double falls = std::max (evidence.at (p), struck * Instrument::fades (s.fade)), sure = std::max (falls, s.drops);
        const bool named = s.deep && s.top > loudest - 30.0f;
        kicks.push_back ({ named ? (float) std::max (s.drops, falls * ramp (s.shape.rate, 40.0, 80.0)) : 0.0f, s.top });

        double ground[2], power = 0.0;
        for (size_t b = 0; b < 2; ++b)
        {
            ground[b] = groundAt (layer.pieces, tails, p, b, 2.0 * sampleRate);
            power += std::pow (10.0, 0.1 * ground[b]);
        }

        // At its own speed until something else takes over, or the pitch has come down. An 808 that the
        // next one cuts off may not have begun to fade, but its pitch has dropped.
        const double room = endOf (layer, p) - piece.start;
        const int over = std::min ({ s.shape.knee, s.shape.swell, touchdown (s.level, s.shape.peak, decibels (power) - 60.0 * struck) });
        const double length = std::max ((double) s.pitch.length, std::min (0.85 * room, over * bassStep * sampleRate));
        piece.length = (int) std::max (sure * std::min (length, room), s.dives * std::min ((double) s.pitch.length, room));

        for (size_t t = 0; t < Piece::bands; ++t)
        {
            const size_t b = t < 4 ? 0 : 1;
            const Tail& tail = tails[p][b];
            double after = tail.known ? tail.rate : s.shape.hasKnee ? s.shape.after : s.shape.rate;
            if (! s.shape.hasKnee && tail.level >= tails[p][1 - b].level && room < 0.2 * sampleRate)
                after = std::max (after, s.shape.rate);         // the finer curve sees better how a short sound falls
            const double rate = s.drops > falls && ! s.shape.hasKnee ? std::max (0.0, after) : believe (after, bassLimits, struck);
            piece.fall[t] = (float) perSample (sure * rate, sampleRate);
            piece.most[t] = nepers (std::clamp ((tail.known ? tail.level : s.top - s.shape.fall) - ground[b], 0.0, 60.0));
        }
    }
    return kicks;
}

/** Strings, bars and skins keep their tones where they are while they fade. A voice does not.
    alike: how alike the spectra are 70 ms apart, 0..1, or -1 if the sound is too short to tell.
    tones: 1 if every bin keeps its frequency, as tones do. In a wash of reverb it wanders: around 0. -2 if too short. */
struct Steady { double alike = -1.0, tones = -2.0; };

Steady steadiness (const TonalLayer& layer, const Piece& piece, int length, double sampleRate, Spectrum& fine)
{
    const int size = fine.length(), hop = size / 4, apart = std::max (1, (int) std::lround (0.070 * sampleRate / layer.step / hop));
    const TonalLayer::Segment& segment = layer.segments[(size_t) layer.segmentAt (piece.start)];
    std::vector<float> all;
    std::vector<std::complex<float>> spectra;
    float bands[Piece::bands];
    int frames = 0;
    for (int at = 0; at + size <= length / layer.step; at += hop, ++frames)
    {
        fine.measure (segment, piece.start / layer.step + at, size, bands);
        fine.magnitudes (all);
        fine.channels (spectra);
    }

    double alike = 0.0, weight = 1.0e-20;
    const int n = fine.count();
    for (int f = 0; f + apart < frames; ++f)
    {
        const float *x = all.data() + (size_t) f * (size_t) n, *y = x + (size_t) apart * (size_t) n;
        float xy = 0.0f, xx = 1.0e-20f, yy = 1.0e-20f;
        for (int k = 0; k < n; ++k)
        {
            xy += x[k] * y[k];
            xx += x[k] * x[k];
            yy += y[k] * y[k];
        }
        alike += xx * (xy / std::sqrt (xx * yy));
        weight += xx;
    }

    // How far a bin turns in half a window, against how far it turns in the next half.
    double same = 0.0, turns = 1.0e-20;
    const size_t bins = 2 * (size_t) n;
    for (int f = 1; f + 4 < frames; ++f)                    // the first window has the attack in it
        for (size_t k = 0; k < bins; ++k)
        {
            const std::complex<float> a = spectra[(size_t) f * bins + k], b = spectra[(size_t) (f + 2) * bins + k], c = spectra[(size_t) (f + 4) * bins + k];
            const std::complex<float> turn = (c * std::conj (b)) * std::conj (b * std::conj (a));
            const float size4 = std::abs (turn);
            if (size4 > 1.0e-24f)
            {
                const double w = std::sqrt (size4);
                same += w * turn.real() / size4;
                turns += w;
            }
        }
    return { frames > apart ? alike / weight : -1.0, frames > 5 ? same / turns : -2.0 };
}

/** For each piece of the body, what tells a wash from a held note. */
struct Texture
{
    double tones = -2.0;                    // see Steady
    double fall = 0.0, rate = 0.0;          // dB from the first third to the last, and per second
    int swell = 0;                          // source samples until something else comes in
};

/** struck comes back as how sure it is that this is a loop of struck or plucked strings. */
std::vector<Verdict> measureBody (TonalLayer& layer, Spectrum& spectrum, Spectrum& fine, double sampleRate, double& struck, std::vector<Texture>& textures)
{
    const int size = spectrum.length(), hop = size / 4;
    const double seconds = hop * layer.step / sampleRate, middle = 0.5 * size * layer.step;      // the first window is centred there

    struct Sounding
    {
        std::vector<float> level;           // all bands together
        Shape shape;
        Fade fade;
        double steady = 1.0;
    };
    std::vector<Sounding> sounds;
    std::vector<Tails> tails;
    Evidence evidence;
    Instrument instrument;

    for (size_t p = 0; p < layer.pieces.size(); ++p)
    {
        const Piece& piece = layer.pieces[p];
        const int length = endOf (layer, p) - piece.start;
        Course course = follow (layer, p, spectrum, Piece::bands, hop);
        Sounding s;
        s.shape = measure (course.total, seconds, bodyLimits.look, bodyLimits.rise);
        s.fade = measureFade (course.total, s.shape.peak, seconds);
        const double lasts = middle + s.shape.knee * seconds * sampleRate;
        s.steady = steadiness (layer, piece, (int) lasts, sampleRate, fine).alike;

        Texture texture;
        texture.tones = steadiness (layer, piece, length, sampleRate, fine).tones;
        const int points = (int) course.total.size(), third = points / 3;
        if (third > 0)
        {
            auto mean = [&] (int from) { return std::accumulate (course.total.begin() + from, course.total.begin() + from + third, 0.0) / third; };
            texture.fall = mean (0) - mean (points - third);
            texture.rate = texture.fall / ((points - third) * seconds);
        }
        const Shape louder = measure (course.total, seconds, bodyLimits.look, 14.0);      // a wash goes up and down by itself
        texture.swell = louder.swell + 1 < points && points >= 5 ? (int) (louder.swell * seconds * sampleRate) : length;
        textures.push_back (texture);

        // Over in no time, or keeping its tones.
        const double slow = s.steady < 0.0 ? 0.0 : ramp (lasts / sampleRate, 0.12, 0.22) * ramp (-s.shape.rate, -110.0, -60.0);
        const double sure = howSure (s.shape, bodyLimits, seconds) * (1.0 - slow * (1.0 - ramp (s.steady, 0.86, 0.92)));
        evidence.add (sure, s.shape.fall, length / sampleRate);
        instrument.add (s.fade, s.steady, length / sampleRate);

        const int frames = (int) course.total.size(), least = std::max (5, (int) (0.1 / seconds));
        const int from = std::clamp (s.shape.hasKnee ? s.shape.knee : (s.shape.peak + frames) / 2, 0, std::max (0, frames - least));
        Tails tail;
        for (size_t b = 0; b < Piece::bands; ++b)
            tail[b] = tailOf (course.level[b], from, seconds);
        tails.push_back (tail);
        s.level = std::move (course.total);
        sounds.push_back (std::move (s));
    }
    struck = instrument.struck();

    std::vector<Verdict> plucks;
    for (size_t p = 0; p < layer.pieces.size(); ++p)
    {
        Piece& piece = layer.pieces[p];
        const Sounding& s = sounds[p];
        const double sure = std::max (evidence.at (p), struck * Instrument::fades (s.fade) * (s.steady < 0.0 ? 1.0 : ramp (s.steady, 0.78, 0.88)));
        plucks.push_back ({ (float) sure, s.level.empty() ? -130.0f : s.level[(size_t) s.shape.peak] });
        if (sure <= 0.0)
            continue;

        const double room = endOf (layer, p) - piece.start;
        piece.length = (int) (sure * std::min (0.85 * room, middle + std::min (s.shape.knee, s.shape.swell) * seconds * sampleRate));

        // Every band goes on falling as it did last. One that a held note keeps up stays where it is.
        const double whole = rateBeyond (s.shape, bodyLimits, struck);
        for (size_t b = 0; b < Piece::bands; ++b)
        {
            const Tail& tail = tails[p][b];
            double rate = whole;
            if (tail.known && tail.level > s.level.back() - 40.0)
                rate = believe (std::min (tail.rate, 2.0 * std::max (whole, bodyLimits.falls)), bodyLimits, struck);
            piece.fall[b] = (float) perSample (sure * std::max (0.0, rate), sampleRate);
            piece.most[b] = nepers (std::clamp (tail.level - groundAt (layer.pieces, tails, p, b, 2.0 * sampleRate), 0.0, 60.0));
        }
    }
    return plucks;
}

constexpr double flatPower = 1.6777e7;                                  // the flattened noise is 4096 loud

/** The noise that a hit brings in: the first 12 ms against the 12 ms before it. */
double freshNoise (const NoiseLayer& layer, int anchor, double sampleRate)
{
    auto power = [&] (int a, bool end)
    {
        const float* level = layer.level.data();
        const int from = layer.firstLevel[(size_t) a], to = layer.firstLevel[(size_t) a + 1];
        const int n = std::clamp ((int) (0.012 * sampleRate / layer.cell), 1, std::max (1, to - from));
        double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const float x = level[end ? to - 1 - i : from + i];
            sum += (double) x * x;
        }
        return sum / n * flatPower * layer.channels;
    };
    return std::max (0.0, power (anchor, false) - (anchor > 0 ? 1.26 * power (anchor - 1, true) : 0.0));
}

std::vector<Verdict> measureNoise (NoiseLayer& layer, std::vector<int>& swells, const std::vector<Anchor>& anchors, int frames, double sampleRate)
{
    constexpr int skip = 4;
    const double seconds = skip * layer.cell / sampleRate;
    std::vector<Verdict> drums;
    std::vector<Tails> tails;
    std::vector<float> curve;

    for (size_t a = 0; a < anchors.size(); ++a)
    {
        Piece piece;
        piece.start = anchors[a].position;
        piece.beat = anchors[a].beat;
        const int end = a + 1 < anchors.size() ? anchors[a + 1].position : frames;
        const float* level = layer.level.data() + layer.firstLevel[a];

        // The last moment before the next hit may already belong to it.
        const int cells = std::max (0, (int) ((end - piece.start - 0.012 * sampleRate) / layer.cell));
        curve.clear();
        for (int i = 0; i < cells; i += skip)
            curve.push_back ((float) decibels ((double) level[i] * level[i] * flatPower * layer.channels));

        const Shape shape = measure (curve, seconds, noiseLimits.look, noiseLimits.rise);
        const double sure = howSure (shape, noiseLimits, seconds);
        piece.length = (int) (sure * std::min (shape.knee, shape.swell) * seconds * sampleRate);
        piece.fall[0] = (float) perSample (sure * rateBeyond (shape, noiseLimits), sampleRate);
        layer.pieces.push_back (piece);
        swells.push_back (shape.swell + 1 < (int) curve.size() && curve.size() >= 5 ? (int) (shape.swell * seconds * sampleRate) : end - piece.start);

        const int points = (int) curve.size(), least = std::max (5, (int) (0.05 / seconds));
        Tails tail;
        tail[0] = tailOf (curve, std::clamp (shape.hasKnee ? shape.knee : (shape.peak + points) / 2, 0, std::max (0, points - least)), seconds);
        tails.push_back (tail);
        drums.push_back ({ (float) sure, curve.empty() ? -130.0f : *std::max_element (curve.begin(), curve.begin() + std::min<int> ((int) curve.size(), 8)) });
    }

    for (size_t a = 0; a < anchors.size(); ++a)
        layer.ground.push_back ((float) std::sqrt (std::pow (10.0, 0.1 * groundAt (layer.pieces, tails, a, 0, 2.0 * sampleRate)) / (flatPower * layer.channels)));
    return drums;
}

/** Drums in a room, or with any other effect that leaves a wash behind. A producer wants to hear the hits of a slower
    loop, and not a longer room: the wash keeps its own time, and when the slower song leaves more of it than there is,
    it fades away. Whatever has a pitch and stays is left to stretch, and so is everything in the bass: a note is worth more.

    One hit says little, so the loop decides: nearly nothing in it keeps a frequency, and it falls after every hit. In such a
    loop the doubt about a single sound counts for the dry side. Only one that clearly sings is left alone.

    Returns whether the loop is one long wash, see WashPlayer. */
bool dryTails (Layers& layers, const std::vector<Texture>& textures, const std::vector<int>& swells, double sampleRate)
{
    std::vector<double> tones, rates;
    for (const Texture& t : textures)
        if (t.tones > -1.5)
        {
            tones.push_back (t.tones);
            rates.push_back (t.rate);
        }
    if (tones.size() < 4)
        return false;
    auto median = [] (std::vector<double>& x)
    {
        std::nth_element (x.begin(), x.begin() + (int) x.size() / 2, x.end());
        return x[x.size() / 2];
    };

    // The noise says best whether a sound dies away between the hits: a tone may well stand still in it.
    std::vector<double> dies;
    for (size_t a = 0; a < layers.anchors.size(); ++a)
    {
        const float* run = layers.noise.level.data() + layers.noise.firstLevel[a];
        const int cells = layers.noise.firstLevel[a + 1] - layers.noise.firstLevel[a] - (int) (0.012 * sampleRate / layers.noise.cell), third = cells / 3;
        if (cells * layers.noise.cell < 0.06 * sampleRate)
            continue;
        double first = 0.0, last = 0.0;
        for (int i = 0; i < third; ++i)
        {
            first += (double) run[i] * run[i];
            last += (double) run[cells - 1 - i] * run[cells - 1 - i];
        }
        dies.push_back (decibels (first / third) - decibels (last / third));
    }
    if (dies.empty())
        return false;
    const double drums = ramp (-median (tones), -0.62, -0.52) * ramp (median (dies), 1.5, 3.3);

    // Hardly softer at the end than after the hit: that is no tail any more but one wash. Clearly without pitch, though:
    // chords and strings don't die away either.
    const bool wash = median (tones) < 0.45 && median (dies) > 0.8 && median (dies) < 6.0;
    if (drums <= 0.0)
        return wash;
    const double rate = std::clamp (median (rates), 20.0, 60.0);

    const int finish = layers.bass.segments.back().end;
    // At its own speed for nearly all of the way: the last bit takes up the time that a slower song adds. By then it is
    // quiet, and it fades like the loop does, faster the longer it has to last. So it neither stops dead nor hangs on.
    auto dry = [&] (Piece& p, int end, int swell, double sure)
    {
        const double length = std::min ((double) swell, 0.9 * (end - p.start));
        p.length = std::max (p.length, (int) (sure * length));
        if (swell < length + 1.0)       // something quieter still comes in there, and a fade would take it away
            return;
        for (size_t b = 0; b < Piece::bands; ++b)
        {
            p.fall[b] = std::max (p.fall[b], (float) perSample (sure * rate, sampleRate));
            p.most[b] += (float) sure * (nepers (60.0) - p.most[b]);
        }
        p.hurry = (float) (sure * 6.0 / sampleRate);
    };

    for (size_t a = 0; a < layers.anchors.size(); ++a)
    {
        dry (layers.noise.pieces[a], a + 1 < layers.anchors.size() ? layers.anchors[a + 1].position : finish, swells[a], drums);
        layers.noise.ground[a] *= (float) (1.0 - drums);
    }
    size_t a = 0;
    for (size_t p = 0; p < layers.body.pieces.size(); ++p)
    {
        Piece& piece = layers.body.pieces[p];
        while (a + 1 < layers.anchors.size() && layers.anchors[a].position < piece.start)
            ++a;
        const Texture& t = textures[p];
        const double sings = t.tones < -1.5 ? 0.0 : ramp (t.tones, 0.60, 0.85) * ramp (-t.fall, -6.0, -3.0);
        dry (piece, endOf (layers.body, p), std::min (t.swell, swells[a]), drums * (1.0 - sings));
    }
    return wash;
}

} // namespace

//==============================================================================
bool findShortSounds (Layers& layers, double sampleRate)
{
    std::vector<double> thirds;
    for (int b = 0; b <= Piece::bands; ++b)
        thirds.push_back (200.0 * std::exp2 (b / 3.0));

    Spectrum low (layers.bass, sampleRate, 0.093, { 20.0, 60.0, 100.0, 150.0, 220.0 }), deep (layers.bass, sampleRate, 0.0464, { 20.0, 100.0, 220.0 });
    Spectrum mid (layers.body, sampleRate, 0.0232, thirds), fine (layers.body, sampleRate, 0.0464, thirds);

    const std::vector<Change> below = findChanges (layers.bass, layers.anchors, low, 4, sampleRate, 57.0, 57.0);
    const std::vector<Change> above = findChanges (layers.body, layers.anchors, mid, Piece::bands, sampleRate, 23.0, 23.0);
    std::vector<double> arrives;                // the power that each hit brings in, all layers together
    for (size_t i = 0; i < layers.anchors.size(); ++i)
        arrives.push_back (below[i].fresh + above[i].fresh + freshNoise (layers.noise, (int) i, sampleRate));
    cutPieces (layers.bass, layers.anchors, below, arrives);
    cutPieces (layers.body, layers.anchors, above, arrives);

    double struck = 0.0;
    std::vector<Texture> textures;
    std::vector<int> swells;
    const std::vector<Verdict> plucks = measureBody (layers.body, mid, fine, sampleRate, struck, textures);
    const std::vector<Verdict> kicks = measureBass (layers.bass, deep, sampleRate, struck);
    const std::vector<Verdict> drums = measureNoise (layers.noise, swells, layers.anchors, layers.bass.segments.back().end, sampleRate);

    const bool wash = dryTails (layers, textures, swells, sampleRate);

    // What to call it: the loudest layer has the say. The bass of a kick doesn't have to be the
    // loudest, because most of a kick's click is somewhere else.
    size_t b = 0, m = 0;
    bool jumped = false;
    for (size_t a = 0; a < layers.anchors.size(); ++a)
    {
        Anchor& hit = layers.anchors[a];
        while (b + 1 < layers.bass.pieces.size() && layers.bass.pieces[b + 1].start <= hit.position) ++b;
        while (m + 1 < layers.body.pieces.size() && layers.body.pieces[m + 1].start <= hit.position) ++m;
        const Verdict kick  = layers.bass.pieces[b].start == hit.position ? kicks[b] : Verdict {};
        const Verdict pluck = layers.body.pieces[m].start == hit.position ? plucks[m] : Verdict {};
        const Verdict drum  = drums[a];

        // The low end may have jumped up with the beater or the hat a moment before.
        const bool paired = a > 0 && hit.position - layers.anchors[a - 1].position < 0.045 * sampleRate;
        const bool jumps = below[a].fresh > 0.3 * below[a].is || (paired && jumped);
        jumped = jumps;
        if (jumps && kick.sure >= 0.5f && kick.level > std::max (pluck.level, drum.level) - 15.0f)
            hit.sound = Sound::kick, hit.sure = kick.sure;
        else if (const Verdict& louder = pluck.level > drum.level ? pluck : drum; louder.sure > 0.0f)
            hit.sound = pluck.level > drum.level ? Sound::pluck : Sound::drum, hit.sure = louder.sure;
    }
    return wash;
}

} // namespace julienne
