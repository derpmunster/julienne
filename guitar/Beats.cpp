#include "Beats.h"

#include <cstdint>
#include <utility>

namespace julienne::guitar
{

namespace
{

constexpr double framesPerSecond = 100.0;
constexpr double slowest = 55.0, fastest = 185.0, tempoStep = 1.02;     // BPM, and from one tempo to the next
constexpr double usualTempo = 105.0;
constexpr double tempoChange = 1.6;             // what one step of tempo from beat to beat costs
constexpr double emptyBeat = 0.5;               // what a beat without a strum costs
constexpr double bassWeight = 0.8;
constexpr double spread = 2.6;                  // frames a strum may lie off its place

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

/** The likeliest row of beats. At every moment the state is a tempo and a place within the beat; the tempo can change
    a little at each beat. expected = the tempo to look around, 0 for any. */
std::vector<double> track (const std::vector<Strum>& strums, double seconds, double expected)
{
    const int frames = (int) (seconds * framesPerSecond) + 1;
    std::vector<double> strength ((size_t) frames, 0.0), bass ((size_t) frames, 0.0);
    std::vector<char> close ((size_t) frames, 0);
    for (const Strum& s : strums)
    {
        const int at = std::clamp ((int) std::lround (s.seconds * framesPerSecond), 0, frames - 1);
        strength[(size_t) at] += s.strength;
        bass[(size_t) at] += s.bass;
        for (int i = std::max (0, at - 6); i <= std::min (frames - 1, at + 6); ++i)
            close[(size_t) i] = 1;
    }

    // The states of tempo k are first[k] up to first[k + 1], one for each frame of its beat.
    std::vector<double> lengths;
    for (double bpm = slowest; bpm <= fastest; bpm *= tempoStep)
        lengths.push_back (60.0 * framesPerSecond / bpm);
    const int tempos = (int) lengths.size();
    std::vector<int> first (1, 0);
    std::vector<std::vector<float>> strumPlaces, bassPlaces;
    for (const double length : lengths)
    {
        const int whole = (int) std::lround (length);
        first.push_back (first.back() + whole);
        strumPlaces.push_back (placesOfStrums (whole));
        bassPlaces.push_back (placesOfBass (whole));
    }

    const double around = expected > 0.0 ? expected : usualTempo, width = expected > 0.0 ? 0.06 : 0.45;
    std::vector<float> now ((size_t) first.back()), next (now.size());
    for (int k = 0; k < tempos; ++k)
    {
        const double off = std::log (60.0 * framesPerSecond / lengths[(size_t) k] / around) / width;
        for (int s = first[(size_t) k]; s < first[(size_t) k + 1]; ++s)
            now[(size_t) s] = (float) (-1.5 * off * off - std::log ((double) (first[(size_t) k + 1] - first[(size_t) k])));
    }

    std::vector<std::vector<uint8_t>> cameFrom ((size_t) frames, std::vector<uint8_t> ((size_t) tempos));
    std::vector<double> ends ((size_t) tempos);
    for (int i = 0; i < frames; ++i)
    {
        for (int k = 0; k < tempos; ++k)
            ends[(size_t) k] = now[(size_t) first[(size_t) k + 1] - 1];

        for (int k = 0; k < tempos; ++k)
        {
            double best = -1.0e30;
            int from = k;
            for (int j = std::max (0, k - 4); j <= std::min (tempos - 1, k + 4); ++j)
                if (const double x = ends[(size_t) j] - tempoChange * std::abs (j - k); x > best)
                {
                    best = x;
                    from = j;
                }
            cameFrom[(size_t) i][(size_t) k] = (uint8_t) from;

            const int start = first[(size_t) k], end = first[(size_t) k + 1];
            for (int s = end - 1; s > start; --s)
                next[(size_t) s] = now[(size_t) s - 1];
            next[(size_t) start] = (float) (best - (close[(size_t) i] ? 0.0 : emptyBeat));

            if (strength[(size_t) i] > 0.0)
                for (int s = start; s < end; ++s)
                    next[(size_t) s] = (float) (next[(size_t) s]
                                                + (strength[(size_t) i] * strumPlaces[(size_t) k][(size_t) (s - start)]
                                                   + bassWeight * bass[(size_t) i] * bassPlaces[(size_t) k][(size_t) (s - start)]));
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
        k = cameFrom[(size_t) at][(size_t) k];
        place = first[(size_t) k + 1] - first[(size_t) k] - 1;
        i = at - 1;
    }
    std::reverse (beats.begin(), beats.end());
    return moveToStrums (beats, strums);
}

/** The same count, started half a beat later. */
std::vector<double> halfBeatLater (const std::vector<double>& beats)
{
    std::vector<double> out;
    for (size_t i = 0; i + 1 < beats.size(); ++i)
        out.push_back (0.5 * (beats[i] + beats[i + 1]));
    return out;
}

} // namespace

/*  The first version, as measured in guitar/README.md. It takes every bar for four beats long and the first beat for
    the first of a bar, and it is always sure. */
std::vector<Reading> findBeats (const AudioData& audio, const std::vector<Strum>& strums, double songBpm)
{
    const double seconds = audio.frames / audio.sampleRate;

    std::vector<Reading> out (1);
    out[0].beats = track (strums, seconds, songBpm);
    if (const double bpm = out[0].bpm(); bpm > 0.0)
        for (std::vector<double> beats : { halfBeatLater (out[0].beats), track (strums, seconds, 2.0 * bpm), track (strums, seconds, 0.5 * bpm) })
        {
            out.emplace_back();
            out.back().beats = std::move (beats);
        }
    return out;
}

} // namespace julienne::guitar
