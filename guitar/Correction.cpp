#include "Short.h"

#include <array>

namespace julienne::guitar
{

namespace
{

constexpr double rare = 0.12;               // how many strums are expected to have no place at all
constexpr double softer = 4.0;              // and so much more often when they are soft
constexpr double lonely = 0.7;              // and so much less often when nothing else is near
constexpr double farther = 3.0;             // a mistake is this much farther off than an ordinary strum
constexpr double mistakes = 0.3;            // and so many are mistakes
constexpr double habit = 4.0;               // strums, fewer than this in a whole take are no place
constexpr double farthest = 0.050;          // seconds. What is farther off was meant to be somewhere else
constexpr double rivals = 0.6;              // a place with two strums that are this equal belongs to neither
constexpr double placeWorth = 0.7;          // how much clearer the strums must get for one more place in the beat
constexpr double manySixths = 1.4;          // and how much clearer for sixths of a beat instead of sixteenths
constexpr double usualSpread = 0.015;       // seconds, what to expect from a player before anything is known
constexpr double astray = 0.035;            // seconds, how far off a strum without a clear place usually is
constexpr double unusual = 1.5;             // how much less likely a place is that this player hardly uses, as a logarithm
constexpr double nextBest = 0.100;          // seconds: a strum whose place on the grid is taken goes to the next free one, if that is this close
constexpr double ownFeel = 0.005;           // seconds, how much the same place differs from beat to beat of the bar

double middleOf (std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    const size_t half = values.size() / 2;
    std::sort (values.begin(), values.end());
    return values.size() % 2 == 1 ? values[half] : 0.5 * (values[half - 1] + values[half]);
}

double bell (double x, double spread) noexcept
{
    return std::exp (-0.5 * x * x / (spread * spread)) / (spread * 2.506628);
}

/** Where the beats are, at any moment. */
struct Tempo
{
    std::vector<double> beats;
    std::vector<Reading::Pause> pauses {};

    double beatAt (double seconds) const noexcept
    {
        const size_t i = std::clamp<size_t> ((size_t) (std::upper_bound (beats.begin(), beats.end(), seconds) - beats.begin()), 1, beats.size() - 1);
        return (double) (i - 1) + (seconds - beats[i - 1]) / (beats[i] - beats[i - 1]);
    }

    double timeOf (double beat) const noexcept
    {
        const size_t i = (size_t) std::clamp ((int) std::floor (beat), 0, (int) beats.size() - 2);
        return beats[i] + (beat - (double) i) * (beats[i + 1] - beats[i]);
    }

    double length() const noexcept { return pauses.empty() ? (beats.back() - beats.front()) / (double) (beats.size() - 1) : 60.0 / Reading { beats, 4, 0, true, false, pauses }.bpm(); }

    /** How much of the time up to this beat (from 0) was nothing but waiting for the next attempt. */
    double waited (double beat) const noexcept
    {
        double sum = 0.0;
        for (const Reading::Pause& p : pauses)
            if (beat > p.to - 1)
                sum += beats[(size_t) p.to] - beats[(size_t) p.from] - (p.to - p.from) * length();
        return sum;
    }
};

/** How the player divides a beat, and which strum belongs where. */
struct Fit
{
    int parts = 0;                                  // places in a beat
    std::vector<double> written;                    // where they are, in beats
    double gap = 1.0;                               // the smallest distance between two of them
    std::vector<double> late, share;                // for each place: seconds, and how many of the strums it has
    double spread = usualSpread;                    // seconds
    double none = rare;                             // the share of those without a place
    double likelihood = 0.0;

    std::vector<double> lateInBar, shareInBar;      // the same for each place of the bar: beat * parts + place

    std::vector<int> slot;                          // for each strum: beat * parts + place, counted from the first bar
    std::vector<double> belongs;                    // how certain that is, 0 to 1
};

struct Take
{
    std::vector<Strum> strums;
    int beatsInBar = 4, firstBar = 0;
    std::vector<double> at;                         // beats from the start of the first bar

    void count (const Tempo& tempo)
    {
        at.clear();
        for (const Strum& s : strums)
            at.push_back (tempo.beatAt (s.seconds) - firstBar);
    }
};

int inBar (int slot, int slotsInBar) noexcept { return ((slot % slotsInBar) + slotsInBar) % slotsInBar; }

/** The densities of the places near one strum. The last one is that of having none. */
struct Near
{
    std::array<int, 5> slot {};
    std::array<double, 5> weight {};
    double none = 0.0, sum = 0.0;
};

Near placesNear (const Take& take, const Fit& fit, double beatLength, size_t strum, bool wholeBar)
{
    Near out;
    const double at = take.at[strum];
    const int beat = (int) std::floor (at), places = (int) fit.written.size(), slotsInBar = places * take.beatsInBar;

    // The places of this beat, and one more on either side.
    std::array<double, 5> distance;
    distance.fill (1.0e9);
    for (int k = -1; k <= places; ++k)
    {
        const int slot = beat * places + k, place = inBar (slot, places), b = (slot - place) / places;
        const double late = wholeBar ? fit.lateInBar[(size_t) inBar (slot, slotsInBar)] : fit.late[(size_t) place];
        const double off = (at - b - fit.written[(size_t) place]) * beatLength - late;
        int into = 0;
        while (into < 5 && distance[(size_t) into] <= std::abs (off))
            ++into;
        if (into == 5)
            continue;
        for (int j = 4; j > into; --j)
        {
            distance[(size_t) j] = distance[(size_t) j - 1];
            out.slot[(size_t) j] = out.slot[(size_t) j - 1];
            out.weight[(size_t) j] = out.weight[(size_t) j - 1];
        }
        const double share = wholeBar ? fit.shareInBar[(size_t) inBar (slot, slotsInBar)] : fit.share[(size_t) place];
        const double wide = std::clamp (0.2 * fit.gap * beatLength, fit.spread, farther * fit.spread);
        distance[(size_t) into] = std::abs (off);
        out.slot[(size_t) into] = slot;
        out.weight[(size_t) into] = share * ((1.0 - mistakes) * bell (off, fit.spread) + mistakes * bell (off, wide));
    }

    // A soft sound is often a scratch or a muted string.
    const double soft = std::clamp ((0.5 - take.strums[strum].strength) / 0.35, 0.0, 1.0);
    // One that stands alone was hardly played by accident, however late it is.
    const double before = strum == 0 ? 1.0 : take.strums[strum].seconds - take.strums[strum - 1].seconds;
    const double after = strum + 1 == take.strums.size() ? 1.0 : take.strums[strum + 1].seconds - take.strums[strum].seconds;
    const double alone = std::clamp ((std::min (before, after) - 0.10) / 0.08, 0.0, 1.0);
    out.none = fit.none * (1.0 + softer * soft) * (1.0 - lonely * alone) / beatLength;
    out.sum = out.none;
    for (const double w : out.weight)
        out.sum += w;
    return out;
}

/** The places of a beat, moved to where this player has them. */
Fit fitBeat (const Take& take, std::vector<double> written, double beatLength)
{
    Fit fit;
    const size_t places = written.size(), strums = take.at.size();
    fit.parts = (int) places;
    fit.written = std::move (written);
    for (size_t k = 0; k < places; ++k)
        fit.gap = std::min (fit.gap, (k + 1 < places ? fit.written[k + 1] : 1.0) - fit.written[k]);
    fit.late.assign (places, 0.0);
    fit.share.assign (places, (1.0 - rare) / (double) places);
    const double freedom = std::max (0.012, 0.035 * beatLength);        // seconds, how far a place may be from where it is written

    for (int round = 0; round < 25; ++round)
    {
        std::vector<double> count (places, 0.0), sum (places, 0.0);
        double without = 0.0, squares = 0.0, all = 0.0;
        fit.likelihood = 0.0;
        for (size_t i = 0; i < strums; ++i)
        {
            const Near near = placesNear (take, fit, beatLength, i, false);
            fit.likelihood += std::log (near.sum * beatLength);
            without += near.none / near.sum;
            for (size_t j = 0; j < near.slot.size(); ++j)
            {
                if (near.weight[j] <= 0.0)
                    continue;
                const size_t place = (size_t) inBar (near.slot[j], (int) places);
                const double part = near.weight[j] / near.sum;
                const double off = (take.at[i] - (near.slot[j] - (int) place) / (int) places - fit.written[place]) * beatLength;
                const double rest = off - fit.late[place];
                // Mistakes say little about where a place is.
                const double trust = part * bell (rest, fit.spread) / (bell (rest, fit.spread) + mistakes * bell (rest, farther * fit.spread) + 1.0e-12);
                count[place] += part;
                sum[place] += trust * off;
                squares += trust * rest * rest;
                all += trust;
            }
        }
        for (size_t k = 0; k < places; ++k)
        {
            fit.share[k] = (count[k] + 0.5) / ((double) strums + 0.5 * (double) places + 2.0);
            const double doubt = fit.spread * fit.spread / (freedom * freedom);
            fit.late[k] = sum[k] / (count[k] + doubt);
        }
        fit.none = (without + 2.0 * rare) / ((double) strums + 0.5 * (double) places + 2.0);
        fit.spread = std::clamp (std::sqrt ((squares + 6.0 * usualSpread * usualSpread) / (all + 6.0)), 0.006, 0.035);
    }
    for (const double late : fit.late)
        fit.likelihood -= 0.5 * late * late / (freedom * freedom);
    return fit;
}

/** The fewest places that explain the strums: one more is only taken when it makes them clearly more likely.
    halfIsEmpty: also when nobody plays on the half of the beat, which is among the places from the start.
    Up to 0.6.0 the first place that helped decided between sixteenths and triplets for good. */
Fit divideBeat (const Take& take, double beatLength, bool halfIsEmpty, Rules rules)
{
    const double worth = placeWorth * std::log ((double) take.at.size());
    auto grow = [&] (const std::vector<double>& others, bool swings)
    {
        Fit best = fitBeat (take, { 0.0, 0.5 }, beatLength);
        auto tryOut = [&] (std::vector<double> written, double cost)
        {
            std::sort (written.begin(), written.end());
            // Nobody mixes sixteenths and triplets all the time, and what is closer together than 70 ms can't be told apart.
            auto has = [&] (double a, double b) { return std::any_of (written.begin(), written.end(), [&] (double x) { return x == a || x == b; }); };
            if (has (0.25, 0.75) && (has (1.0 / 3.0, 2.0 / 3.0) || has (1.0 / 6.0, 5.0 / 6.0)))
                return false;
            for (size_t k = 0; k < written.size(); ++k)
                if (((k + 1 < written.size() ? written[k + 1] : 1.0) - written[k]) * beatLength < 0.07)
                    return false;
            Fit tried = fitBeat (take, written, beatLength);
            double fewest = 1.0;
            for (size_t k = 1; k < tried.share.size(); ++k)
                if (! halfIsEmpty || tried.written[k] != 0.5)
                    fewest = std::min (fewest, tried.share[k]);
            if (tried.likelihood - cost <= best.likelihood || fewest * (double) take.at.size() < habit)
                return false;
            best = std::move (tried);
            return true;
        };
        if (swings)
            tryOut ({ 0.0, 2.0 / 3.0 }, 0.0);
        for (bool more = true; more;)
        {
            more = false;
            const std::vector<double> now = best.written;
            for (const double place : others)
            {
                if (std::find (now.begin(), now.end(), place) != now.end())
                    continue;
                std::vector<double> with = now;
                with.push_back (place);
                // The best one of them has to beat the places so far by what a place costs, and the others only by itself.
                more = tryOut (with, more ? 0.0 : worth) || more;
            }
        }
        return best;
    };
    if (rules != Rules::now)
        return grow ({ 0.25, 0.75, 1.0 / 3.0, 2.0 / 3.0, 1.0 / 6.0, 5.0 / 6.0 }, true);

    // Both ways to the end, and only then the choice. Loose sixteenths are also near the sixths of a beat, and those are so
    // many that some of them always fit. So sixths need far better reasons.
    Fit straight = grow ({ 0.25, 0.75 }, false), uneven = grow ({ 1.0 / 3.0, 2.0 / 3.0, 1.0 / 6.0, 5.0 / 6.0 }, true);
    auto isSixth = [] (double w) { return std::abs (w - 1.0 / 6.0) < 0.01 || std::abs (w - 5.0 / 6.0) < 0.01; };
    auto isThird = [] (double w) { return std::abs (w - 1.0 / 3.0) < 0.01 || std::abs (w - 2.0 / 3.0) < 0.01; };
    const std::vector<double>& w = uneven.written;
    const bool halves = std::find (w.begin(), w.end(), 0.5) != w.end() && uneven.share[(size_t) (std::find (w.begin(), w.end(), 0.5) - w.begin())] * (double) take.at.size() >= habit;
    const bool sixths = std::any_of (w.begin(), w.end(), isSixth) || (halves && std::any_of (w.begin(), w.end(), isThird));
    const double reasons = worth * ((double) w.size() - (double) straight.written.size()) + (sixths ? manySixths * std::log ((double) take.at.size()) : 0.0);
    return uneven.likelihood - reasons > straight.likelihood ? uneven : straight;
}

/** What is special about each place of the bar. Where few strums speak for it, it is like the other beats. */
void fitBar (const Take& take, Fit& fit, double beatLength)
{
    const int places = fit.parts, slots = places * take.beatsInBar;
    fit.lateInBar.assign ((size_t) slots, 0.0);
    fit.shareInBar.assign ((size_t) slots, 0.0);
    for (int s = 0; s < slots; ++s)
    {
        fit.lateInBar[(size_t) s] = fit.late[(size_t) (s % places)];
        fit.shareInBar[(size_t) s] = fit.share[(size_t) (s % places)];
    }

    const double doubt = fit.spread * fit.spread / (ownFeel * ownFeel);
    for (int round = 0; round < 6; ++round)
    {
        std::vector<std::vector<double>> off ((size_t) slots);
        std::vector<double> count ((size_t) slots, 0.0), beats ((size_t) take.beatsInBar, 0.0);
        for (size_t i = 0; i < take.at.size(); ++i)
        {
            const Near near = placesNear (take, fit, beatLength, i, true);
            beats[(size_t) inBar ((int) std::floor (take.at[i] + 0.1), take.beatsInBar)] += 1.0;
            for (size_t j = 0; j < near.slot.size(); ++j)
            {
                const double part = near.weight[j] / near.sum;
                if (part < 0.5)
                    continue;
                const int place = inBar (near.slot[j], places), slot = inBar (near.slot[j], slots);
                count[(size_t) slot] += part;
                off[(size_t) slot].push_back ((take.at[i] - (near.slot[j] - place) / places - fit.written[(size_t) place]) * beatLength);
            }
        }
        for (int s = 0; s < slots; ++s)
        {
            const double n = (double) off[(size_t) s].size(), usual = fit.late[(size_t) (s % places)];
            fit.lateInBar[(size_t) s] = n < 2.0 ? usual : std::clamp ((n * middleOf (off[(size_t) s]) + doubt * usual) / (n + doubt), usual - 1.5 * ownFeel, usual + 1.5 * ownFeel);
            constexpr double before = 6.0;          // strums' worth of what the other beats do
            fit.shareInBar[(size_t) s] = (count[(size_t) s] + before * fit.share[(size_t) (s % places)]) / (beats[(size_t) (s / places)] + before);
        }
    }
}

/** The most likely place of each strum, and never two strums in one. */
void choosePlaces (const Take& take, Fit& fit, double beatLength)
{
    fit.slot.assign (take.at.size(), 0);
    fit.belongs.assign (take.at.size(), 0.0);
    std::vector<double> fits (take.at.size(), 0.0);
    std::vector<char> tooFar (take.at.size(), 0);
    for (size_t i = 0; i < take.at.size(); ++i)
    {
        const Near near = placesNear (take, fit, beatLength, i, true);
        const size_t best = (size_t) (std::max_element (near.weight.begin(), near.weight.end()) - near.weight.begin());
        const int slot = near.slot[best], place = inBar (slot, fit.parts), slotsInBar = fit.parts * take.beatsInBar;
        const double off = (take.at[i] - (slot - place) / fit.parts - fit.written[(size_t) place]) * beatLength - fit.lateInBar[(size_t) inBar (slot, slotsInBar)];
        fit.slot[i] = slot;
        fit.belongs[i] = near.weight[best] / near.sum;
        tooFar[i] = std::abs (off) > farthest;
        fits[i] = near.weight[best];
    }
    for (size_t i = 0; i < take.at.size(); ++i)
        for (size_t j = i + 1; j < take.at.size() && take.at[j] < take.at[i] + 1.0; ++j)
            if (fit.slot[i] >= fit.slot[j] && fit.belongs[i] > 0.0 && fit.belongs[j] > 0.0)
            {
                const double first = fits[i] * take.strums[i].strength, second = fits[j] * take.strums[j].strength;
                if (first < second || first * rivals < second)
                    fit.belongs[i] = 0.0;
                if (second < first || second * rivals < first)
                    fit.belongs[j] = 0.0;
            }
    for (size_t i = 0; i < take.at.size(); ++i)
        if (tooFar[i])
            fit.belongs[i] = 0.0;
}

constexpr double clear = 0.4;       // from here on a strum belongs to its place

/** The tempo again, now that it is known which strums belong where. It follows the player only slowly: whatever is
    faster than that is a strum out of time. */
void followStrums (const Take& take, const Fit& fit, Tempo& tempo)
{
    constexpr double around = 3.0;          // beats
    const int slots = fit.parts * take.beatsInBar;
    std::vector<double> where, off, weight;
    for (size_t i = 0; i < take.at.size(); ++i)
    {
        if (fit.belongs[i] < clear)
            continue;
        const int place = inBar (fit.slot[i], fit.parts);
        const double beat = (fit.slot[i] - place) / fit.parts + fit.written[(size_t) place] + take.firstBar;
        where.push_back (beat);
        off.push_back (take.strums[i].seconds - fit.lateInBar[(size_t) inBar (fit.slot[i], slots)] - tempo.timeOf (beat));
        const double wild = off.back() / (2.0 * fit.spread);
        weight.push_back (1.0 / (1.0 + wild * wild));
    }
    if (where.size() < 8)
        return;

    std::vector<double> moved = tempo.beats;
    for (size_t b = 0; b < moved.size(); ++b)
    {
        double w = 0.0, x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;
        for (size_t i = 0; i < where.size(); ++i)
        {
            const double d = where[i] - (double) b, near = weight[i] * std::exp (-0.5 * d * d / (around * around));
            w += near;
            x += near * d;
            y += near * off[i];
            xx += near * d * d;
            xy += near * d * off[i];
        }
        // A straight line through the strums around it, or their middle where there are too few on one side.
        const double wide = xx * w - x * x + 2.0 * w;
        if (w > 0.5)
            moved[b] += (y - (xy * w - x * y) / wide * x) / w;
    }
    for (size_t b = 1; b < moved.size(); ++b)
        if (moved[b] < moved[b - 1] + 0.05)
            return;
    tempo.beats = moved;
}

/** Beats per minute, from the straight line through all strums that have a place. */
double measureTempo (const Take& take, const Fit& fit, const Tempo& tempo)
{
    const int slots = fit.parts * take.beatsInBar;
    double length = tempo.length(), start = 0.0;
    for (int round = 0; round < 6; ++round)
    {
        double w = 0.0, x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;
        for (size_t i = 0; i < take.at.size(); ++i)
        {
            if (fit.belongs[i] < clear)
                continue;
            const int place = inBar (fit.slot[i], fit.parts);
            const double beat = (fit.slot[i] - place) / fit.parts + fit.written[(size_t) place];
            const double seconds = take.strums[i].seconds - fit.lateInBar[(size_t) inBar (fit.slot[i], slots)] - tempo.waited (beat + take.firstBar);
            const double wild = round == 0 ? 0.0 : (seconds - start - beat * length) / 0.05;
            const double weight = 1.0 / (1.0 + wild * wild);
            w += weight;
            x += weight * beat;
            y += weight * seconds;
            xx += weight * beat * beat;
            xy += weight * beat * seconds;
        }
        const double wide = xx * w - x * x;
        if (w < 3.0 || wide <= 1.0e-6)
            break;
        length = (xy * w - x * y) / wide;
        start = (y - length * x) / w;
    }
    return 60.0 / length;
}

/** dB, over the first 140 ms or up to the next strum. */
std::vector<double> measureLevels (const AudioData& audio, const std::vector<Strum>& strums)
{
    std::vector<double> out;
    for (size_t i = 0; i < strums.size(); ++i)
    {
        const double end = i + 1 < strums.size() ? strums[i + 1].seconds - 0.004 : audio.frames / audio.sampleRate;
        const int first = (int) std::lround (strums[i].seconds * audio.sampleRate);
        const int count = std::max (1, (int) (std::min (0.14, end - strums[i].seconds) * audio.sampleRate));
        double sum = 1.0e-12;
        for (int n = 0; n < count; ++n)
            for (int c = 0; c < 2; ++c)
                sum += 0.5 * audio.at (c, first + n) * audio.at (c, first + n);
        out.push_back (10.0 * std::log10 (sum / count));
    }
    return out;
}

/** Loudness can only be judged against other bars, because an accent and a mistake look the same within one. */
void correctLoudness (const AudioData& audio, const Take& take, Correction& out)
{
    constexpr double alive = 1.0;           // dB of unevenness that nobody minds
    constexpr double other = 7.0;           // dB off is another kind of stroke, not a mistake
    constexpr double most = 6.0;            // dB, the largest correction
    constexpr double even = 2.0;            // dB: a player who differs more than this from bar to bar means it

    const std::vector<double> levels = measureLevels (audio, take.strums);
    const size_t strums = take.at.size();
    std::vector<std::vector<double>> perPlace (out.places.size());
    for (size_t i = 0; i < strums; ++i)
        if (out.moves[i].place >= 0)
            perPlace[(size_t) out.moves[i].place].push_back (levels[i]);
    for (size_t p = 0; p < out.places.size(); ++p)
        out.places[p].level = middleOf (perPlace[p]);

    // Compared with the other strums at the same place, without its own vote.
    std::vector<double> off (strums, 0.0), sizes;
    std::vector<char> judged (strums, 0);
    int placed = 0;
    for (size_t i = 0; i < strums; ++i)
    {
        const int place = out.moves[i].place;
        if (place < 0)
            continue;
        ++placed;
        std::vector<double> others = perPlace[(size_t) place];
        others.erase (std::find (others.begin(), others.end(), levels[i]));
        if (others.size() < 3)
            continue;
        off[i] = levels[i] - middleOf (others);
        judged[i] = 1;
        sizes.push_back (std::abs (off[i]));
    }
    if ((int) sizes.size() * 2 < placed || sizes.size() < 8 || middleOf (sizes) > even)
        return;

    out.loudness = true;
    for (size_t i = 0; i < strums; ++i)
    {
        if (! judged[i] || std::abs (off[i]) > other)
            continue;
        // A part that is louder as a whole is meant that way.
        std::vector<double> around;
        for (size_t j = 0; j < strums; ++j)
            if (judged[j] && j != i && std::abs (take.at[j] - take.at[i]) <= take.beatsInBar)
                around.push_back (off[j]);
        const double stray = off[i] - (around.size() < 4 ? 0.0 : middleOf (around));
        const double tooMuch = std::max (0.0, std::abs (stray) - alive);
        out.moves[i].gain = std::clamp (stray > 0.0 ? -tooMuch : tooMuch, -most, most);
    }
}

/** Where the strums belong, with the tempo that this shows. Returns how many of them have a place, 0 to 1. */
double placeStrums (Take& take, Fit& fit, Tempo& tempo, bool halfIsEmpty, Rules rules)
{
    const double length = tempo.length();
    for (int round = 0; round < 3; ++round)
    {
        take.count (tempo);
        fit = divideBeat (take, length, halfIsEmpty, rules);
        fitBar (take, fit, length);
        choosePlaces (take, fit, length);
        followStrums (take, fit, tempo);
    }
    take.count (tempo);
    fitBar (take, fit, length);
    choosePlaces (take, fit, length);

    double placed = 0.0, all = 0.0;
    for (size_t i = 0; i < take.strums.size(); ++i)
    {
        all += take.strums[i].strength;
        placed += fit.belongs[i] >= clear ? take.strums[i].strength : 0.0;
    }
    return placed / std::max (all, 1.0e-9);
}

/** Every strum onto the strict grid, also those without a clear place. */
void findGrid (const Take& take, const Fit& fit, double beat, int grid, Rules rules, Correction& out)
{
    const bool asBefore = rules != Rules::now;
    // Any place that such a player could have meant, not only those that come back.
    std::vector<double> written = fit.written;
    const bool triplets = std::any_of (written.begin(), written.end(), [] (double w) { return std::abs (4.0 * w - std::round (4.0 * w)) > 0.01; });
    for (const double w : triplets ? std::vector<double> { 1.0 / 3.0, 2.0 / 3.0 } : std::vector<double> { 0.25, 0.5, 0.75 })
        if (std::none_of (written.begin(), written.end(), [w] (double x) { return std::abs (x - w) < 0.01; }))
            written.push_back (w);
    if (grid > 0)
    {
        written.clear();
        for (int k = 0; k < grid; ++k)
            written.push_back ((double) k / grid);
    }
    written.push_back (1.0);

    const auto used = [&] (double w) { return w == 1.0 || std::any_of (fit.written.begin(), fit.written.end(), [w] (double x) { return std::abs (x - w) < 0.01; }); };

    const size_t strums = take.at.size();
    std::vector<double> taken;                  // beats
    std::vector<char> placed (strums, 0);
    for (size_t i = 0; i < strums; ++i)
        if (out.moves[i].place >= 0 && (grid == 0 || std::any_of (written.begin(), written.end(), [&] (double w) { return std::abs (w - fit.written[(size_t) inBar (fit.slot[i], fit.parts)]) < 0.01; })))
        {
            const int place = inBar (fit.slot[i], fit.parts);
            taken.push_back ((fit.slot[i] - place) / fit.parts + fit.written[(size_t) place]);
            out.moves[i].grid = out.firstBar + taken.back() * beat;
            placed[i] = 1;
        }

    // The louder ones choose first.
    std::vector<size_t> order;
    for (size_t i = 0; i < strums; ++i)
        if (! placed[i])
            order.push_back (i);
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return take.strums[a].strength > take.strums[b].strength; });
    for (const size_t i : order)
    {
        // Where it is after the usual correction, since that has the tempo straightened out.
        const double at = (out.moves[i].to - out.firstBar) / beat, whole = std::floor (at);
        // Between a place that this player uses all the time and one that hardly ever comes, a strum in the middle was meant
        // for the first: an early eighth among eighths, not a lone sixteenth. A strum close to a rare place stays there.
        std::vector<std::pair<double, double>> wanted;                          // how far-fetched, and where
        for (const double w : written)
            for (const double beatsLater : { -1.0, 0.0, 1.0 })
            {
                if (w == 1.0 || (beatsLater != 0.0 && asBefore))
                    continue;
                const double off = (whole + beatsLater + w - at) * beat / astray;
                wanted.emplace_back (0.5 * off * off + (rules == Rules::upTo031 || used (w) ? 0.0 : unusual), whole + beatsLater + w);
            }
        if (asBefore)
            wanted.emplace_back (0.5 * std::pow ((whole + 1.0 - at) * beat / astray, 2.0), whole + 1.0);         // of two equally near places the first one
        std::sort (wanted.begin(), wanted.end());
        // Two sounds can't be in one place. The softer one, a scratch or a flam, stays with the strum next to it.
        // So does what is much softer than a strum right next to it.
        double nearest = 0.0, grid = 0.0;
        bool free = false;
        for (size_t k = 0; k < wanted.size() && ! free && (k == 0 || (! asBefore && std::abs (wanted[k].second - at) * beat < nextBest)); ++k)
        {
            nearest = wanted[k].second;
            grid = out.firstBar + nearest * beat;
            free = std::none_of (taken.begin(), taken.end(), [&] (double t) { return std::abs (t - nearest) < 0.01; });
            for (size_t j = 0; j < strums && free; ++j)
                free = ! placed[j] || ((j < i) == (out.moves[j].grid < grid)
                                       && (std::abs (take.strums[j].seconds - take.strums[i].seconds) > 0.09 || take.strums[i].strength > 0.5 * take.strums[j].strength));
        }
        if (free)
        {
            taken.push_back (nearest);
            out.moves[i].grid = grid;
            placed[i] = 1;
        }
    }
    for (size_t i = 0; i < strums; ++i)
    {
        if (placed[i])
            continue;
        size_t with = i;
        for (size_t j = 0; j < strums; ++j)
            if (placed[j] && (with == i || std::abs (take.at[j] - take.at[i]) < std::abs (take.at[with] - take.at[i])))
                with = j;
        out.moves[i].grid = out.moves[i].from + out.moves[with].grid - out.moves[with].from;
    }
}

/** Every strum as loud as its place usually is, or as the take, where too few strums say how loud that is. */
void findEvenLoudness (const AudioData& audio, const Take& take, Correction& out)
{
    constexpr double most = 9.0;            // dB, the largest correction
    constexpr double other = 12.0;          // dB softer is a muted string or a scratch, and stays one
    const std::vector<double> levels = measureLevels (audio, take.strums);
    std::vector<double> all;
    std::vector<std::vector<double>> perPlace (out.places.size());
    for (size_t i = 0; i < levels.size(); ++i)
        if (const int place = out.moves[i].place; place >= 0)
        {
            all.push_back (levels[i]);
            perPlace[(size_t) place].push_back (levels[i]);
        }
    const double usual = middleOf (all);
    for (size_t i = 0; i < levels.size(); ++i)
    {
        const int place = out.moves[i].place;
        const double wanted = place >= 0 && perPlace[(size_t) place].size() >= 4 ? middleOf (perPlace[(size_t) place]) : usual;
        // Without a place it is only held down, never raised.
        if (const double gain = wanted - levels[i]; gain < other && (gain < 0.0 || place >= 0))
            out.moves[i].gridGain = std::clamp (gain, -most, most);
    }
}

} // namespace

Correction findCorrection (const AudioData& audio, const std::vector<Strum>& strums, const Reading& reading, double songBpm, Rules rules, int grid)
{
    if (reading.isShort)
    {
        Correction out = correctShort (strums, reading, songBpm, grid);
        if (! out.moves.empty())
        {
            out.clear = true;
            Take take;
            take.strums = strums;
            findEvenLoudness (audio, take, out);
        }
        return out;
    }

    Correction out;
    out.beatsInBar = reading.beatsInBar;
    if (strums.size() < 8 || reading.beats.size() < 4)
        return out;

    Take take;
    take.strums = strums;
    take.beatsInBar = std::max (1, reading.beatsInBar);
    take.firstBar = reading.firstBar;
    Tempo tempo { reading.beats, reading.pauses };
    Fit fit;
    constexpr double enough = 0.6;
    out.clear = placeStrums (take, fit, tempo, false, rules) >= enough;
    if (! out.clear && rules == Rules::upTo031)
        return out;
    if (! out.clear)
    {
        tempo = { reading.beats, reading.pauses };
        out.clear = placeStrums (take, fit, tempo, true, rules) >= enough;
    }
    if (! out.clear)                            // the few places that there are would be chance
    {
        tempo = { reading.beats, reading.pauses };
        take.count (tempo);
        std::fill (fit.belongs.begin(), fit.belongs.end(), 0.0);
    }

    // A tempo that is nearly a whole number is that number: it was set in some project.
    const double own = measureTempo (take, fit, tempo), whole = std::round (own);
    out.bpm = std::abs (whole / own - 1.0) < 0.005 ? whole : own;
    if (songBpm > 0.0 && std::abs (songBpm / own - 1.0) < 0.08)
        out.bpm = songBpm;
    const double beat = 60.0 / out.bpm;

    const int slots = fit.parts * take.beatsInBar;
    std::vector<int> placeOf ((size_t) slots, -1);
    for (size_t i = 0; i < strums.size(); ++i)
    {
        Move move;
        move.from = strums[i].seconds;
        if (fit.belongs[i] >= clear)
        {
            const int slot = inBar (fit.slot[i], slots), place = slot % fit.parts;
            int& known = placeOf[(size_t) slot];
            if (known < 0)
            {
                known = (int) out.places.size();
                out.places.push_back ({ slot / fit.parts + fit.written[(size_t) place], fit.lateInBar[(size_t) slot], 0.0, 0 });
            }
            ++out.places[(size_t) known].strums;
            move.place = known;
            move.to = ((fit.slot[i] - place) / fit.parts + fit.written[(size_t) place]) * beat + fit.lateInBar[(size_t) slot];
        }
        out.moves.push_back (move);
    }

    if (! out.clear)                            // they stay where they are between the beats
        for (size_t i = 0; i < strums.size(); ++i)
            out.moves[i].to = take.at[i] * beat;

    // The take as a whole stays where it is.
    std::vector<double> shifts;
    for (const Move& m : out.moves)
        if (m.place >= 0 || ! out.clear)
            shifts.push_back (m.from - m.to);
    out.firstBar = middleOf (shifts);
    for (Move& m : out.moves)
        m.to += out.firstBar;

    // What has no place goes along with the strums around it, and wholly with one that is close.
    constexpr double close = 0.12;          // seconds
    const int count = (int) out.moves.size();
    for (int i = 0; i < count && out.clear; ++i)
    {
        Move& m = out.moves[(size_t) i];
        if (m.place >= 0)
            continue;
        int before = i, after = i;
        while (before >= 0 && out.moves[(size_t) before].place < 0)
            --before;
        while (after < count && out.moves[(size_t) after].place < 0)
            ++after;
        const Move* a = before >= 0 ? &out.moves[(size_t) before] : &out.moves[(size_t) after];
        const Move* b = after < count ? &out.moves[(size_t) after] : a;
        const double gone = m.from - a->from, left = b->from - m.from;
        double part = b->from > a->from ? gone / (b->from - a->from) : 0.0;
        if (std::min (std::abs (gone), std::abs (left)) < close)
            part = std::abs (gone) <= std::abs (left) ? 0.0 : 1.0;
        m.to = m.from + (1.0 - part) * (a->to - a->from) + part * (b->to - b->from);
    }

    findGrid (take, fit, beat, grid, rules, out);

    // Nothing may overtake, and nothing starts before the recording does.
    constexpr double least = 0.03;
    double last = -least, lastOnGrid = -least;
    for (size_t i = 0; i < out.moves.size(); ++i)
    {
        const double gap = i == 0 ? least : std::min (least, out.moves[i].from - out.moves[i - 1].from);
        last = out.moves[i].to = std::max (out.moves[i].to, last + gap);
        lastOnGrid = out.moves[i].grid = std::max (out.moves[i].grid, lastOnGrid + gap);
    }

    correctLoudness (audio, take, out);
    findEvenLoudness (audio, take, out);
    return out;
}

void leaveAsPlayed (Correction& c, const std::vector<std::pair<double, double>>& parts)
{
    for (const auto& [from, to] : parts)
    {
        const Move* first = nullptr;
        Move* last = nullptr;
        for (Move& m : c.moves)
        {
            if (m.from < from || m.from >= to)
                continue;
            if (first == nullptr)
                first = &m;
            m.to = m.from + first->to - first->from;
            m.grid = m.from + first->grid - first->from;
            m.gain = m.gridGain = 0.0;
            last = &m;
        }
        // Nothing may overtake.
        if (last != nullptr)
            for (Move* m = last + 1; m < c.moves.data() + c.moves.size(); ++m)
            {
                const double gap = std::min (0.03, m->from - (m - 1)->from);
                m->to = std::max (m->to, (m - 1)->to + gap);
                m->grid = std::max (m->grid, (m - 1)->grid + gap);
            }
    }
}

} // namespace julienne::guitar
