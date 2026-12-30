#include "Short.h"

#include "../engine/Fft.h"

#include <array>
#include <cstdint>
#include <map>
#include <utility>

namespace julienne::guitar
{

namespace
{

// Following the tempo
constexpr double framesPerSecond = 200.0;
constexpr double slowest = 55.0, fastest = 215.0;       // BPM, without the song's tempo to go by
constexpr double usualTempo = 115.0, usualWidth = 0.16; // the same; how far from it is usual, as a logarithm
constexpr double songWidth = 0.005;             // how far the middle tempo of a take usually is from the song's
constexpr double farthest = 1.08;               // how far a beat can be from the middle tempo
constexpr double wander = 0.03;                 // and how far it usually is, as a logarithm
constexpr double tempoChange = 50.0;            // what a change of tempo from one beat to the next costs, for its logarithm
constexpr double emptyBeat = 0.3;               // what a beat without a strum costs
constexpr int nearBeat = 12;                    // frames
constexpr double bassWeight = 0.8;
constexpr double spread = 5.2;                  // frames a strum may lie off its place

// Choosing between readings
constexpr size_t fewestStrums = 8, fewestBeats = 8;
constexpr double shortest = 5.0;                // seconds. In less, only the fast tempos have enough beats to be followed
constexpr double clearlyAhead = 0.8;            // share of the best place for the count, to be sure of it
constexpr double tempoAhead = 8.0;              // what the best tempo has to be better by, to be sure of it
constexpr double cutAt = 0.02;                  // seconds: a strum this early means that the recording was trimmed to it
constexpr double trimmed = 1.0;                 // what that says for a beat on this strum, as a logarithm
constexpr double never = -1.0e6;                // where the count can't start
constexpr double fourIsUsual = 2.0;             // what another length of the bar has to be better by

/** How likely a strum is at each place within a beat of this length, as a logarithm. */
std::vector<float> placesOfStrums (int length)
{
    constexpr struct { double place, share; } places[] = { { 0.0, 0.40 }, { 0.5, 0.24 }, { 0.25, 0.07 }, { 0.75, 0.09 },
                                                           { 1.0 / 3.0, 0.03 }, { 2.0 / 3.0, 0.05 } };
    std::vector<float> out ((size_t) length);
    for (int i = 0; i < length; ++i)
    {
        double sum = 0.12;                      // anywhere at all
        for (const auto& p : places)
        {
            double off = i - p.place * length;
            off -= length * std::round (off / length);
            sum += p.share * length / (spread * 2.5066) * std::exp (-0.5 * off * off / spread / spread);
        }
        out[(size_t) i] = (float) std::log (sum);
    }
    return out;
}

/** The same for bass notes, which like to be on the beat. */
std::vector<float> placesOfBass (int length)
{
    std::vector<float> out ((size_t) length);
    for (int i = 0; i < length; ++i)
    {
        const double off = i > length / 2 ? i - length : i;
        out[(size_t) i] = (float) std::log (0.35 + length / (spread * 2.5066) * 0.65 * std::exp (-0.5 * off * off / spread / spread));
    }
    return out;
}

/** The beats lie where the strums near them are, evened out over the neighbouring beats. */
std::vector<double> moveToStrums (const std::vector<double>& beats, const std::vector<Strum>& strums)
{
    std::vector<double> out = beats;
    for (int b = 0; b < (int) beats.size(); ++b)
    {
        double weights = 0.0, sum = 0.0;
        for (const Strum& s : strums)
            for (int next = -2; next <= 2; ++next)
            {
                if (b + next < 0 || b + next >= (int) beats.size())
                    continue;
                const double off = s.seconds - beats[(size_t) (b + next)];
                if (std::abs (off) < 0.06)
                {
                    const double w = s.strength * std::exp (-0.5 * next * next / 1.5);
                    weights += w;
                    sum += w * off;
                }
            }
        if (weights > 0.0)
            out[(size_t) b] += sum / weights;
    }
    return out;
}

struct Tracked
{
    std::vector<double> beats;
    double score = -1.0e30;
};

/** The likeliest row of beats. At every moment the state is a tempo and a place within the beat; the tempo can change
    a little at each beat, but not go far from the middle one. */
Tracked track (const std::vector<Strum>& strums, double seconds, double middle)
{
    const int frames = (int) (seconds * framesPerSecond) + 1;
    std::vector<double> strength ((size_t) frames, 0.0), bass ((size_t) frames, 0.0);
    std::vector<char> close ((size_t) frames, 0);
    for (const Strum& s : strums)
    {
        const int at = std::clamp ((int) std::lround (s.seconds * framesPerSecond), 0, frames - 1);
        strength[(size_t) at] += s.strength;
        bass[(size_t) at] += s.bass;
        for (int i = std::max (0, at - nearBeat); i <= std::min (frames - 1, at + nearBeat); ++i)
            close[(size_t) i] = 1;
    }

    // Every tempo is a whole number of frames for a beat. The states of tempo k are first[k] up to first[k + 1].
    const double usual = 60.0 * framesPerSecond / middle;
    const int shortest = (int) std::floor (usual / farthest), longest = (int) std::ceil (usual * farthest);
    const int tempos = longest - shortest + 1;
    std::vector<int> first (1, 0);
    std::vector<std::vector<float>> strumPlaces, bassPlaces;
    std::vector<double> cost;                   // of a beat of this length
    for (int length = shortest; length <= longest; ++length)
    {
        first.push_back (first.back() + length);
        strumPlaces.push_back (placesOfStrums (length));
        bassPlaces.push_back (placesOfBass (length));
        const double off = std::log (length / usual) / wander;
        cost.push_back (0.5 * off * off);
    }

    std::vector<float> now ((size_t) first.back()), next (now.size());
    for (int k = 0; k < tempos; ++k)
        for (int s = first[(size_t) k]; s < first[(size_t) k + 1]; ++s)
            now[(size_t) s] = (float) (-cost[(size_t) k] - std::log ((double) (shortest + k)));

    std::vector<uint8_t> cameFrom ((size_t) frames * (size_t) tempos);
    std::vector<double> ends ((size_t) tempos), before ((size_t) tempos);
    std::vector<int> source ((size_t) tempos);
    for (int i = 0; i < frames; ++i)
    {
        // The best way into each tempo. A change costs in proportion to its size, so two passes find it.
        for (int k = 0; k < tempos; ++k)
        {
            before[(size_t) k] = ends[(size_t) k] = now[(size_t) first[(size_t) k + 1] - 1];
            source[(size_t) k] = k;
        }
        auto reach = [&] (int k, int from)
        {
            if (const double x = before[(size_t) from] - tempoChange * std::log ((double) (shortest + std::max (k, from)) / (shortest + std::min (k, from))); x > before[(size_t) k])
            {
                before[(size_t) k] = x;
                source[(size_t) k] = source[(size_t) from];
            }
        };
        for (int k = 1; k < tempos; ++k)
            reach (k, k - 1);
        for (int k = tempos - 2; k >= 0; --k)
            reach (k, k + 1);

        for (int k = 0; k < tempos; ++k)
        {
            cameFrom[(size_t) i * (size_t) tempos + (size_t) k] = (uint8_t) source[(size_t) k];
            const int start = first[(size_t) k], end = first[(size_t) k + 1];
            std::copy_backward (now.begin() + start, now.begin() + end - 1, next.begin() + end);
            next[(size_t) start] = (float) (before[(size_t) k] - cost[(size_t) k] - (close[(size_t) i] ? 0.0 : emptyBeat));

            if (strength[(size_t) i] > 0.0)
                for (int s = start; s < end; ++s)
                    next[(size_t) s] += (float) (strength[(size_t) i] * strumPlaces[(size_t) k][(size_t) (s - start)]
                                                 + bassWeight * bass[(size_t) i] * bassPlaces[(size_t) k][(size_t) (s - start)]);
        }
        std::swap (now, next);
    }

    // Back from the best end to the beginning.
    const int state = (int) (std::max_element (now.begin(), now.end()) - now.begin());
    int k = (int) (std::upper_bound (first.begin(), first.end(), state) - first.begin()) - 1;
    int place = state - first[(size_t) k];
    std::vector<double> beats;
    for (int i = frames - 1; i - place >= 0;)
    {
        const int at = i - place;
        beats.push_back (at / framesPerSecond);
        k = cameFrom[(size_t) at * (size_t) tempos + (size_t) k];
        place = shortest + k - 1;
        i = at - 1;
    }
    std::reverse (beats.begin(), beats.end());
    return { moveToStrums (beats, strums), *std::max_element (now.begin(), now.end()) };
}

/** The best row of beats near this tempo. */
Tracked trackAround (const std::vector<Strum>& strums, double seconds, double bpm)
{
    Tracked best;
    for (int step = -6; step <= 6; ++step)
    {
        const double off = 0.01 * step;
        Tracked t = track (strums, seconds, bpm * std::exp (off));
        t.score -= 0.5 * off * off / songWidth / songWidth;
        if (t.score > best.score)
            best = std::move (t);
    }
    return best;
}

/** The best rows of beats at any tempo, no two of them near each other, the likeliest first. */
std::vector<Tracked> trackAnywhere (const std::vector<Strum>& strums, double seconds, size_t most)
{
    std::vector<std::pair<double, Tracked>> all;
    for (double bpm = slowest; bpm <= fastest; bpm *= 1.02)
    {
        const double off = std::log (bpm / usualTempo) / usualWidth;
        all.emplace_back (bpm, track (strums, seconds, bpm));
        all.back().second.score -= 0.5 * off * off;
    }
    std::stable_sort (all.begin(), all.end(), [] (const auto& a, const auto& b) { return a.second.score > b.second.score; });

    std::vector<Tracked> out;
    std::vector<double> taken;
    for (auto& [bpm, t] : all)
        if (out.size() < most && std::none_of (taken.begin(), taken.end(), [bpm = bpm] (double other) { return std::abs (std::log (bpm / other)) < 0.1; }))
        {
            taken.push_back (bpm);
            out.push_back (std::move (t));
        }
    return out;
}

/** What tells where the count starts, for every strum. Each kind adds up to the same over the take. */
struct Clue
{
    enum { played, strength, bass, chord, harmony, kinds };     // chord changes over a short and over a long time
};

using Clues = std::array<double, Clue::kinds>;

/** How loud each semitone of the guitar is, every 23 ms. */
class Semitones
{
public:
    static constexpr int lowest = 40, count = 49;           // MIDI notes, E2 to E6

    explicit Semitones (const AudioData& audio) : step (0.0232)
    {
        const double rate = audio.sampleRate;
        const int size = rate > 50000.0 ? 16384 : 8192;
        Fft fft (size);
        std::vector<float> window ((size_t) size), re ((size_t) size), im ((size_t) size), scratch (2 * (size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (6.283185307 * i / size));

        // Two steps go through one transform, as its real and its imaginary part.
        const int steps = (int) (audio.frames / rate / step) + 1;
        std::vector<std::array<double, count>> levels ((size_t) steps);
        double loudest = 1.0e-12;
        for (int n = 0; n < steps; n += 2)
        {
            const int start = (int) (n * step * rate) - size / 2, other = (int) ((n + 1) * step * rate) - size / 2;
            for (int i = 0; i < size; ++i)
            {
                re[(size_t) i] = window[(size_t) i] * mono (audio, start + i);
                im[(size_t) i] = window[(size_t) i] * mono (audio, other + i);
            }
            fft.forward (re.data(), im.data(), scratch.data());
            for (int s = 0; s < count; ++s)
            {
                const double low = hertz (s - 0.5) * size / rate, high = hertz (s + 0.5) * size / rate;
                double first = 0.0, second = 0.0;
                for (int k = (int) low; k <= (int) high + 1; ++k)
                {
                    const double part = std::min (high, k + 0.5) - std::max (low, k - 0.5);
                    if (part <= 0.0)
                        continue;
                    const double a = re[(size_t) k], b = im[(size_t) k], c = re[(size_t) (size - k)], d = im[(size_t) (size - k)];
                    first += part * 0.25 * ((a + c) * (a + c) + (b - d) * (b - d));
                    second += part * 0.25 * ((b + d) * (b + d) + (c - a) * (c - a));
                }
                levels[(size_t) n][(size_t) s] = std::sqrt (first);
                loudest = std::max (loudest, std::sqrt (first));
                if (n + 1 < steps)
                {
                    levels[(size_t) n + 1][(size_t) s] = std::sqrt (second);
                    loudest = std::max (loudest, std::sqrt (second));
                }
            }
        }

        // Hearing is closer to a logarithm. Octaves are the same note.
        for (const auto& level : levels)
        {
            std::array<double, 12> notes {};
            for (int s = 0; s < count; ++s)
                notes[(size_t) ((lowest + s) % 12)] += std::log1p (level[(size_t) s] / (0.003 * loudest));
            rows.push_back (notes);
        }
    }

    /** How different the notes are after this moment from those before it, 0 to 1. */
    double changeAt (double seconds, double reach) const
    {
        const auto before = mean (seconds - reach, seconds - 0.06), after = mean (seconds + 0.08, seconds + reach + 0.08);
        double both = 0.0, a = 0.0, b = 0.0;
        for (size_t i = 0; i < 12; ++i)
        {
            both += before[i] * after[i];
            a += before[i] * before[i];
            b += after[i] * after[i];
        }
        return std::min (a, b) < quiet ? 0.0 : 1.0 - both / std::sqrt (a * b);
    }

private:
    static constexpr double quiet = 4.0;        // before the first strum everything would be a change

    static double hertz (double semitone) { return 440.0 * std::pow (2.0, (lowest + semitone - 69.0) / 12.0); }

    static float mono (const AudioData& audio, int i) { return 0.5f * (audio.at (0, i) + audio.at (1, i)); }

    std::array<double, 12> mean (double from, double to) const
    {
        const int end = std::clamp ((int) std::lround (to / step), 1, (int) rows.size());
        const int start = std::clamp ((int) std::lround (from / step), 0, end - 1);
        std::array<double, 12> sum {};
        for (int n = start; n < end; ++n)
            for (size_t i = 0; i < 12; ++i)
                sum[i] += rows[(size_t) n][i] / (end - start);
        return sum;
    }

    double step;
    std::vector<std::array<double, 12>> rows;
};

std::vector<Clues> findClues (const AudioData& audio, const std::vector<Strum>& strums)
{
    const Semitones semitones (audio);
    std::vector<Clues> out;
    Clues sums {};
    for (const Strum& s : strums)
    {
        out.push_back ({ 1.0, s.strength, s.bass, semitones.changeAt (s.seconds, 0.35), semitones.changeAt (s.seconds, 0.9) });
        for (size_t kind = 0; kind < sums.size(); ++kind)
            sums[kind] += out.back()[kind];
    }
    // Longer takes say more, but strums of one take repeat each other.
    for (Clues& c : out)
        for (size_t kind = 0; kind < sums.size(); ++kind)
            c[kind] *= std::sqrt ((double) strums.size()) / (sums[kind] + 1.0e-9);
    return out;
}

// ------------------------------------------------------------------ where the count starts

constexpr int parts = 12;                       // of a beat: sixteenths and triplets both fall on them

/** How much each clue speaks for a count that has it at these places. The numbers come from the adjusting takes of
    GuitarSet (guitar/README.md). A chord changes where a bar begins or an eighth before, a bass note is on the beat, and
    off the beat the hand is lighter. */
struct Place
{
    double part;                // twelfths of a beat
    bool inBar;                 // counted from the start of the bar, otherwise from every beat
    double strength, bass, chord, harmony;
};

constexpr Place places[] = {
    { 0.0,  false, -0.9,  1.1,  0.7,  0.4 },
    { 3.0,  false, -0.4, -0.9, -1.0,  0.3 },
    { 6.0,  false,  0.8,  0.0, -0.2, -0.4 },
    { 8.5,  false,  0.0, -0.1,  1.0,  0.0 },
    { 0.0,  true,  -3.1,  0.4,  1.1,  1.6 },
    { -6.0, true,  -0.7, -0.2,  0.8,  2.1 },
    { 24.0, true,   0.4,  0.1, -0.4, -1.1 } };  // the middle of a bar of four

/** 1 at the place, 0 from two twelfths away on. */
double nearness (double distance) noexcept
{
    distance = std::abs (distance);
    return distance < 1.0 ? 1.0 - 0.4 * distance : distance < 2.0 ? 0.6 * (2.0 - distance) : 0.0;
}

/** The distance on a circle, from -around / 2 to around / 2. */
double onCircle (double distance, double around) noexcept
{
    return distance - around * std::round (distance / around);
}

/** Which beat a moment is on, with its fraction. The first and last beat go on outside of the row. */
double beatAt (const std::vector<double>& beats, double seconds)
{
    const size_t i = std::clamp<size_t> ((size_t) (std::upper_bound (beats.begin(), beats.end(), seconds) - beats.begin()), 1, beats.size() - 1);
    return (double) (i - 1) + (seconds - beats[i - 1]) / (beats[i] - beats[i - 1]);
}

struct Heard
{
    double at;                  // in twelfths of a beat
    Clues clues;
};

/** How well a bar of this length fits that starts here, in twelfths of a beat. */
double fitOfBar (const std::vector<Heard>& strums, int beatsInBar, int start)
{
    double sum = 0.0;
    for (const Heard& s : strums)
        for (const Place& p : places)
        {
            if (p.part == 24.0 && beatsInBar != 4)
                continue;
            if (const double near = nearness (onCircle (s.at - start - p.part, p.inBar ? beatsInBar * parts : parts)); near > 0.0)
                sum += near * (p.strength * s.clues[Clue::strength] + p.bass * s.clues[Clue::bass]
                               + p.chord * s.clues[Clue::chord] + p.harmony * s.clues[Clue::harmony]);
        }
    return sum;
}

/** How much a take is like itself this many beats later: how hard and how low the strums are, and where chords change. */
struct Likeness
{
    explicit Likeness (const std::vector<Heard>& strums)
    {
        for (const Heard& s : strums)
        {
            const int quarter = std::max (0, (int) std::floor (s.at * 4.0 / parts + 0.5));
            if (rows.size() <= (size_t) quarter / 4)
                rows.resize ((size_t) quarter / 4 + 1);
            for (size_t kind = 0; kind < Clue::kinds; ++kind)
                rows[(size_t) quarter / 4][(size_t) (quarter % 4)][kind] += s.clues[kind];
        }

        // Only what differs from the usual beat counts, each kind with the same weight.
        for (size_t kind = 0; kind < Clue::kinds; ++kind)
        {
            double squares = 0.0;
            for (size_t q = 0; q < 4; ++q)
            {
                double sum = 0.0;
                for (const auto& row : rows)
                    sum += row[q][kind];
                for (auto& row : rows)
                {
                    row[q][kind] -= sum / (double) rows.size();
                    squares += row[q][kind] * row[q][kind];
                }
            }
            for (auto& row : rows)
                for (auto& quarter : row)
                    quarter[kind] /= std::sqrt (squares) + 1.0e-9;
        }
    }

    double after (int beats, size_t firstKind, size_t lastKind) const
    {
        double both = 0.0, a = 0.0, b = 0.0;
        for (size_t i = 0; i + (size_t) beats < rows.size(); ++i)
            for (size_t q = 0; q < 4; ++q)
                for (size_t kind = firstKind; kind <= lastKind; ++kind)
                {
                    const double x = rows[i][q][kind], y = rows[i + (size_t) beats][q][kind];
                    both += x * y;
                    a += x * x;
                    b += y * y;
                }
        return (int) rows.size() > beats + 2 ? both / std::sqrt (a * b + 1.0e-12) : 0.0;
    }

    double ofBar (int beats) const
    {
        return 1.6 * after (beats, Clue::strength, Clue::bass) + 5.3 * after (2 * beats, Clue::strength, Clue::bass)
             + 4.4 * after (beats, Clue::chord, Clue::harmony) + 10.5 * after (2 * beats, Clue::chord, Clue::harmony);
    }

    std::vector<std::array<Clues, 4>> rows;     // for every beat and quarter of a beat
};

/** Most strums would fall a twelfth of a beat beside every sixteenth and triplet. Nobody plays like that, so the count
    can't start here, and no correction would find a place for them. */
bool isBesideAll (const std::vector<Heard>& strums, int start)
{
    int beside = 0;
    for (const Heard& s : strums)
    {
        const int part = (int) std::lround (std::abs (onCircle (s.at - start, parts)));     // 1 and 5 are also 11 and 7
        beside += part == 1 || part == 5;
    }
    return beside > 0.6 * (double) strums.size();
}

/** Strums on the second third of a beat: three equal eighths, not a swung pair. */
bool hasThreeEighths (const std::vector<Heard>& strums, int start)
{
    double sum = 0.0;
    for (const Heard& s : strums)
        sum += std::abs (onCircle (s.at - start - 4.0, parts)) < 1.0;
    return sum > 0.15 * (double) strums.size();
}

int lengthOfBar (const Likeness& likeness, bool threeEighths)
{
    int best = 4;
    double most = likeness.ofBar (4) + fourIsUsual;
    for (const int beats : { 3, 5 })
        if (const double x = likeness.ofBar (beats); x > most)
        {
            most = x;
            best = beats;
        }

    // Two bars of 6/8 are like two others just as well, so four beats can't lose against two. But then the chords of
    // two beats already come back.
    const double two = likeness.after (2, Clue::chord, Clue::harmony), four = likeness.after (4, Clue::chord, Clue::harmony);
    return best == 4 && two > 0.25 && two > 0.6 * four && threeEighths ? 2 : best;
}

struct Count
{
    std::vector<Reading> readings;
    double fit = 0.0;           // how well a bar of four fits on these beats, to compare one tempo with another
};

/** Up to four different places for the count on the same row of beats, two at least, the likeliest first. */
Count placeCount (const std::vector<double>& row, double seconds, const std::vector<Strum>& strums, const std::vector<Clues>& clues)
{
    std::vector<Heard> heard;
    for (size_t i = 0; i < strums.size(); ++i)
        heard.push_back ({ parts * beatAt (row, strums[i].seconds), clues[i] });

    auto fitsOfBar = [&heard] (int beatsInBar)
    {
        std::vector<double> out;
        for (int start = 0; start < beatsInBar * parts; ++start)
            out.push_back (fitOfBar (heard, beatsInBar, start));
        return out;
    };

    // First as if in bars of four, to know the beat. Then the length of the bar, and the count once more.
    const Likeness likeness (heard);
    std::vector<double> fits = fitsOfBar (4);
    const auto four = std::max_element (fits.begin(), fits.end());
    Count out;
    out.fit = 4.0 * *four + likeness.ofBar (4);
    const int beatsInBar = lengthOfBar (likeness, hasThreeEighths (heard, (int) (four - fits.begin()) % parts));
    if (beatsInBar != 4)
        fits = fitsOfBar (beatsInBar);

    // Who trims a recording cuts it right before a beat, more often than between two.
    if (strums.front().seconds < cutAt)
        for (int start = 0; start < (int) fits.size(); ++start)
            fits[(size_t) start] += trimmed * nearness (onCircle (heard.front().at - start, parts));
    for (int start = 0; start < (int) fits.size(); ++start)
        if (isBesideAll (heard, start))
            fits[(size_t) start] = never;

    const double best = *std::max_element (fits.begin(), fits.end());
    double all = 0.0;
    for (double& f : fits)
        all += f = std::exp (f - best);

    for (int n = 0; n < 4; ++n)
    {
        const int start = (int) (std::max_element (fits.begin(), fits.end()) - fits.begin()), part = start % parts;
        if (n >= 2 && fits[(size_t) start] <= 0.0)          // the rest are places where it can't start
            break;

        // A twelfth more or less is still the same beat.
        double share = 0.0;
        for (int i = 0; i < (int) fits.size(); ++i)
            if (std::abs (onCircle (i - part, parts)) < 1.5)
            {
                share += fits[(size_t) i];
                fits[(size_t) i] = -1.0;
            }

        Reading r;
        r.beatsInBar = beatsInBar;
        r.firstBar = start / parts;
        for (int i = -1; i < (int) row.size(); ++i)         // the count can begin before the row and end after it
        {
            const size_t next = std::clamp<size_t> ((size_t) (i + 1), 1, row.size() - 1);
            const double length = row[next] - row[next - 1], beat = (i < 0 ? row[0] - length : row[(size_t) i]) + length * part / parts;
            if (beat < 0.0 || beat > seconds)
                continue;
            if (i < 0)
                r.firstBar = (r.firstBar + 1) % beatsInBar;
            r.beats.push_back (beat);
        }
        r.beats = moveToStrums (r.beats, strums);
        r.sure = n == 0 && share > clearlyAhead * all;
        out.readings.push_back (std::move (r));
    }
    return out;
}

/** Bars of four counted twice as fast. */
Reading doubled (const Reading& r)
{
    Reading out { {}, 4, 2 * r.firstBar % 4, false };
    for (size_t i = 0; i < r.beats.size(); ++i)
    {
        out.beats.push_back (r.beats[i]);
        if (i + 1 < r.beats.size())
            out.beats.push_back (0.5 * (r.beats[i] + r.beats[i + 1]));
    }
    return out;
}

/** And half as fast: only the first and the third beat of the bar. */
Reading halved (const Reading& r)
{
    Reading out { {}, 4, r.firstBar / 2, false };
    for (size_t i = (size_t) r.firstBar % 2; i < r.beats.size(); i += 2)
        out.beats.push_back (r.beats[i]);
    return out;
}

} // namespace

/*  1. Follow the tempo (track). That gives evenly spaced beats, but any part of a beat could be the one that counts.
    2. Try the count at all twelfths of a beat and all beats of the bar (placeCount). Chord changes say the most.
    3. The length of the bar is where the take is most like itself again (lengthOfBar).
    The numbers behind it are in guitar/README.md. */
std::vector<Reading> findBeats (const AudioData& audio, const std::vector<Strum>& strums, double songBpm)
{
    // What is too short to follow is counted as it stands. The result is only a suggestion.
    auto shortly = [&]
    {
        std::vector<Reading> out = countShort (strums, songBpm);
        if (out.empty())
            out.push_back ({ {}, 4, 0, false });
        return out;
    };
    const double seconds = audio.frames / audio.sampleRate;
    if (strums.size() < fewestStrums || seconds < shortest)
        return shortly();
    const std::vector<Clues> clues = findClues (audio, strums);

    if (songBpm > 0.0)
    {
        const Tracked t = trackAround (strums, seconds, std::clamp (songBpm, 30.0, 300.0));
        if (t.beats.size() < fewestBeats)
            return shortly();
        std::vector<Reading> out = placeCount (t.beats, seconds, strums, clues).readings;
        if (out[0].beatsInBar == 4)
        {
            out.push_back (doubled (out[0]));
            out.push_back (halved (out[0]));
        }
        return out;
    }

    // The strums alone fit many tempos nearly as well. Where bars can be heard in them, the tempo is right.
    struct Candidate
    {
        double score;
        Count count;
    };
    std::vector<Candidate> candidates;
    for (const Tracked& t : trackAnywhere (strums, seconds, 12))
        if (t.beats.size() >= fewestBeats)
        {
            candidates.push_back ({ t.score, placeCount (t.beats, seconds, strums, clues) });
            candidates.back().score += candidates.back().count.fit;
        }
    if (candidates.empty())
        return shortly();
    std::stable_sort (candidates.begin(), candidates.end(), [] (const Candidate& a, const Candidate& b) { return a.score > b.score; });

    // The first suggestion is the same tempo with another count, and then come other tempos.
    std::vector<Reading> out { candidates[0].count.readings[0], candidates[0].count.readings[1] };
    for (size_t i = 1; i < std::min<size_t> (3, candidates.size()); ++i)
    {
            out.push_back (candidates[i].count.readings[0]);
        out.back().sure = false;
    }
    out[0].sure = out[0].sure && candidates.size() > 1 && candidates[0].score > candidates[1].score + tempoAhead;
    return out;
}

namespace
{

/** The first strum of every attempt. */
std::vector<size_t> attemptsIn (const std::vector<Strum>& strums)
{
    std::vector<size_t> out { 0 };
    if (strums.size() < 2 * fewestStrums)
        return out;
    std::vector<double> apart;
    for (size_t i = 1; i < strums.size(); ++i)
        apart.push_back (strums[i].seconds - strums[i - 1].seconds);
    std::vector<double> sorted = apart;
    std::sort (sorted.begin(), sorted.end());
    const double least = std::max (1.8, 2.5 * sorted[sorted.size() * 9 / 10]);      // whoever lets chords ring isn't pausing
    for (size_t i = 0; i < apart.size(); ++i)
        if (apart[i] > least && i + 1 - out.back() >= (size_t) fewestStrums && strums.size() - i - 1 >= (size_t) fewestStrums)
            out.push_back (i + 1);
    return out;
}

AudioData partOf (const AudioData& a, int from, int to)
{
    AudioData out;
    out.sampleRate = a.sampleRate;
    out.channels = a.channels;
    out.frames = to - from;
    const auto first = (long) from * a.channels, last = (long) to * a.channels;
    if (a.is16Bit())
        out.pcm16.assign (a.pcm16.begin() + first, a.pcm16.begin() + last);
    else
        out.pcmFloat.assign (a.pcmFloat.begin() + first, a.pcmFloat.begin() + last);
    return out;
}

/** Beats at any distance from the first one. */
double timeOf (const std::vector<double>& beats, double at)
{
    const size_t i = (size_t) std::clamp ((int) std::floor (at), 0, (int) beats.size() - 2);
    return beats[i] + (at - (double) i) * (beats[i + 1] - beats[i]);
}

struct Attempt
{
    AudioData audio;
    std::vector<Strum> strums;
    double begins = 0.0;
    std::map<int, std::vector<Reading>> known;              // by the tempo that was asked for

    const std::vector<Reading>& at (double bpm)
    {
        const auto [found, isNew] = known.try_emplace ((int) std::lround (1000.0 * bpm));
        if (isNew)
            found->second = findBeats (audio, strums, bpm);
        return found->second;
    }
};

/** The next attempt behind `out`, which goes up to its last strum. False if the bars can't meet in the pause. */
bool append (Reading& out, double lastStrum, const Reading& next, const Attempt& attempt)
{
    const double length = 60.0 / out.bpm();
    while (out.beats.size() > 3 && out.beats.back() > lastStrum + 0.1 * length)
        out.beats.pop_back();
    size_t skipped = 0;
    while (skipped + 3 < next.beats.size() && next.beats[skipped + 1] < attempt.strums.front().seconds + 0.1 * length)
        ++skipped;
    const int before = (int) out.beats.size() - 1 - out.firstBar, after = (int) skipped - next.firstBar, inBar = out.beatsInBar;
    const double pause = next.beats[skipped] + attempt.begins - out.beats.back();
    int beats = (int) std::floor (pause / length + 0.1);
    while (beats > 0 && (before + beats - after) % inBar != 0)
        --beats;                                            // rather a beat less than one more: the pause has room to get shorter
    if (beats <= 0)
        return false;
    const int from = (int) out.beats.size() - 1;
    const double last = out.beats.back();
    for (int b = 1; b < beats; ++b)
        out.beats.push_back (last + pause * b / beats);
    out.pauses.push_back ({ from, from + beats });
    for (size_t b = skipped; b < next.beats.size(); ++b)
        out.beats.push_back (next.beats[b] + attempt.begins);
    return true;
}

} // namespace

std::vector<Reading> findBeatsOfAttempts (const AudioData& audio, const std::vector<Strum>& strums, double songBpm)
{
    const std::vector<size_t> first = attemptsIn (strums);
    auto asOne = [&] { return findBeats (audio, strums, songBpm); };
    if (first.size() < 2)
        return asOne();

    std::vector<Attempt> attempts (first.size());
    size_t longest = 0;
    auto cutBefore = [&] (size_t strum) { return std::max (0, (int) ((strums[strum].seconds - 0.1) * audio.sampleRate)); };
    for (size_t i = 0; i < first.size(); ++i)
    {
        const size_t end = i + 1 < first.size() ? first[i + 1] : strums.size();
        const int from = i == 0 ? 0 : cutBefore (first[i]), to = end < strums.size() ? cutBefore (end) : audio.frames;
        attempts[i].audio = partOf (audio, from, to);
        attempts[i].begins = from / audio.sampleRate;
        for (size_t s = first[i]; s < end; ++s)
        {
            attempts[i].strums.push_back (strums[s]);
            attempts[i].strums.back().seconds -= attempts[i].begins;
        }
        if (attempts[i].strums.size() > attempts[longest].strums.size())
            longest = i;
    }

    // The longest one says most about the tempo, and the others are counted at that.
    const std::vector<Reading> main = attempts[longest].at (songBpm);
    if (main.front().beats.size() < 4 || main.front().isShort)
        return asOne();
    std::vector<Reading> out;
    for (const Reading& r : main)
    {
        const double bpm = r.bpm();
        if (r.beats.size() < 4 || bpm <= 0.0)
            continue;
        Reading all;
        all.beatsInBar = r.beatsInBar;
        all.sure = r.sure;
        bool good = true;
        for (size_t i = 0; i < attempts.size() && good; ++i)
        {
            Attempt& a = attempts[i];
            Reading mine = r;
            if (i != longest)
            {
                mine = a.at (bpm).front();
                if (good = mine.beats.size() >= 4 && std::abs (mine.bpm() / bpm - 1.0) < 0.15; ! good)
                    break;
                // Whoever says that the count starts elsewhere in one attempt means it for all of them.
                const Reading& usual = main.front();
                double later = 0.0;
                if (std::abs (usual.bpm() / bpm - 1.0) < 0.04)
                    later = std::fmod (beatAt (usual.beats, timeOf (r.beats, r.firstBar)) - usual.firstBar + 4.0 * r.beatsInBar, (double) r.beatsInBar);
                const int whole = (int) std::floor (later + 0.02);
                const double part = later - whole;
                mine.firstBar = ((mine.firstBar + whole) % r.beatsInBar + r.beatsInBar) % r.beatsInBar;
                if (part > 0.04)
                {
                    std::vector<double> moved;
                    for (size_t b = 0; b + 1 < mine.beats.size(); ++b)
                        moved.push_back (timeOf (mine.beats, (double) b + part));
                    mine.beats = std::move (moved);
                }
                all.sure = all.sure && a.at (bpm).front().sure && mine.beatsInBar == r.beatsInBar;
            }
            if (i == 0)
            {
                all.beats = mine.beats;
                all.firstBar = mine.firstBar;
            }
            else
                good = append (all, attempts[i - 1].begins + attempts[i - 1].strums.back().seconds, mine, a);
        }
        if (good)
            out.push_back (std::move (all));
        else if (&r == &main.front())
            break;
    }
    if (out.size() < 2)
        return asOne();
    for (size_t i = 1; i < out.size(); ++i)
        out[i].sure = false;
    return out;
}

} // namespace julienne::guitar
