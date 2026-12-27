#include "HitDetector.h"
#include "Fft.h"

namespace julienne
{

namespace
{

/** Level per frequency band and time frame, in decades above the noise floor. */
struct BandLevels
{
    int bands = 0, frames = 0, hop = 0;
    std::vector<float> level;

    float at (int frame, int band) const noexcept { return level[(size_t) frame * (size_t) bands + (size_t) band]; }
};

BandLevels measureBands (const AudioData& audio)
{
    const int size = 1 << (int) std::lround (std::log2 (audio.sampleRate * 0.0232));
    const Fft fft (size);

    // Six bands per octave, never narrower than one bin.
    std::vector<int> edge { 1 };
    for (double hz = 40.0; edge.back() < size / 2 && hz < 17000.0; hz *= std::pow (2.0, 1.0 / 6.0))
    {
        const int bin = (int) std::lround (hz * size / audio.sampleRate);
        if (bin > edge.back())
            edge.push_back (std::min (bin, size / 2));
    }

    BandLevels out;
    out.bands = (int) edge.size() - 1;
    out.hop = (int) std::lround (audio.sampleRate * 0.0025);
    out.frames = audio.frames / out.hop + 1;
    out.level.resize ((size_t) out.frames * (size_t) out.bands);

    std::vector<float> window ((size_t) size), re ((size_t) size), im ((size_t) size), scratch ((size_t) size * 2);
    for (int i = 0; i < size; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (6.2831853f * ((float) i + 0.5f) / (float) size);

    float loudest = 1.0e-9f;

    for (int f = 0; f < out.frames; ++f)
    {
        const int start = f * out.hop - size / 2;
        for (int i = 0; i < size; ++i)
        {
            re[(size_t) i] = audio.at (0, start + i) * window[(size_t) i];
            im[(size_t) i] = audio.at (1, start + i) * window[(size_t) i];
        }
        fft.forward (re.data(), im.data(), scratch.data());

        for (int b = 0; b < out.bands; ++b)
        {
            // Left travels as the real part and right as the imaginary part:
            // bin k and its mirror together hold the power of both.
            float power = 0.0f;
            for (int k = edge[(size_t) b]; k < edge[(size_t) b + 1]; ++k)
            {
                const size_t a = (size_t) k, m = (size_t) (size - k);
                power += re[a] * re[a] + im[a] * im[a] + re[m] * re[m] + im[m] * im[m];
            }
            out.level[(size_t) f * (size_t) out.bands + (size_t) b] = power;
            loudest = std::max (loudest, power);
        }
    }

    for (float& x : out.level)
        x = std::log10 (1.0f + 1.0e5f * x / loudest);

    return out;
}

/** Mean rise over all bands against 7.5 ms earlier. Comparing with the loudest of three
    neighbouring bands keeps vibrato and gliding kicks from looking like new hits. */
std::vector<float> measureRise (const BandLevels& in)
{
    constexpr int lag = 3;
    std::vector<float> rise ((size_t) in.frames, 0.0f);

    for (int f = 0; f < in.frames; ++f)
    {
        float sum = 0.0f;
        for (int b = 0; b < in.bands; ++b)
        {
            float before = 0.0f;
            if (f >= lag)
                for (int k = std::max (0, b - 1); k <= std::min (in.bands - 1, b + 1); ++k)
                    before = std::max (before, in.at (f - lag, k));
            sum += std::max (0.0f, in.at (f, b) - before);
        }
        rise[(size_t) f] = sum / (float) in.bands;
    }

    return rise;
}

/** The sample where the attack starts, searched around a rough position.

    Two views of the sound are searched separately. The plain signal shows a bass drum,
    its slope shows a hat or a stick. Drummers play a kick and a ride "together" 5 to 15 ms
    apart, and the hit has to start with the first of them, not with the brighter one. */
class AttackFinder
{
public:
    explicit AttackFinder (const AudioData& a)
        : audio (a), cell (std::max (1, (int) (a.sampleRate * 0.00025))), perMs (a.sampleRate * 0.001 / cell)
    {
    }

    int locate (int from, int to)
    {
        const int margin = ms (10.0);
        const int cells = (to - from) / cell;
        measure (from - margin * cell, cells + 2 * margin);

        const Onset body  = steepest (energy[0], margin, cells, ms (8.0), ms (4.0));
        const Onset click = steepest (energy[1], margin, cells, ms (5.0), ms (2.0));

        const Onset* pick = body.rise > click.rise ? &body : &click;
        const Onset* other = pick == &body ? &click : &body;
        if (other->rise > 4.0f && other->cell < pick->cell)
            pick = other;

        return from + (pick->cell - margin) * cell;
    }

private:
    struct Onset { int cell; float rise; };

    int ms (double t) const noexcept { return std::max (1, (int) std::lround (t * perMs)); }

    void measure (int start, int count)
    {
        for (auto& e : energy)
            e.assign ((size_t) count, 0.0f);

        for (int c = 0; c < audio.channels; ++c)
        {
            float last = audio.at (c, start - 1);
            for (int i = 0; i < count * cell; ++i)
            {
                const float x = audio.at (c, start + i), slope = x - last;
                energy[0][(size_t) (i / cell)] += x * x;
                energy[1][(size_t) (i / cell)] += slope * slope;
                last = x;
            }
        }
    }

    static Onset steepest (const std::vector<float>& e, int first, int count, int before, int after)
    {
        const float peak = *std::max_element (e.begin(), e.end());
        const float floor = peak * 1.0e-4f + 1.0e-12f;
        Onset best { first, 0.0f };

        auto mean = [&e] (int from, int length)
        {
            float sum = 0.0f;
            for (int i = 0; i < length; ++i) sum += e[(size_t) (from + i)];
            return sum / (float) length;
        };

        for (int c = first; c < first + count; ++c)
        {
            const float rise = (mean (c, after) + floor) / (mean (c - before, before) + floor);
            if (rise > best.rise)
                best = { c, rise };
        }

        // The ratio peaks a little into the attack; walk back to where the sound leaves the background.
        const float background = mean (best.cell - before, before / 2);
        const float top = *std::max_element (e.begin() + best.cell, e.begin() + best.cell + after);
        const float threshold = 1.5f * background + 0.01f * top;
        for (int limit = before / 2; limit > 0 && best.cell > 0 && e[(size_t) best.cell - 1] > threshold; --limit)
            --best.cell;

        return best;
    }

    const AudioData& audio;
    int cell;
    double perMs;
    std::vector<float> energy[2];
};

} // namespace

std::vector<Hit> findHits (const AudioData& audio)
{
    const BandLevels bands = measureBands (audio);
    const std::vector<float> rise = measureRise (bands);
    const int frames = (int) rise.size();
    AttackFinder finder (audio);

    std::vector<Hit> hits;
    std::vector<float> around;
    constexpr int near = 6;             // 15 ms: the closest two hits may be

    for (int f = 0; f < frames; ++f)
    {
        const float x = rise[(size_t) f];
        bool isPeak = x > 0.03f;
        for (int k = std::max (0, f - near); isPeak && k <= std::min (frames - 1, f + near); ++k)
            isPeak = k < f ? rise[(size_t) k] < x : rise[(size_t) k] <= x;
        if (! isPeak)
            continue;

        // What a steady background does here. The median ignores a louder hit next door.
        const auto from = rise.begin() + std::max (0, f - 40), to = rise.begin() + std::min (frames, f + 29);
        around.assign (from, to);
        std::nth_element (around.begin(), around.begin() + (int) around.size() / 2, around.end());

        const float strength = x - 1.5f * around[around.size() / 2];
        if (strength < 0.04f)
            continue;

        const int centre = f * bands.hop;
        const int position = finder.locate (centre - (int) (0.012 * audio.sampleRate), centre + (int) (0.012 * audio.sampleRate));
        if (! hits.empty() && position - hits.back().position < (int) (0.012 * audio.sampleRate))
        {
            hits.back().strength = std::max (hits.back().strength, strength);
            continue;
        }
        hits.push_back ({ std::max (0, position), strength });
    }

    return hits;
}

std::vector<int> pickSlices (const std::vector<Hit>& hits, float sensitivity)
{
    const float threshold = 0.5f * std::pow (0.05f, sensitivity);
    std::vector<int> out { 0 };
    for (const Hit& h : hits)
        if (h.strength >= threshold && h.position > out.back())
            out.push_back (h.position);
    return out;
}

double riseAt (const AudioData& audio, int position) noexcept
{
    const int ms = std::max (1, (int) (0.001 * audio.sampleRate));
    struct Power { double whole = 1.0e-10, highs = 1.0e-10; };
    auto measure = [&] (int from, int to)
    {
        Power p;
        for (int c = 0; c < audio.channels; ++c)
        {
            float last = audio.at (c, from - 1);
            for (int i = from; i < to; ++i)
            {
                const float x = audio.at (c, i), slope = x - last;
                p.whole += (double) (x * x) / (to - from);
                p.highs += (double) (slope * slope) / (to - from);
                last = x;
            }
        }
        return p;
    };

    const Power before = measure (position - 15 * ms, position - ms);
    double most = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        const Power after = measure (position + i * 8 * ms, position + (i + 1) * 8 * ms);
        most = std::max ({ most, after.whole / before.whole, after.highs / before.highs });
    }
    return 10.0 * std::log10 (most + 1.0e-10);
}

} // namespace julienne
