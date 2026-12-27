#include "Strums.h"

#include "../engine/Fft.h"

namespace julienne::guitar
{

namespace
{

constexpr double hop = 0.005;               // seconds from one spectrum to the next
constexpr double apart = 0.06;              // seconds: what begins closer together is one strum, however long the hand takes
constexpr double clearEnough = 0.075;       // of what the clear strums of the take reach. Lower finds softer strums, and more that are none

/** How loud each pitch is, every 5 ms. Two bands for each fret, so that a new note shows even while others ring. */
struct Spectra
{
    int bands = 0, frames = 0;
    std::vector<float> level;               // 0 = nothing, about 1 = as loud as it gets in this take

    float at (int frame, int band) const noexcept { return level[(size_t) frame * (size_t) bands + (size_t) band]; }
};

double partOf (std::vector<double> values, double part)
{
    if (values.empty())
        return 0.0;
    const auto at = values.begin() + (std::ptrdiff_t) (part * (double) (values.size() - 1));
    std::nth_element (values.begin(), at, values.end());
    return *at;
}

float bothSides (const AudioData& audio, int position) noexcept
{
    return 0.5f * (audio.at (0, position) + audio.at (1, position));
}

Spectra measureSpectra (const AudioData& audio)
{
    // 93 ms tell neighbouring notes apart. Shorter ones hear every scratch as something new.
    const int size = 1 << (int) std::lround (std::log2 (audio.sampleRate * 0.093));
    const Fft fft (size);

    std::vector<int> edge;
    for (double hz = 70.0; hz < std::min (16000.0, 0.45 * audio.sampleRate); hz *= std::pow (2.0, 1.0 / 24.0))
    {
        const int bin = std::max (1, (int) std::lround (hz * size / audio.sampleRate));
        if (edge.empty() || bin > edge.back())
            edge.push_back (bin);
    }

    Spectra out;
    out.bands = (int) edge.size() - 1;
    out.frames = (int) (audio.frames / (hop * audio.sampleRate)) + 1;
    out.level.resize ((size_t) out.frames * (size_t) out.bands);

    std::vector<float> window ((size_t) size), re ((size_t) size), im ((size_t) size), scratch ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (6.2831853f * ((float) i + 0.5f) / (float) size);

    std::vector<double> loudest ((size_t) out.frames, 0.0);
    for (int f = 0; f < out.frames; f += 2)
    {
        // Two spectra for the price of one: this one travels as the real part and the next one as the imaginary part.
        const int first = (int) std::lround (f * hop * audio.sampleRate) - size / 2, second = (int) std::lround ((f + 1) * hop * audio.sampleRate) - size / 2;
        for (int i = 0; i < size; ++i)
        {
            re[(size_t) i] = bothSides (audio, first + i) * window[(size_t) i];
            im[(size_t) i] = bothSides (audio, second + i) * window[(size_t) i];
        }
        fft.forward (re.data(), im.data(), scratch.data());

        for (int b = 0; b < out.bands; ++b)
        {
            float power[2] {};
            for (int k = edge[(size_t) b]; k < edge[(size_t) b + 1]; ++k)
            {
                const size_t p = (size_t) k, m = (size_t) (size - k);
                const float evenRe = re[p] + re[m], evenIm = im[p] - im[m], oddRe = im[p] + im[m], oddIm = re[m] - re[p];
                power[0] += evenRe * evenRe + evenIm * evenIm;
                power[1] += oddRe * oddRe + oddIm * oddIm;
            }
            for (int i = 0; i < 2 && f + i < out.frames; ++i)
            {
                const float level = std::sqrt (power[i]);
                out.level[(size_t) (f + i) * (size_t) out.bands + (size_t) b] = level;
                loudest[(size_t) (f + i)] = std::max (loudest[(size_t) (f + i)], (double) level);
            }
        }
    }

    // Silence before and after the playing must not count as a part of it.
    const double most = *std::max_element (loudest.begin(), loudest.end());
    std::erase_if (loudest, [most] (double x) { return x < 0.01 * most; });
    const float loud = (float) partOf (loudest, 0.9) + 1.0e-6f;
    for (float& x : out.level)
        x = std::log10 (1.0f + 10.0f * x / loud);
    return out;
}

/** How much is new in each spectrum compared with 30 ms before. A string that is bent or shaken moves to the
    neighbouring band, and that is nothing new. */
std::vector<float> measureNews (const Spectra& in)
{
    constexpr int before = 6;
    std::vector<float> sharp ((size_t) in.frames, 0.0f), out;
    for (int f = 0; f < in.frames; ++f)
    {
        float sum = 0.0f;
        for (int b = 0; b < in.bands; ++b)
        {
            float old = 0.0f;
            for (int k = std::max (0, b - 1); f >= before && k <= std::min (in.bands - 1, b + 1); ++k)
                old = std::max (old, in.at (f - before, k));
            sum += std::max (0.0f, in.at (f, b) - old);
        }
        sharp[(size_t) f] = sum / (float) in.bands;
    }
    out = sharp;
    for (size_t f = 1; f + 1 < sharp.size(); ++f)
        out[f] = 0.4f * sharp[f] + 0.3f * (sharp[f - 1] + sharp[f + 1]);
    return out;
}

/** How much sound stays that wasn't there before. The noise of a hand that only stops the strings is soon gone. */
double measureStaying (const Spectra& in, int frame)
{
    double sum = 0.0;
    for (int b = 0; b < in.bands; ++b)
    {
        double before = 0.0, after = 0.0;
        for (int f = frame - 14; f <= frame - 5; ++f)
            before += f >= 0 ? in.at (f, b) / 10.0 : 0.0;
        for (int f = frame + 4; f <= frame + 14; ++f)
            after += f < in.frames ? in.at (f, b) / 11.0 : 0.0;
        sum += std::max (0.0, after - before);
    }
    return sum / in.bands;
}

/** The sample on which the first string begins, near a place that is right to about 20 ms. */
int findStart (const AudioData& audio, int position)
{
    const int cell = std::max (1, (int) (0.0005 * audio.sampleRate));
    constexpr int before = 16, after = 8, from = -60, to = 40;          // cells of half a ms

    // The sound shows a bass string, its slope shows a pick.
    std::vector<double> energy[2];
    float last = 0.0f;
    for (int c = from - before; c < to + after; ++c)
    {
        double sound = 0.0, slope = 0.0;
        for (int i = 0; i < cell; ++i)
        {
            const float x = bothSides (audio, position + c * cell + i);
            sound += x * x;
            slope += (x - last) * (x - last);
            last = x;
        }
        energy[0].push_back (sound);
        energy[1].push_back (slope);
    }

    // How sudden it gets louder in each place, in whichever of the two shows it better. The rough place is not far off.
    std::vector<double> sudden ((size_t) (to - from), 0.0);
    for (const std::vector<double>& e : energy)
    {
        const double floor = 1.0e-4 * *std::max_element (e.begin(), e.end()) + 1.0e-12;
        for (int c = 0; c < to - from; ++c)
        {
            double old = 0.0, fresh = 0.0;
            for (int i = 0; i < before; ++i)
                old += e[(size_t) (c + i)] / before;
            for (int i = 0; i < after; ++i)
                fresh += e[(size_t) (c + before + i)] / after;
            const double away = (c + from) / 20.0;
            sudden[(size_t) c] = std::max (sudden[(size_t) c], std::log ((fresh + floor) / (old + floor)) - 0.5 * away * away);
        }
    }

    // Less than twice as loud is no clear beginning, and the rough place stays.
    const int most = (int) (std::max_element (sudden.begin(), sudden.end()) - sudden.begin());
    if (sudden[(size_t) most] < std::log (2.0))
        return std::max (0, position);

    // The loudest string is often not the first one.
    const double enough = std::max (std::log (2.0), 0.6 * sudden[(size_t) most]);
    int first = 0;
    while (sudden[(size_t) first] < enough)
        ++first;
    while (first < most && sudden[(size_t) first + 1] >= sudden[(size_t) first])
        ++first;
    return std::max (0, position + (first + from) * cell);
}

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
    const Spectra spectra = measureSpectra (audio);
    const std::vector<float> news = measureNews (spectra);
    constexpr int near = (int) (apart / hop + 0.5);

    struct Place { int frame; double clear; };
    std::vector<Place> places;
    std::vector<double> clear;
    for (int f = 0; f < spectra.frames; ++f)
    {
        const float x = news[(size_t) f];
        bool isPeak = x > 0.001f;
        for (int k = std::max (0, f - near); isPeak && k <= std::min (spectra.frames - 1, f + near); ++k)
            isPeak = k < f ? news[(size_t) k] < x : news[(size_t) k] <= x;
        if (! isPeak)
            continue;
        places.push_back ({ f, std::sqrt (x * measureStaying (spectra, f)) });
        clear.push_back (places.back().clear);
    }

    // Takes differ in how clearly they are played, so every place is compared with the clear ones of the same take.
    const double least = clearEnough * partOf (clear, 0.85);
    std::vector<double> starts;
    for (const Place& p : places)
        if (p.clear >= least)
            starts.push_back (findStart (audio, (int) std::lround (p.frame * hop * audio.sampleRate)) / audio.sampleRate);
    return measureStrums (audio, starts);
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
