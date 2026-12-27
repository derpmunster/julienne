#include "Strums.h"

#include "../engine/HitDetector.h"

namespace julienne::guitar
{

namespace
{

constexpr double leastStrength = 0.09;      // of a hit, as the detector counts it
constexpr double sameStrum = 0.05;          // seconds from string to string
constexpr double longestStrum = 0.09;       // seconds from the first string to the last

double loudnessAt (const AudioData& audio, int position)
{
    double sum = 0.0;
    for (int i = 0; i < (int) (0.06 * audio.sampleRate); ++i)
    {
        const double x = audio.at (0, position + i);
        sum += x * x;
    }
    return std::sqrt (sum);
}

/** How much louder the lows are after this place than before it. */
double bassAt (const AudioData& audio, int position)
{
    constexpr double before = 0.05, after = 0.09;       // seconds
    const double smoothing = 1.0 - std::exp (-6.2832 * 130.0 / audio.sampleRate);

    double once = 0.0, twice = 0.0, sumBefore = 0.0, sumAfter = 0.0;
    for (int i = -(int) (before * audio.sampleRate); i < (int) (after * audio.sampleRate); ++i)
    {
        if (position + i < 0)
            continue;
        once += smoothing * (audio.at (0, position + i) - once);
        twice += smoothing * (once - twice);
        (i < 0 ? sumBefore : sumAfter) += twice * twice;
    }
    return std::max (0.0, std::sqrt (sumAfter / after) - std::sqrt (sumBefore / before));
}

double partOf (std::vector<double> values, double part)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    return values[(size_t) (part * (double) (values.size() - 1))];
}

/** Recordings differ in level, so everything is compared with the loud strums of the same take. */
void compareWithinTake (std::vector<Strum>& strums)
{
    std::vector<double> strengths, basses;
    for (const Strum& s : strums)
    {
        strengths.push_back (s.strength);
        basses.push_back (s.bass);
    }
    const double loud = partOf (strengths, 0.8) + 1.0e-9, low = partOf (basses, 0.9) + 1.0e-9;
    for (Strum& s : strums)
    {
        s.strength = std::clamp (s.strength / loud, 0.15, 1.3);
        s.bass = std::clamp (s.bass / low, 0.0, 1.3);
    }
}

} // namespace

std::vector<Strum> findStrums (const AudioData& audio)
{
    std::vector<Strum> out;
    double last = -1.0;
    for (const Hit& hit : findHits (audio))
    {
        if (hit.strength < leastStrength)
            continue;
        const double seconds = hit.position / audio.sampleRate, strength = loudnessAt (audio, hit.position);
        if (out.empty() || seconds - last > sameStrum || seconds - out.back().seconds > longestStrum)
            out.push_back ({ seconds, strength, bassAt (audio, hit.position) });
        else
            out.back().strength = std::max (out.back().strength, strength);
        last = seconds;
    }
    compareWithinTake (out);
    return out;
}

std::vector<Strum> measureStrums (const AudioData& audio, const std::vector<double>& seconds)
{
    std::vector<Strum> out;
    for (const double s : seconds)
    {
        const int position = (int) std::lround (s * audio.sampleRate);
        out.push_back ({ s, loudnessAt (audio, position), bassAt (audio, position) });
    }
    compareWithinTake (out);
    return out;
}

} // namespace julienne::guitar
