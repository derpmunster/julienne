#include "Corrected.h"

#include "../engine/HitDetector.h"

#include <array>

namespace julienne::guitar
{

namespace
{

constexpr double pi = 3.14159265358979;
constexpr double early = 0.003;             // seconds: a strum is cut a little before it begins
constexpr double shortest = 0.030;          // seconds between two cuts
constexpr double attackLasts = 0.024;       // seconds after the cut in which nothing is joined
constexpr double slack = 0.001;             // seconds: nobody hears a strum this far from its place, so no join is worth it
constexpr double reach = 0.080;             // seconds that a piece may go back further than it has to, to find a better match
constexpr double farthest = 0.5;              // seconds before the end of a piece: no need to look at more of a long one
constexpr long coarse = 2;                  // steps between the distances that are tried. The best one is made exact afterwards
constexpr double leveling = 0.006;          // seconds for a change of loudness, ending where the strum begins, up to 0.6.0
constexpr double softLeveling = 0.020;      // and now. In a note that rings on, a faster one is a thump
constexpr double loudestOfAll = 0.98;       // full scale is 1. A recording that is louder than this stays as loud as it is
constexpr double strokeAgain = 1.2;         // how heard it is when a stroke comes twice,
constexpr double strokeLost = 0.4;          // or when it goes missing. A join between unlike sounds is about 1
constexpr double splitHz = 500.0;
constexpr std::array fades { 0.060, 0.040, 0.020, 0.010 };                  // seconds
constexpr std::array hiddenFades { 0.007, 0.015, 0.030 };

/** A short crossfade between things that differ is heard as a stroke of its own. */
double abruptness (double seconds)
{
    return seconds > 0.05 ? 0.9 : seconds > 0.03 ? 1.0 : seconds > 0.014 ? 2.0 : 5.0;
}

double between (const std::vector<double>& sums, long from, long to)
{
    const long last = (long) sums.size() - 1;
    return sums[(size_t) std::clamp (to, 0l, last)] - sums[(size_t) std::clamp (from, 0l, last)];
}

double decibels (double a, double b)
{
    return std::abs (10.0 * std::log10 ((a + 1.0e-12) / (b + 1.0e-12)));
}

/** Two one-pole lowpasses in a row. */
struct Lowpass
{
    double amount, once = 0.0, twice = 0.0;

    Lowpass (double hz, double rate) : amount (1.0 - std::exp (-2.0 * pi * hz / rate)) {}

    double operator() (double x) noexcept
    {
        once += amount * (x - once);
        return twice += amount * (once - twice);
    }
};

/** How heard a difference is, from how alike the low and the high part are and how loud each of them is. */
double difference (double lowAlike, double highAlike, double lowPower, double highPower)
{
    const double low = std::sqrt (lowPower), high = 2.0 * std::sqrt (highPower);    // the ear is less sensitive to lows
    return (low * (1.0 - lowAlike) + high * (1.0 - highAlike)) / (low + high + 1.0e-12);
}

/** Something to play: sample n of the result is sample n + shift of the sound. */
struct Side
{
    const AudioData& audio;
    long shift;

    float at (int channel, long n) const noexcept { return audio.at (channel, (int) (n + shift)); }
};

constexpr double settling = 0.004;          // seconds that the filters need before a crossfade

/** Measures at full rate how alike two sounds are during a crossfade from one to the other. */
Join compare (const Side& before, const Side& after, long at, long fade)
{
    Join out { at, fade, after.shift };
    const double rate = before.audio.sampleRate;
    Lowpass lowA (splitHz, rate), lowB (splitHz, rate);
    double low = 0.0, high = 0.0, la2 = 1.0e-12, lb2 = 1.0e-12, ha2 = 1.0e-12, hb2 = 1.0e-12;
    for (long n = at - std::lround (settling * rate); n < at + fade; ++n)
    {
        const double a = before.at (0, n) + before.at (1, n), b = after.at (0, n) + after.at (1, n);
        const double la = lowA (a), lb = lowB (b), ha = a - la, hb = b - lb;
        if (n < at)
            continue;
        low += la * lb;
        high += ha * hb;
        la2 += la * la;
        lb2 += lb * lb;
        ha2 += ha * ha;
        hb2 += hb * hb;
    }
    // Sides that cancel each other are only made up for in part.
    out.low = (float) std::clamp (low / std::sqrt (la2 * lb2), -0.5, 1.0);
    out.high = (float) std::clamp (high / std::sqrt (ha2 * hb2), -0.5, 1.0);
    return out;
}

/** Low and high are faded on their own: what matches keeps its loudness, and so does what doesn't. */
void crossfade (AudioData& out, const Side& before, const Side& after, const Join& j)
{
    const double rate = out.sampleRate;
    for (int c = 0; c < out.channels; ++c)
    {
        Lowpass lowBefore (splitHz, rate), lowAfter (splitHz, rate);
        for (long n = j.at - std::lround (settling * rate); n < j.at; ++n)
        {
            lowBefore (before.at (c, n));
            lowAfter (after.at (c, n));
        }
        for (long k = 0; k < j.fade; ++k)
        {
            const long n = j.at + k;
            const double a = before.at (c, n), b = after.at (c, n), lowA = lowBefore (a), lowB = lowAfter (b);
            const double in = 0.5 - 0.5 * std::cos (pi * ((double) k + 0.5) / (double) j.fade), old = 1.0 - in;
            auto steady = [&] (double alike) { return 1.0 / std::sqrt (in * in + old * old + 2.0 * alike * in * old); };
            out.pcmFloat[(size_t) n * (size_t) out.channels + (size_t) c] = (float) (steady (j.low) * (old * lowA + in * lowB) + steady (j.high) * (old * (a - lowA) + in * (b - lowB)));
        }
    }
}

void copy (AudioData& out, const Side& side, long from, long to)
{
    for (long n = from; n < to; ++n)
        for (int c = 0; c < out.channels; ++c)
            out.pcmFloat[(size_t) n * (size_t) out.channels + (size_t) c] = side.at (c, n);
}

void level (AudioData& audio, const std::vector<Level>& levels, double seconds)
{
    const double glide = std::round (seconds * audio.sampleRate);
    double before = 1.0;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        const Level& l = levels[i];
        const long end = i + 1 < levels.size() ? levels[i + 1].at : audio.frames;
        for (long n = std::max (0l, l.at); n < end; ++n)
        {
            const double in = 0.5 - 0.5 * std::cos (pi * std::min (1.0, (double) (n - l.at) / glide));
            for (int c = 0; c < audio.channels; ++c)
                audio.pcmFloat[(size_t) n * (size_t) audio.channels + (size_t) c] *= (float) (before + in * (l.gain - before));
        }
        before = l.gain;
    }
}

float peakOf (const AudioData& audio, long from, long to)
{
    float out = 0.0f;
    for (long n = std::max (0l, from); n < std::min<long> (to, audio.frames); ++n)
        for (int c = 0; c < audio.channels; ++c)
            out = std::max (out, std::abs (audio.at (c, (int) n)));
    return out;
}

/** What no sample of the result may exceed: full scale, or the recording's own peak if that is higher. */
float loudestFor (const AudioData& audio)
{
    return std::max ((float) loudestOfAll, peakOf (audio, 0, audio.frames));
}

/** A strum is only raised as far as there is room for its peak. */
float roomFor (float gain, float peak, float loudest)
{
    return gain > 1.0f && gain * peak > loudest ? std::max (1.0f, loudest / peak) : gain;
}

/** Turns down the few milliseconds around a peak that is still too high, because two sounds met in it. */
void keepBelow (AudioData& audio, float loudest)
{
    const long block = std::max (1l, std::lround (0.001 * audio.sampleRate)), blocks = (audio.frames + block - 1) / block;
    constexpr long reaches = 4;
    std::vector<float> gains ((size_t) blocks, 1.0f);
    bool fine = true;
    for (long b = 0; b < blocks; ++b)
        if (const float peak = peakOf (audio, b * block, (b + 1) * block); peak > loudest)
        {
            fine = false;
            for (long k = std::max (0l, b - reaches); k <= std::min (blocks - 1, b + reaches); ++k)
                gains[(size_t) k] = std::min (gains[(size_t) k], loudest / peak);
        }
    if (fine)
        return;
    // The middle of as many as were turned down is never above what the peak needs, also on the way between two blocks.
    std::vector<float> smooth ((size_t) blocks + 1, 1.0f);
    for (long b = 0; b <= blocks; ++b)
    {
        float sum = 0.0f;
        for (long k = b - reaches; k < b + reaches; ++k)
            sum += gains[(size_t) std::clamp (k, 0l, blocks - 1)];
        smooth[(size_t) b] = sum / (float) (2 * reaches);
    }
    for (long n = 0; n < audio.frames; ++n)
    {
        const long b = n / block;
        const float in = (float) (n - b * block) / (float) block, gain = smooth[(size_t) b] + in * (smooth[(size_t) b + 1] - smooth[(size_t) b]);
        if (gain < 1.0f)
            for (int c = 0; c < audio.channels; ++c)
                audio.pcmFloat[(size_t) n * (size_t) audio.channels + (size_t) c] *= gain;
    }
}

} // namespace

Splicer::Small Splicer::shrink() const
{
    const double rate = audio.sampleRate;
    Small out;
    out.step = std::max (1, (int) (rate / 12000.0));
    Lowpass top (3500.0, rate), split (splitHz, rate);
    double lowSum = 0.0, highSum = 0.0, topSum = 0.0;
    for (int i = 0; i < audio.frames; ++i)
    {
        const double x = 0.5 * (audio.at (0, i) + audio.at (1, i)), below = top (x), low = split (below);
        if (i % out.step == 0)
        {
            out.low.push_back ((float) low);
            out.high.push_back ((float) (below - low));
            out.lowPower.push_back (lowSum);
            out.highPower.push_back (highSum);
            out.topPower.push_back (topSum);
        }
        lowSum += low * low;
        highSum += (below - low) * (below - low);
        topSum += (x - below) * (x - below);
    }

    const std::vector<Hit> hits = findHits (audio);
    std::vector<float> strengths;
    for (const Hit& h : hits)
        if (h.strength >= 0.09f)
            strengths.push_back (h.strength);
    std::sort (strengths.begin(), strengths.end());
    const float least = strengths.empty() ? 1.0f : std::max (0.05f, 0.3f * strengths[strengths.size() / 2]);
    std::vector<char> attack (out.low.size() + 1, 0);
    for (const Hit& h : hits)
        if (h.strength > least)
            for (long k = std::max (0l, (long) ((h.position - 0.004 * rate) / out.step)); k < (long) ((h.position + 0.018 * rate) / out.step) && k < (long) attack.size(); ++k)
                attack[(size_t) k] = 1;

    // Softer strokes, which aren't strums of their own: whatever gets clearly louder within a piece.
    const double average = (lowSum + highSum + topSum) / std::max (1, audio.frames);
    const long size = (long) out.low.size(), ms = std::max (1l, std::lround (0.001 * rate / out.step));
    size_t next = 0;
    for (long k = 0; k + 8 * ms < size; k += ms)
    {
        while (next < correction.moves.size() && (correction.moves[next].from + attackLasts) * rate / out.step < (double) k)
            ++next;
        if (next < correction.moves.size() && (correction.moves[next].from - early) * rate / out.step < (double) (k + 8 * ms))
            continue;
        auto rises = [&] (const std::vector<double>& sums, double quietest)
        {
            const double before = between (sums, k - 15 * ms, k - ms) / (double) (14 * ms * out.step), after = between (sums, k, k + 8 * ms) / (double) (8 * ms * out.step);
            return after > quietest * average && after > 3.0 * (before + 1.0e-12);
        };
        if (rises (out.lowPower, 0.01) || rises (out.highPower, 0.001) || rises (out.topPower, 0.0001))
            std::fill (attack.begin() + std::max (0l, k - 2 * ms), attack.begin() + k + 8 * ms, (char) 1);
    }

    // And whatever clicks, such as a pick or a fingernail on a string.
    const int tiny = std::max (1, (int) (0.0005 * rate));
    std::vector<double> peaks ((size_t) (audio.frames / tiny), 0.0), sums (1, 0.0);
    for (size_t b = 0; b < peaks.size(); ++b)
    {
        for (int n = (int) b * tiny; n < ((int) b + 1) * tiny; ++n)
            for (int c = 0; c < audio.channels; ++c)
                peaks[b] = std::max (peaks[b], (double) std::abs (audio.at (c, n) - 3.0f * audio.at (c, n - 1) + 3.0f * audio.at (c, n - 2) - audio.at (c, n - 3)));
        sums.push_back (sums.back() + peaks[b]);
    }
    for (long b = 0; b < (long) peaks.size(); ++b)
        if (const double around = (between (sums, b - 20, b - 1) + between (sums, b + 2, b + 21)) / 38.0; peaks[(size_t) b] > 4.0 * around)
            std::fill (attack.begin() + std::min (size, std::max (0l, b * tiny / out.step - ms)), attack.begin() + std::min (size, (b + 1) * tiny / out.step + ms), (char) 1);
    out.attacks.assign (1, 0);
    for (const char a : attack)
        out.attacks.push_back (out.attacks.back() + a);

    std::vector<double> powers;
    const long block = std::max (1l, std::lround (0.02 * rate / out.step));
    for (long k = 0; k + block < (long) out.low.size(); k += block)
        powers.push_back ((between (out.lowPower, k, k + block) + between (out.highPower, k, k + block)) / (double) (block * out.step));
    if (! powers.empty())
    {
        std::nth_element (powers.begin(), powers.begin() + (long) powers.size() / 2, powers.end());
        out.usual = powers[powers.size() / 2];
    }
    return out;
}

/** What one would hear of a crossfade at this place of the recording into the sound that is so much further back. */
double Splicer::heard (long at, long back, long fade) const
{
    const long step = small.step, a = at / step, b = (at - back) / step, count = std::max (1l, fade / step), size = (long) small.low.size();
    if (b < 0 || a < 0 || a + count >= size || b + count >= size)
        return 9.0;
    double low = 0.0, high = 0.0, lowA = 1.0e-12, highA = 1.0e-12, lowB = 1.0e-12, highB = 1.0e-12;
    for (long k = 0; k < count; ++k)
    {
        const double la = small.low[(size_t) (a + k)], lb = small.low[(size_t) (b + k)], ha = small.high[(size_t) (a + k)], hb = small.high[(size_t) (b + k)];
        low += la * lb;
        high += ha * hb;
        lowA += la * la;
        lowB += lb * lb;
        highA += ha * ha;
        highB += hb * hb;
    }
    const double different = difference (low / std::sqrt (lowA * lowB), high / std::sqrt (highA * highB), lowA + lowB, highA + highB);
    const double louder = 0.4 * decibels (lowA, lowB) + 0.6 * decibels (highA, highB);
    const double loud = std::min (1.0, std::sqrt (0.5 * (lowA + lowB + highA + highB) / (double) count / (small.usual + 1.0e-12)));
    return loud * (different + 0.04 * louder);
}

/** Lists the places where this piece matches itself, for every length that it may need. longer = seconds at full strength. */
void Splicer::findChoices (Piece& piece, double longer) const
{
    const double rate = audio.sampleRate;
    const long step = small.step, from = piece.from / step, end = std::min ((long) small.low.size() - 1, piece.end / step);
    auto steps = [&] (double seconds) { return std::lround (seconds * rate / (double) step); };
    const long first = from + steps (attackLasts), last = end - steps (0.004);
    const long lowest = std::min (0l, steps (longer) - steps (slack)), highest = std::max (0l, steps (longer)) + steps (reach);
    const long stride = std::max (1l, steps (0.003));

    // For every distance the best place in each quarter of the piece, since the last ones may be cut away.
    constexpr int parts = 4;
    std::array<std::vector<Choice>, parts> best;
    std::vector<double> low, high;
    for (long back = lowest; back <= highest; back += coarse)
    {
        for (auto& b : best)
            b.push_back ({ 0, 0, 0, 9.0 });
        const long stop = last + std::min (0l, back), begin = std::max (first + std::max (0l, back), stop - steps (farthest));
        if (back == 0 || stop - begin < steps (fades.back()))
            continue;

        // Sums, so that any crossfade costs the same to try.
        low.resize ((size_t) (stop - begin) + 1);
        high.resize (low.size());
        double lowSum = 0.0, highSum = 0.0;
        low[0] = high[0] = 0.0;
        for (long k = begin; k < stop; ++k)
        {
            low[(size_t) (k - begin) + 1] = lowSum += (double) small.low[(size_t) k] * small.low[(size_t) (k - back)];
            high[(size_t) (k - begin) + 1] = highSum += (double) small.high[(size_t) k] * small.high[(size_t) (k - back)];
        }
        auto attacks = [&] (long a, long b) { return small.attacks[(size_t) b] > small.attacks[(size_t) a]; };
        for (const double seconds : fades)
        {
            const long count = steps (seconds);
            for (long at = begin; at + count <= stop; at += stride)
            {
                Choice& b = best[(size_t) std::min<long> (parts - 1, parts * (at - from) / std::max (1l, end - from))].back();
                double heard = 0.02 + std::abs ((double) (back * step)) / rate;
                // Sound that comes twice must not have a stroke in it, and one that is left out should not either.
                if (attacks (at, at + count) || attacks (at - back, at - back + count))
                    heard += strokeAgain;
                else if (attacks (std::min (at, at - back), std::max (at, at - back)))
                    heard += back > 0 ? strokeAgain : strokeLost;
                if (heard >= b.heard)
                    continue;
                const double scale = 1.0 / (double) step;
                const double lowA = scale * between (small.lowPower, at, at + count) + 1.0e-12, lowB = scale * between (small.lowPower, at - back, at - back + count) + 1.0e-12;
                const double highA = scale * between (small.highPower, at, at + count) + 1.0e-12, highB = scale * between (small.highPower, at - back, at - back + count) + 1.0e-12;
                const size_t k = (size_t) (at - begin);
                const double lowAlike = (low[k + (size_t) count] - low[k]) / std::sqrt (lowA * lowB), highAlike = (high[k + (size_t) count] - high[k]) / std::sqrt (highA * highB);
                const double loud = std::min (1.0, std::sqrt (0.5 * (lowA + lowB + highA + highB) / (double) count / (small.usual + 1.0e-12)));
                heard += loud * abruptness (seconds) * (0.05 + difference (lowAlike, highAlike, lowA + lowB, highA + highB));
                if (heard >= b.heard)
                    continue;
                const double topA = between (small.topPower, at, at + count), topB = between (small.topPower, at - back, at - back + count);
                const double louder = 0.3 * decibels (lowA, lowB) + 0.5 * decibels (highA, highB) + 0.2 * std::min (12.0, decibels (topA, topB));
                heard += loud * 0.04 * louder;
                if (heard < b.heard)
                    b = { at * step, back * step, count * step, heard };
            }
        }
    }
    for (const auto& b : best)
        for (size_t i = 0; i < b.size(); ++i)
            if (b[i].heard < 9.0 && (i == 0 || b[i].heard <= b[i - 1].heard) && (i + 1 == b.size() || b[i].heard < b[i + 1].heard))
                piece.choices.push_back (b[i]);
}

Splicer::Splicer (const AudioData& audioToUse, const Correction& correctionToUse, Rules rules)
    : audio (audioToUse), correction (correctionToUse), loudest (rules == Rules::now ? loudestFor (audioToUse) : 0.0f)
{
    if (correction.moves.empty() || audio.frames < 1)
        return;

    const double rate = audio.sampleRate;
    small = shrink();
    long from = 0;
    int strum = -1;
    double moved = 0.0;                     // seconds, how much later the strum is at full strength
    for (size_t i = 0; i < correction.moves.size(); ++i)
    {
        const Move& m = correction.moves[i];
        const long cut = std::lround ((m.from - early) * rate);
        if (cut < from + std::lround (shortest * rate))
        {
            if (from == 0 && strum < 0)
                strum = (int) i;            // the recording begins with this strum
            continue;
        }
        if (cut >= audio.frames)
            break;

        Piece piece;
        piece.from = from;
        piece.end = cut;
        const double longer = m.to - m.from - moved;
        const long around = std::lround (0.03 * rate) / small.step, at = cut / small.step;
        auto power = [&] (long a, long b) { return between (small.lowPower, a, b) + between (small.highPower, a, b) + between (small.topPower, a, b); };
        const double rise = std::sqrt ((power (at - around, at) + 1.0e-12) / (power (at + around / 10, at + around / 10 + around) + 1.0e-12));
        piece.masked = std::clamp (rise, 0.1, 1.0);
        if (longer != 0.0)
            findChoices (piece, longer);
        pieces.push_back (std::move (piece));
        strumOf.push_back (strum);
        from = cut;
        strum = (int) i;
        moved = m.to - m.from;
    }
    pieces.push_back ({ from, (long) audio.frames, 1.0, {} });
    strumOf.push_back (strum);
}

Plan Splicer::plan (double timing, double loudness) const
{
    const double rate = audio.sampleRate;
    Plan out;
    out.frames = audio.frames;
    out.loudest = loudest;
    const double glide = loudest > 0.0f ? softLeveling : leveling;
    const bool levels = loudness > 0.0 && correction.loudness;
    long shift = 0;                         // result to recording, where we are
    std::vector<long> shifts;               // the same at the beginning of every piece
    const long least = std::lround (shortest * rate), near = std::lround (slack * rate);
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const Piece& piece = pieces[p];
        const long to = piece.from - shift;
        shifts.push_back (shift);
        if (levels && strumOf[p] >= 0)
        {
            float gain = (float) std::pow (10.0, loudness * correction.moves[(size_t) strumOf[p]].gain / 20.0);
            if (loudest > 0.0f && gain > 1.0f)
                gain = roomFor (gain, peakOf (audio, piece.from, piece.end), loudest);
            if (gain != (out.levels.empty() ? 1.0f : out.levels.back().gain))
                out.levels.push_back ({ p == 0 ? -std::lround (glide * rate) : to - std::lround ((glide - early) * rate), gain });
        }
        if (p + 1 == pieces.size())
            break;

        const Move& next = correction.moves[(size_t) strumOf[p + 1]];
        const long wanted = std::max (std::lround ((next.at (timing) - early) * rate), to + least);
        const long longer = wanted - to - (piece.end - piece.from);
        if (std::abs (longer) <= near)
            continue;

        // Either everything right before the next attack, or a join in the ringing, and the rest there.
        struct Way
        {
            const Choice* choice = nullptr;
            long rest = 0, fade = 0;
            double heard = 9.0;
        } best;
        auto tryWay = [&] (const Choice* choice)
        {
            const double sofar = choice != nullptr ? choice->heard : 0.0;
            const long back = choice != nullptr ? choice->back : 0, rest = back - longer;
            if (sofar >= best.heard || rest < -near)
                return;
            if (rest <= near)
            {
                best = { choice, 0, 0, sofar };
                return;
            }
            for (const double seconds : hiddenFades)
            {
                const long fade = std::lround (seconds * rate), at = piece.end - rest - fade;     // in the recording, on the side that ends
                if (at < (choice != nullptr ? choice->at - choice->back + choice->fade : piece.from + std::lround (0.5 * attackLasts * rate)))
                    break;
                const long a = at / small.step, b = (at + rest) / small.step, count = fade / small.step;
                const bool stroke = small.attacks[(size_t) (a + count)] > small.attacks[(size_t) a] || (seconds > 0.01 && small.attacks[(size_t) (b + count)] > small.attacks[(size_t) b]);
                const double heardHere = sofar + piece.masked * std::sqrt (0.015 / seconds) * heard (at, -rest, fade) + (stroke ? 0.3 : 0.0);
                if (heardHere < best.heard)
                    best = { choice, rest, fade, heardHere };
            }
        };
        tryWay (nullptr);
        for (const Choice& c : piece.choices)
            tryWay (&c);
        if (best.heard >= 9.0)
            continue;                       // there is no room, so the strum stays where it comes

        if (best.choice != nullptr)
        {
            // The list knows the distance only roughly.
            const Choice& c = *best.choice;
            Join chosen;
            double alike = -9.0;
            for (long back = c.back - coarse * small.step + 1; back < c.back + coarse * small.step; ++back)
                if (const Join j = compare ({ audio, shift }, { audio, shift - back }, c.at - shift, c.fade); j.low + 2.0 * j.high > alike)
                {
                    alike = j.low + 2.0 * j.high;
                    chosen = j;
                }
            if (best.rest > 0)
                best.rest += shift - chosen.shift - c.back;
            out.joins.push_back (chosen);
            shift = chosen.shift;
        }
        if (best.rest > 0)
        {
            const long at = piece.end - best.fade - (shift + best.rest);
            out.joins.push_back (compare ({ audio, shift }, { audio, shift + best.rest }, at, best.fade));
            shift += best.rest;
        }
    }
    out.frames = audio.frames - shift;

    // Strums that are too close to another one for a cut of their own go along with it.
    size_t p = 0;
    for (size_t i = 0; i < correction.moves.size(); ++i)
    {
        while (p + 1 < pieces.size() && strumOf[p + 1] <= (int) i)
            ++p;
        out.strums.push_back (std::lround (correction.moves[i].from * rate) - shifts[p]);
    }
    return out;
}

AudioData render (const AudioData& audio, const Plan& plan)
{
    AudioData out;
    out.sampleRate = audio.sampleRate;
    out.channels = audio.channels;
    out.frames = (int) plan.frames;
    out.pcmFloat.resize ((size_t) out.frames * (size_t) out.channels);
    long n = 0, shift = 0;
    for (const Join& j : plan.joins)
    {
        copy (out, { audio, shift }, n, j.at);
        crossfade (out, { audio, shift }, { audio, j.shift }, j);
        n = j.at + j.fade;
        shift = j.shift;
    }
    copy (out, { audio, shift }, n, plan.frames);
    level (out, plan.levels, plan.loudest > 0.0f ? softLeveling : leveling);
    if (plan.loudest > 0.0f)
        keepBelow (out, plan.loudest);
    return out;
}

namespace
{

/** The stretcher starts afresh at every hit. That is heard as a click where nothing is struck, so it only gets the strums,
    whose beginnings come from the recording anyway. */
std::vector<Hit> hitsOf (const AudioData& audio, const Correction& correction)
{
    std::vector<Hit> out;
    for (const Move& m : correction.moves)
        out.push_back ({ (int) std::lround (m.from * audio.sampleRate), 1.0f });
    return out;
}

} // namespace

Stretcher::Stretcher (const AudioData& audioToUse, const Correction& correctionToUse, Rules rules)
    : audio (audioToUse), correction (correctionToUse), loudest (rules == Rules::now ? loudestFor (audioToUse) : 0.0f)
{
    if (rules != Rules::now)
        sample = std::make_unique<const Sample> (AudioData (audio), hitsOf (audio, correction));
}

AudioData Stretcher::render (double timing, double loudness) const
{
    const double rate = audio.sampleRate, glide = sample != nullptr ? leveling : softLeveling;

    // Which strum comes when.
    std::vector<Anchor> strums { { 0, 0 } };
    std::vector<Level> levels;
    std::vector<size_t> leveled;                            // and the strum that each of them is for
    const long least = std::lround (shortest * rate);
    for (const Move& m : correction.moves)
    {
        const long from = std::lround (m.from * rate), to = std::lround (m.onGrid (timing) * rate);
        if (from >= audio.frames || (strums.size() > 1 && from < strums.back().from + least))
            continue;                                       // too close to another one, so it goes along
        if (strums.size() == 1 && from < least)
            strums.back() = { from, std::max (0l, to) };    // there is nothing before it that could be stretched
        else
            strums.push_back ({ from, std::max (to, strums.back().to + least) });
        if (loudness > 0.0)
        {
            levels.push_back ({ strums.back().to - std::lround (glide * rate), (float) std::pow (10.0, loudness * m.gridGain / 20.0) });
            leveled.push_back (strums.size() - 1);
        }
    }
    const long end = strums.back().to + audio.frames - strums.back().from;
    if (sample != nullptr)
    {
        AudioData out = asBefore (strums, end);
        level (out, levels, leveling);
        return out;
    }

    for (size_t i = 0; i < levels.size(); ++i)
        if (const size_t s = leveled[i]; levels[i].gain > 1.0f)
            levels[i].gain = roomFor (levels[i].gain, peakOf (audio, strums[s].from, s + 1 < strums.size() ? strums[s + 1].from : audio.frames), loudest);

    AudioData out = bridge (audio, strums, end);
    // The attacks sample by sample. The stretched sound around them is nearly the same, so a short fade is enough.
    const long before = std::lround (early * rate), after = std::lround (attackLasts * rate), fade = std::lround (0.005 * rate);
    for (size_t i = 0; i < strums.size(); ++i)
    {
        const long from = i == 0 ? 0 : strums[i].to - before, to = std::min (strums[i].to + after, i + 1 < strums.size() ? strums[i + 1].to - before - 2 * fade : end);
        for (long n = std::max (0l, from - fade); n < std::min (end, to + fade); ++n)
        {
            const float in = (float) std::clamp (std::min ((double) (n - from + fade), (double) (to + fade - n)) / (double) fade, 0.0, 1.0);
            for (int c = 0; c < out.channels; ++c)
                if (float& x = out.pcmFloat[(size_t) n * (size_t) out.channels + (size_t) c]; in >= 1.0f)
                    x = audio.at (c, (int) (n + strums[i].from - strums[i].to));
                else
                    x += in * (audio.at (c, (int) (n + strums[i].from - strums[i].to)) - x);
        }
    }
    level (out, levels, softLeveling);
    keepBelow (out, loudest);
    return out;
}

/** With Julienne's stretcher, and the recording faded in at every strum. */
AudioData Stretcher::asBefore (const std::vector<Anchor>& strums, long end) const
{
    const double rate = audio.sampleRate;
    // First everything as the stretcher plays it. What follows a strum keeps its speed for a while.
    const long keeps = std::lround (0.05 * rate);
    std::vector<float> left ((size_t) end), right (left);
    {
        SliceVoice voice;
        TonalWorkspace workspace;
        voice.prepare (rate);
        voice.start (*sample, (int) strums.front().from, audio.frames, false);
        for (size_t i = 0; i < strums.size(); ++i)
        {
            const bool last = i + 1 == strums.size();
            const long at = strums[i].to, length = (last ? end : strums[i + 1].to) - at, source = (last ? audio.frames : strums[i + 1].from) - strums[i].from;
            const long kept = last ? length : std::min ({ keeps, length * 9 / 20, source * 9 / 20 });
            const double speed = last ? 1.0 : (double) (source - kept) / (double) (length - kept);
            for (long n = 0; n < length;)
            {
                const long next = std::min (n + 64, n < kept ? kept : length);
                voice.add (left.data() + at + n, right.data() + at + n, (int) (next - n), n < kept ? 1.0 : speed, 1.0, workspace);
                n = next;
            }
        }
    }
    AudioData stretched;
    stretched.sampleRate = rate;
    stretched.channels = audio.channels;
    stretched.frames = (int) end;
    for (size_t n = 0; n < left.size(); ++n)
    {
        stretched.pcmFloat.push_back (left[n]);
        if (stretched.channels == 2)
            stretched.pcmFloat.push_back (right[n]);
    }

    // Then every attack from the recording itself, and all the rest of a piece that keeps its length.
    AudioData out = stretched;
    const long into = std::lround (0.007 * rate), before = std::lround (early * rate), slow = std::lround (0.020 * rate);
    long done = 0;                          // until here the result is finished
    bool playing = false;                   // the recording, and not the stretcher
    long shift = 0;
    for (size_t i = 0; i < strums.size(); ++i)
    {
        const bool last = i + 1 == strums.size();
        const Side attack { audio, strums[i].from - strums[i].to }, fill { stretched, 0 };
        const long begin = std::max (done, strums[i].to - before - into), fade = strums[i].to - before - begin;
        if (playing && shift == attack.shift)
            ;                               // it just goes on
        else if (fade > 0)
        {
            const Side was = playing ? Side { audio, shift } : fill;
            if (playing)
                copy (out, was, done, begin);
            crossfade (out, was, attack, compare (was, attack, begin, fade));
            done = begin + fade;
        }
        playing = true;
        shift = attack.shift;

        const long stop = last ? end : strums[i + 1].to - before - into;
        if (last || strums[i + 1].from - strums[i + 1].to == shift)
        {
            copy (out, attack, done, stop);
            done = std::max (done, stop);
            continue;
        }
        // Back to the stretcher, at the moment when both are most alike.
        Join best;
        double alike = -9.0;
        const long first = strums[i].to + std::lround (0.024 * rate), latest = std::min (strums[i].to + keeps, stop - slow);
        for (long at = first; at <= latest; at += std::lround (0.002 * rate))
            if (const Join j = compare (attack, fill, at, slow); j.low + 2.0 * j.high > alike)
            {
                alike = j.low + 2.0 * j.high;
                best = j;
            }
        if (alike < -8.0)
            continue;                       // no time for that, so the recording plays up to the next attack
        copy (out, attack, done, best.at);
        crossfade (out, attack, fill, best);
        done = best.at + best.fade;
        playing = false;
    }
    return out;
}

AudioData corrected (const AudioData& audio, const Correction& correction, double timing, double loudness, bool extreme, Rules rules)
{
    if (correction.moves.empty() || (timing <= 0.0 && (loudness <= 0.0 || ! (extreme || correction.loudness))))
        return audio;
    if (extreme)
        return Stretcher (audio, correction, rules).render (timing, loudness);
    return render (audio, Splicer (audio, correction, rules).plan (timing, loudness));
}

} // namespace julienne::guitar
