#include "Short.h"

#include <array>

namespace julienne::guitar
{

namespace
{

constexpr double stray = 0.018;             // seconds a strum usually lies off its place
constexpr double wild = 0.08;               // how many lie anywhere
constexpr double tempoFreedom = 0.02;       // how far a lick usually is from the tempo that was given, as a logarithm
constexpr double farthest = 0.06;           // and the most
constexpr double tripletsAreRare = 2.0;
constexpr double usualTempo = 112.0, usualWidth = 0.28;
constexpr double firstOnBeat = 1.0;         // what the first strum says for being on the beat
constexpr int fewestBeats = 5;

/** Even places that all strums could have been meant for. */
struct Grid
{
    double beat = 0.5, start = 0.0;         // seconds; one of the places is at the start
    int parts = 4;                          // in a beat
    double score = -1.0e30;                 // how much likelier the strums are than anywhere at all, as a logarithm
};

/** How much likelier the strums are with places here than anywhere at all. */
double fitAt (const std::vector<Strum>& strums, double start, double cell)
{
    double score = 0.0;
    for (const Strum& s : strums)
    {
        const double off = std::remainder (s.seconds - start, cell);
        score += std::min (1.0, s.strength) * std::log (wild + (1.0 - wild) * cell / (stray * 2.5066) * std::exp (-0.5 * off * off / stray / stray));
    }
    return score;
}

Grid fitGrid (const std::vector<Strum>& strums, double beat, int parts)
{
    const double cell = beat / parts;
    Grid best { beat, 0.0, parts, -1.0e30 };
    const int steps = std::max (8, (int) std::ceil (cell / 0.005));
    for (int k = 0; k < steps; ++k)
    {
        const double start = cell * k / steps;
        if (const double score = fitAt (strums, start, cell); score > best.score)
        {
            best.score = score;
            best.start = start;
        }
    }
    return best;
}

Grid bestDivision (const std::vector<Strum>& strums, double beat)
{
    const Grid four = fitGrid (strums, beat, 4), three = fitGrid (strums, beat, 3);
    return three.score - tripletsAreRare > four.score ? three : four;
}

struct Guess
{
    Reading reading;
    double score;
};

/** Every place of the grid could be the one that is counted. */
std::vector<Guess> placeCount (const std::vector<Strum>& strums, const Grid& grid)
{
    constexpr std::array<double, 4> four { 0.44, 0.10, 0.32, 0.14 };
    constexpr std::array<double, 3> three { 0.55, 0.18, 0.27 };
    const double cell = grid.beat / grid.parts;
    std::vector<Guess> out;
    for (int k = 0; k < grid.parts; ++k)
    {
        const double start = grid.start + k * cell;
        double score = grid.score;
        for (const Strum& s : strums)
        {
            const int cells = (int) std::lround ((s.seconds - start) / cell);
            const int place = ((cells % grid.parts) + grid.parts) % grid.parts;
            score += std::min (1.0, s.strength) * std::log (grid.parts * (grid.parts == 4 ? four[(size_t) place] : three[(size_t) place]));
            score += place == 0 ? 0.5 * s.bass : 0.0;
            if (&s == &strums.front() && place == 0)
                score += firstOnBeat;
        }
        // The count begins with the beat of the first strum. What comes before a beat belongs to the bar before.
        Reading r { {}, 4, 0, false, true };
        const double first = start + std::floor ((strums.front().seconds + 0.5 * cell - start) / grid.beat) * grid.beat;
        const double last = strums.back().seconds + grid.beat;
        for (int b = 0; b < fewestBeats || first + b * grid.beat < last; ++b)
            r.beats.push_back (first + b * grid.beat);
        out.push_back ({ std::move (r), score });
    }
    std::stable_sort (out.begin(), out.end(), [] (const Guess& a, const Guess& b) { return a.score > b.score; });
    return out;
}

} // namespace

std::vector<Reading> countShort (const std::vector<Strum>& strums, double bpm)
{
    std::vector<Reading> out;
    if (strums.size() < 2)
        return out;
    if (bpm > 0.0)
    {
        const double beat = 60.0 / std::clamp (bpm, 30.0, 300.0);
        Grid best;
        for (int step = -12; step <= 12; ++step)
        {
            const double off = farthest * step / 12.0;
            Grid g = bestDivision (strums, beat * std::exp (off));
            g.score -= 0.5 * off * off / tempoFreedom / tempoFreedom;
            if (g.score > best.score)
                best = g;
        }
        for (Guess& g : placeCount (strums, best))
            out.push_back (std::move (g.reading));
        return out;
    }

    std::vector<Guess> all;
    std::vector<Reading> others;
    for (double tempo = 65.0; tempo < 190.0; tempo *= 1.01)
    {
        const double off = std::log (tempo / usualTempo) / usualWidth;
        std::vector<Guess> here = placeCount (strums, bestDivision (strums, 60.0 / tempo));
        here[0].score -= 0.5 * off * off;
        if (all.empty() || here[0].score > std::max_element (all.begin(), all.end(), [] (const Guess& a, const Guess& b) { return a.score < b.score; })->score)
            others = { here[1].reading };
        all.push_back (std::move (here[0]));
    }
    std::stable_sort (all.begin(), all.end(), [] (const Guess& a, const Guess& b) { return a.score > b.score; });
    for (Guess& g : all)
        if (out.size() < 5 && std::none_of (out.begin(), out.end(), [&] (const Reading& r) { return std::abs (std::log (r.bpm() / g.reading.bpm())) < 0.06; }))
            out.push_back (std::move (g.reading));
    out.insert (out.begin() + 1, others.begin(), others.end());
    return out;
}

Correction correctShort (const std::vector<Strum>& strums, const Reading& reading, double songBpm, int grid)
{
    Correction out;
    out.beatsInBar = reading.beatsInBar;
    if (strums.empty() || reading.beats.size() < 3)
        return out;
    const double own = reading.bpm(), whole = std::round (own), length = 60.0 / own;
    out.bpm = songBpm > 0.0 && std::abs (songBpm / own - 1.0) < 0.08 ? songBpm : whole;
    const double beat = 60.0 / out.bpm;

    const int parts = grid > 0 ? grid : fitAt (strums, reading.beats.front(), length / 3) - tripletsAreRare > fitAt (strums, reading.beats.front(), length / 4) ? 3 : 4;

    // The louder ones choose their places first. No two are in one place, and none overtakes another.
    const size_t count = strums.size();
    constexpr int none = -1000000;
    std::vector<int> cell (count, none);
    std::vector<size_t> order (count);
    for (size_t i = 0; i < count; ++i)
        order[i] = i;
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return strums[a].strength > strums[b].strength; });
    for (const size_t i : order)
    {
        const int wanted = (int) std::lround ((strums[i].seconds - reading.beats.front()) / length * parts);
        bool free = true;
        for (size_t j = 0; j < count && free; ++j)
            free = cell[j] == none || (j < i ? cell[j] < wanted : cell[j] > wanted);
        if (free)
            cell[i] = wanted;
    }

    std::vector<double> shifts;
    for (size_t i = 0; i < count; ++i)
        if (cell[i] != none)
            shifts.push_back (strums[i].seconds - (double) cell[i] / parts * beat);
    std::sort (shifts.begin(), shifts.end());
    const double start = shifts[shifts.size() / 2];         // the lick as a whole stays where it is
    out.firstBar = start + reading.firstBar * beat;

    const int slots = parts * reading.beatsInBar;
    std::vector<int> placeOf ((size_t) slots, -1);
    for (size_t i = 0; i < count; ++i)
    {
        Move m;
        m.from = strums[i].seconds;
        if (cell[i] != none)
        {
            m.to = start + (double) cell[i] / parts * beat;
            const int slot = (((cell[i] - reading.firstBar * parts) % slots) + slots) % slots;
            int& known = placeOf[(size_t) slot];
            if (known < 0)
            {
                known = (int) out.places.size();
                out.places.push_back ({ (double) slot / parts, 0.0, 0.0, 0 });
            }
            ++out.places[(size_t) known].strums;
            m.place = known;
        }
        out.moves.push_back (m);
    }
    for (size_t i = 0; i < count; ++i)                      // a flam or a scratch stays with the strum next to it
        if (cell[i] == none)
        {
            size_t with = i;
            for (size_t j = 0; j < count; ++j)
                if (cell[j] != none && (with == i || std::abs (strums[j].seconds - strums[i].seconds) < std::abs (strums[with].seconds - strums[i].seconds)))
                    with = j;
            out.moves[i].to = strums[i].seconds + out.moves[with].to - strums[with].seconds;
        }
    double last = -0.03;
    for (size_t i = 0; i < count; ++i)
    {
        const double gap = i == 0 ? 0.03 : std::min (0.03, strums[i].seconds - strums[i - 1].seconds);
        last = out.moves[i].to = out.moves[i].grid = std::max (out.moves[i].to, last + gap);
    }
    return out;
}

} // namespace julienne::guitar
