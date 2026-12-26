#include "Layers.h"
#include "Fft.h"
#include "ShortSounds.h"

namespace julienne
{

namespace
{

constexpr double pi = 3.14159265358979323846;

/** Keeps the band below cutoff and every step-th sample of it. Interleaved. */
struct Decimated
{
    int step, channels, count, reach;       // reach = stored samples the filter looks ahead
    std::vector<float> data;

    Decimated (const AudioData& audio, int stepToUse, double cutoff, int half)
        : step (stepToUse), channels (audio.channels), count (audio.frames / step + 1), reach (half / step + 1),
          data ((size_t) (count * channels))
    {
        std::vector<float> taps ((size_t) (2 * half + 1));
        double sum = 0.0;
        for (int i = -half; i <= half; ++i)
        {
            const double w = pi * i / (half + 1), a = 2.0 * pi * cutoff / audio.sampleRate * i;
            const double t = (0.5 + 0.5 * std::cos (w)) * (i == 0 ? 1.0 : std::sin (a) / a);
            taps[(size_t) (i + half)] = (float) t;
            sum += t;
        }
        for (float& t : taps)
            t /= (float) sum;

        std::vector<float> line ((size_t) (audio.frames + 2 * half + 1));
        for (int c = 0; c < channels; ++c)
        {
            for (int i = 0; i < audio.frames; ++i)
                line[(size_t) (i + half)] = audio.at (c, i);

            for (int i = 0; i < count; ++i)
            {
                const float* x = line.data() + (size_t) i * (size_t) step;
                float y = 0.0f;
                const int n = std::min (2 * half + 1, (int) line.size() - i * step);
                for (int k = 0; k < n; ++k)
                    y += taps[(size_t) k] * x[k];
                data[(size_t) (i * channels + c)] = y;
            }
        }
    }

    float at (int channel, int i) const noexcept
    {
        return i >= 0 && i < count ? data[(size_t) (i * channels + channel)] : 0.0f;
    }

    /** Mean power over a range given in source samples. */
    double power (int from, int to) const noexcept
    {
        const int a = std::max (0, from / step), b = std::min (count, std::max (from / step + 1, to / step));
        double e = 0.0;
        for (int i = a; i < b; ++i)
            for (int c = 0; c < channels; ++c)
                e += (double) at (c, i) * at (c, i);
        return b > a ? e / (b - a) : 0.0;
    }
};

/** Lets a sound ring on: fits an all-pole model to its end (Burg) and runs it freely.
    Burg's model is always stable, so the prediction decays and never blows up. */
void ringOn (float* x, int known, int total, int stride, int order)
{
    order = std::min (order, known / 3);
    if (order < 2)
    {
        for (int i = std::max (0, known); i < total; ++i)
            x[i * stride] = 0.0f;
        return;
    }

    std::vector<double> f ((size_t) known), b ((size_t) known), a { 1.0 };
    double energy = 0.0;
    for (int i = 0; i < known; ++i)
    {
        f[(size_t) i] = b[(size_t) i] = x[i * stride];
        energy += f[(size_t) i] * f[(size_t) i];
    }
    if (energy < 1.0e-12 * known)
        order = 0;

    for (int m = 1; m <= order; ++m)
    {
        double num = 0.0, den = 1.0e-20;
        for (int i = m; i < known; ++i)
        {
            num += f[(size_t) i] * b[(size_t) i - 1];
            den += f[(size_t) i] * f[(size_t) i] + b[(size_t) i - 1] * b[(size_t) i - 1];
        }
        const double k = -2.0 * num / den * 0.99999;

        for (int i = known - 1; i >= m; --i)
        {
            const double fi = f[(size_t) i], bi = b[(size_t) i - 1];
            f[(size_t) i] = fi + k * bi;
            b[(size_t) i] = bi + k * fi;
        }

        std::vector<double> next (a);
        next.push_back (0.0);
        for (int i = 1; i <= m; ++i)
            next[(size_t) i] += k * a[(size_t) (m - i)];
        a = std::move (next);
    }

    for (int i = known; i < total; ++i)
    {
        double y = 0.0;
        for (int k = 1; k < (int) a.size(); ++k)
            y -= a[(size_t) k] * x[(i - k) * stride];
        x[i * stride] = (float) y;
    }
}

/** Whether a hit replaces the low end instead of adding to it. An 808 that is cut off by the next one stays
    just as loud, and so does a bass line without gaps. What tells them from a note that is held through the
    hit: the older sound, continued as if nothing had happened, is not what follows.
    `since`: where that older sound began. */
bool replaces (const Decimated& low, int since, int hit, double sampleRate)
{
    const int span = low.reach + (int) (0.030 * sampleRate) / low.step;      // the filter hides the hit itself for so long
    std::vector<float> sound;

    /** The new sound that comes after `end`, as a share of what is left of the older one. */
    auto arrives = [&] (int end)
    {
        const int from = std::max (since / low.step + 1, end - 600), known = end - from;
        if (known < 60)
            return -1.0;

        double both = 0.0, older = 1.0e-12, all = 0.0;
        for (int c = 0; c < low.channels; ++c)
        {
            sound.clear();
            for (int i = from; i < end + span; ++i)
                sound.push_back (low.at (c, i));
            ringOn (sound.data(), known, known + span, 1, 20);
            for (int i = low.reach; i < span; ++i)
            {
                const double x = low.at (c, end + i), y = sound[(size_t) (known + i)];
                both += x * y;
                older += y * y;
                all += x * x;
            }
        }
        const double left = std::max (0.0, both / older), fresh = all - left * left * older;
        return fresh > 0.25 * older ? fresh / (left * left * older + 0.01 * older) : 0.0;
    };

    const int before = hit / low.step - low.reach;
    if (arrives (before) < 0.5)
        return false;
    const double chance = arrives (before - span);
    return chance >= 0.0 && chance < 0.1;
}

/** Median of the last `size` values, by keeping them sorted. */
class SlidingMedian
{
public:
    explicit SlidingMedian (int sizeToUse) : size (sizeToUse), sorted ((size_t) size, 0.0f) {}

    void fill (const float* values)
    {
        std::copy (values, values + size, sorted.begin());
        std::sort (sorted.begin(), sorted.end());
    }

    void replace (float old, float fresh) noexcept
    {
        int i = (int) (std::lower_bound (sorted.begin(), sorted.end(), old) - sorted.begin());
        i = std::min (i, size - 1);
        while (i > 0 && sorted[(size_t) i - 1] > fresh)          { sorted[(size_t) i] = sorted[(size_t) i - 1]; --i; }
        while (i < size - 1 && sorted[(size_t) i + 1] < fresh)   { sorted[(size_t) i] = sorted[(size_t) i + 1]; ++i; }
        sorted[(size_t) i] = fresh;
    }

    float value() const noexcept { return sorted[(size_t) size / 2]; }

private:
    int size;
    std::vector<float> sorted;
};

/** Cuts a layer at the anchors that restart it. */
std::vector<TonalLayer::Segment> cut (const std::vector<Anchor>& anchors, bool Anchor::* restarts, int frames)
{
    std::vector<TonalLayer::Segment> out;
    for (const Anchor& a : anchors)
        if (a.*restarts || out.empty())
        {
            if (! out.empty())
                out.back().end = a.position;
            out.push_back ({ a.position, frames, 0, 0, 0, 0 });
        }
    return out;
}

/** One stored sample of a layer, read back between its grid points like the voices do. */
class LayerReader
{
public:
    explicit LayerReader (const TonalLayer& l) : layer (l) {}

    void moveTo (int source) noexcept
    {
        while (segment + 1 < layer.segments.size() && source >= layer.segments[segment + 1].start)
            ++segment;
    }

    float read (int channel, int source) const noexcept
    {
        const TonalLayer::Segment& s = layer.segments[segment];
        const int i = source / layer.step - s.first;
        const float* taps = layer.kernel->at ((double) (source % layer.step) / layer.step);
        const float* x = layer.data.data() + s.offset;
        float y = 0.0f;
        for (int k = 0; k < Kernel::points; ++k)
        {
            const int j = i - Kernel::before + k;
            if (j >= 0 && j < s.count)
                y += taps[k] * x[j * layer.channels + channel];
        }
        return y;
    }

private:
    const TonalLayer& layer;
    size_t segment = 0;
};

//==============================================================================
TonalLayer makeBass (const Decimated& low, const std::vector<Anchor>& anchors, int frames, double sampleRate)
{
    constexpr int fftSize = TonalLayer::bassFft;
    TonalLayer layer;
    layer.step = low.step;
    layer.kernel = &Kernel::forNarrowBand();
    layer.makeUp = 0.5f;
    layer.firstBand = 40.0 * low.step / sampleRate;
    layer.channels = low.channels;
    layer.segments = cut (anchors, &Anchor::bass, frames);

    for (TonalLayer::Segment& s : layer.segments)
    {
        const int pad = fftSize / 2 + Kernel::points;
        s.fftSize = fftSize;
        s.first = s.start / low.step - pad;
        s.count = (s.end - s.start) / low.step + 2 * pad + 1;
        s.offset = layer.data.size();
        layer.data.resize (s.offset + (size_t) (s.count * layer.channels));
        float* out = layer.data.data() + s.offset;

        // The filter smears the next hit 16 ms backwards, so the real signal is used up to there
        // and its own ringing from there on.
        const int trusted = s.end >= frames ? s.end / low.step : s.end / low.step - low.reach;
        for (int c = 0; c < layer.channels; ++c)
        {
            for (int i = 0; i < s.count; ++i)
                out[i * layer.channels + c] = low.at (c, s.first + i);

            const int from = std::clamp (s.start / low.step + 1, trusted - 600, std::max (trusted - 600, trusted - 60));
            const int skip = std::max (0, from - s.first);
            ringOn (out + skip * layer.channels + c, trusted - s.first - skip, s.count - skip, layer.channels, 20);
        }
    }
    return layer;
}

/** Finds the ringing tones between 200 Hz and 8 kHz.

    In a spectrogram a tone is a horizontal line and a stick is a vertical one, so each
    point is compared with the median along time and along frequency (Fitzgerald 2010, with
    the margins of Driedger 2014 / Fierro & Valimaki 2023: what is not clearly a tone
    counts as noise). */
class ToneFinder
{
public:
    ToneFinder (int size, double rate) : fft (size), n (size), hop (size / 4), window ((size_t) size), scratch ((size_t) size * 2),
                                         along ((int) std::lround (250.0 * size / rate)), top (size / 2)
    {
        for (int i = 0; i < n; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / n));
        rolloff.resize ((size_t) top + 1);
        for (int k = 0; k <= top; ++k)
        {
            const double x = std::clamp ((k * rate / n - 7000.0) / 1000.0, 0.0, 1.0);
            rolloff[(size_t) k] = (float) (0.5 + 0.5 * std::cos (pi * x));
        }
    }

    /** in: length samples interleaved; out: the tones of the same range.
        [begin, end) is the part that belongs to this segment. */
    void separate (const std::vector<float>& in, int length, int channels, int begin, int end, float* out)
    {
        const int frames = length / hop + 1, bins = top + 1;
        spectra.resize ((size_t) frames * (size_t) n * 2);
        magnitude.resize ((size_t) frames * (size_t) bins);
        std::fill (out, out + length * channels, 0.0f);

        for (int f = 0; f < frames; ++f)
        {
            float* re = spectra.data() + (size_t) f * (size_t) n * 2;
            float* im = re + n;
            for (int i = 0; i < n; ++i)
            {
                const int at = f * hop - n / 2 + i;
                const bool inside = at >= 0 && at < length;
                re[i] = inside ? in[(size_t) (at * channels)] * window[(size_t) i] : 0.0f;
                im[i] = inside ? in[(size_t) (at * channels + channels - 1)] * window[(size_t) i] : 0.0f;
            }
            fft.forward (re, im, scratch.data());
            float* m = magnitude.data() + (size_t) f * (size_t) bins;
            for (int k = 0; k < bins; ++k)
            {
                const int j = (n - k) & (n - 1);
                m[k] = std::sqrt (re[k] * re[k] + im[k] * im[k] + re[j] * re[j] + im[j] * im[j]);
            }
        }

        // Medians along time only see frames of this segment, mirrored at its ends.
        const int firstFrame = std::clamp ((begin + hop - 1) / hop, 0, frames - 1);
        const int lastFrame = std::clamp (end / hop, firstFrame, frames - 1);
        const int span = lastFrame - firstFrame + 1;
        auto inside = [&] (int f)
        {
            if (span == 1) return firstFrame;
            int k = (f - firstFrame) % (2 * span - 2);
            if (k < 0) k += 2 * span - 2;
            return firstFrame + (k < span ? k : 2 * span - 2 - k);
        };

        const int reach = 6;
        smooth.resize (magnitude.size());
        std::vector<float> first ((size_t) (2 * reach + 1));
        SlidingMedian time (2 * reach + 1), frequency (2 * along + 1);

        for (int k = 0; k < bins; ++k)
        {
            auto value = [&] (int f) { return magnitude[(size_t) inside (f) * (size_t) bins + (size_t) k]; };
            for (int i = -reach; i <= reach; ++i)
                first[(size_t) (i + reach)] = value (firstFrame + i);
            time.fill (first.data());
            for (int f = firstFrame; f <= lastFrame; ++f)
            {
                smooth[(size_t) f * (size_t) bins + (size_t) k] = time.value();
                time.replace (value (f - reach), value (f + reach + 1));
            }
        }

        std::vector<float> column ((size_t) (bins + 2 * along + 1)), mask ((size_t) bins);
        for (int f = 0; f < frames; ++f)
        {
            const int g = std::clamp (f, firstFrame, lastFrame);
            if (f == g || f == 0)
            {
                const float* m = magnitude.data() + (size_t) g * (size_t) bins;
                for (int k = -along; k <= bins + along; ++k)
                    column[(size_t) (k + along)] = m[k < 0 ? -k : k >= bins ? 2 * bins - 2 - k : k];
                frequency.fill (column.data());
                for (int k = 0; k < bins; ++k)
                {
                    const float tone = smooth[(size_t) g * (size_t) bins + (size_t) k], around = frequency.value();
                    const float x = std::clamp ((tone / (tone + around + 1.0e-12f) - low) / (high - low), 0.0f, 1.0f);
                    mask[(size_t) k] = x * x * (3.0f - 2.0f * x) * rolloff[(size_t) k];
                    frequency.replace (column[(size_t) k], column[(size_t) (k + 2 * along + 1)]);
                }
            }

            float* re = spectra.data() + (size_t) f * (size_t) n * 2;
            float* im = re + n;
            for (int k = 0; k < bins; ++k)
            {
                const int j = (n - k) & (n - 1);
                re[k] *= mask[(size_t) k];
                im[k] *= mask[(size_t) k];
                if (j != k)
                {
                    re[j] *= mask[(size_t) k];
                    im[j] *= mask[(size_t) k];
                }
            }
            fft.inverse (re, im, scratch.data());
            for (int i = 0; i < n; ++i)
            {
                const int at = f * hop - n / 2 + i;
                if (at < 0 || at >= length)
                    continue;
                const float w = window[(size_t) i] / (1.5f * (float) n);
                out[at * channels] += re[i] * w;
                if (channels == 2)
                    out[at * channels + 1] += im[i] * w;
            }
        }
    }

private:
    static constexpr float low = 0.62f, high = 0.78f;

    Fft fft;
    int n, hop;
    std::vector<float> window, scratch, rolloff, spectra, magnitude, smooth;
    int along, top;
};

TonalLayer makeBody (const Decimated& half, const TonalLayer& bass, const std::vector<Anchor>& anchors, const AudioData& audio)
{
    TonalLayer layer;
    layer.step = half.step;
    layer.kernel = &Kernel::forSpeed (1.0);
    layer.makeUp = 0.2f;
    layer.firstBand = 200.0 * half.step / audio.sampleRate;
    layer.channels = half.channels;
    layer.segments = cut (anchors, &Anchor::body, audio.frames);

    // The half-rate signal without its bass.
    std::vector<float> rest (half.data);
    LayerReader reader (bass);
    for (int i = 0; i < half.count; ++i)
    {
        reader.moveTo (i * half.step);
        for (int c = 0; c < layer.channels; ++c)
            rest[(size_t) (i * layer.channels + c)] -= reader.read (c, i * half.step);
    }

    const double rate = audio.sampleRate / half.step;
    const int small = std::min (TonalLayer::largestFft / 2, 1 << (int) std::lround (std::log2 (rate * 0.0464)));
    ToneFinder quick (small, rate), fine (small * 2, rate);
    std::vector<float> line, tones;

    for (TonalLayer::Segment& s : layer.segments)
    {
        const bool isLong = s.end - s.start > 0.6 * audio.sampleRate;
        s.fftSize = isLong ? small * 2 : small;

        const int pad = s.fftSize / 2 + Kernel::points, lead = s.fftSize / 2;
        s.first = s.start / half.step - pad;
        s.count = (s.end - s.start) / half.step + 2 * pad + 1;
        s.offset = layer.data.size();

        const int length = s.count + 2 * lead, ch = layer.channels;
        const int trusted = s.end / half.step - (s.end >= audio.frames ? 0 : half.reach);
        line.assign ((size_t) (length * ch), 0.0f);
        tones.resize (line.size());
        const int origin = s.first - lead;
        for (int c = 0; c < ch; ++c)
        {
            for (int i = 0; i < length; ++i)
                if (origin + i >= 0 && origin + i < trusted)
                    line[(size_t) (i * ch + c)] = rest[(size_t) ((origin + i) * ch + c)];

            const int known = trusted - origin;
            const int from = std::clamp (s.start / half.step - origin + 1, known - 2048, std::max (known - 2048, known - 256));
            const int skip = std::max (0, from);
            ringOn (line.data() + skip * ch + c, known - skip, length - skip, ch, 64);
        }

        (isLong ? fine : quick).separate (line, length, ch, s.start / half.step - origin, trusted - origin, tones.data());
        layer.data.insert (layer.data.end(), tones.begin() + lead * ch, tones.begin() + (lead + s.count) * ch);
    }
    return layer;
}

/** The loudness of noise measured over 4 ms wobbles by itself, and stretching would slow that
    wobble down into something audible. So the curve is straightened: a weighted line through
    20 ms, on a log scale where every natural decay is a line. What stands out by more than
    6 dB is real (a ghost note, a rattle) and stays. */
std::vector<float> smoothLevel (const std::vector<float>& in)
{
    constexpr int reach = 14;
    const int n = (int) in.size();
    std::vector<float> out (in.size());

    for (int k = 0; k < n; ++k)
    {
        double w = 0.0, x = 0.0, y = 0.0, xx = 0.0, xy = 0.0;
        for (int i = std::max (0, k - reach); i <= std::min (n - 1, k + reach); ++i)
        {
            const double d = i - k, g = 1.0 - d * d / ((reach + 1.0) * (reach + 1.0));
            w += g;
            x += g * d;
            y += g * in[(size_t) i];
            xx += g * d * d;
            xy += g * d * in[(size_t) i];
        }
        const double spread = w * xx - x * x;
        const float line = (float) (spread > 1.0e-9 ? (y * xx - x * xy) / spread : y / w);
        const float off = in[(size_t) k] - line;
        out[(size_t) k] = line + (off > 0.7f ? off - 0.7f : off < -0.7f ? off + 0.7f : 0.0f);
    }
    return out;
}

NoiseLayer makeNoise (const AudioData& audio, const TonalLayer& bass, const TonalLayer& body, const std::vector<Anchor>& anchors, int cell)
{
    NoiseLayer layer;
    layer.channels = audio.channels;
    layer.cell = cell;
    const int ch = audio.channels;

    std::vector<float> rest ((size_t) (audio.frames * ch));
    LayerReader low (bass), mid (body);
    for (int i = 0; i < audio.frames; ++i)
    {
        low.moveTo (i);
        mid.moveTo (i);
        for (int c = 0; c < ch; ++c)
            rest[(size_t) (i * ch + c)] = audio.at (c, i) - low.read (c, i) - mid.read (c, i);
    }

    layer.flat.resize (rest.size());
    const int reach = 3 * cell;                  // 2 ms either way
    std::vector<float> window ((size_t) (2 * reach + 1));
    for (int i = -reach; i <= reach; ++i)
        window[(size_t) (i + reach)] = (float) (0.5 + 0.5 * std::cos (pi * i / (reach + 1)));

    for (size_t a = 0; a < anchors.size(); ++a)
    {
        const int start = anchors[a].position, end = a + 1 < anchors.size() ? anchors[a + 1].position : audio.frames;
        const int length = end - start, cells = length / cell + 2;
        layer.firstLevel.push_back ((int) layer.level.size());

        std::vector<float> power ((size_t) length), level ((size_t) cells);
        for (int i = 0; i < length; ++i)
            for (int c = 0; c < ch; ++c)
            {
                const float x = rest[(size_t) ((start + i) * ch + c)];
                power[(size_t) i] += x * x / (float) ch;
            }

        for (int k = 0; k < cells; ++k)
        {
            float sum = 0.0f, weight = 1.0e-9f;
            for (int i = -reach; i <= reach; ++i)
            {
                const int at = k * cell + i;
                if (at >= 0 && at < length)
                {
                    sum += power[(size_t) at] * window[(size_t) (i + reach)];
                    weight += window[(size_t) (i + reach)];
                }
            }
            level[(size_t) k] = 0.5f * std::log (sum / weight + 1.0e-14f);
        }
        level = smoothLevel (level);
        for (float& l : level)
            l = std::exp (l);

        // 16 bits hold eight times the level; raise the level where a click needs more.
        constexpr float room = 7.9f;
        for (int i = 0; i < length; ++i)
            for (int c = 0; c < ch; ++c)
            {
                const float need = std::abs (rest[(size_t) ((start + i) * ch + c)]) / room;
                for (int k = i / cell; k <= i / cell + 1; ++k)
                    level[(size_t) k] = std::max (level[(size_t) k], need);
            }

        for (int i = 0; i < length; ++i)
        {
            const float f = (float) (i % cell) / (float) cell;
            const float l = level[(size_t) (i / cell)] * (1.0f - f) + level[(size_t) (i / cell + 1)] * f;
            for (int c = 0; c < ch; ++c)
                layer.flat[(size_t) ((start + i) * ch + c)]
                    = (int16_t) std::lrint (std::clamp (rest[(size_t) ((start + i) * ch + c)] / l * (32767.0f / 8.0f), -32767.0f, 32767.0f));
        }

        for (float l : level)
            layer.level.push_back (l * (8.0f / 32767.0f));
    }
    layer.firstLevel.push_back ((int) layer.level.size());
    return layer;
}

/** Two hits closer than about 35 ms are heard as one: a flam, the pick before the note, a click after
    the kick. The stronger one keeps the time. In a roll every hit counts, however fast it is. */
void pairUp (std::vector<Anchor>& anchors, const std::vector<float>& strength, double sampleRate)
{
    const double ms = sampleRate * 0.001;
    const int n = (int) anchors.size();
    auto gap = [&] (int i) { return i >= 0 && i + 1 < n ? (anchors[(size_t) i + 1].position - anchors[(size_t) i].position) / ms : 1.0e9; };
    auto close = [&] (int i)
    {
        const float a = strength[(size_t) i], b = strength[(size_t) i + 1];
        return gap (i) < (std::min (a, b) < 0.2f * std::max (a, b) ? 45.0 : 35.0);
    };

    for (Anchor& a : anchors)
        a.beat = a.position;

    for (int from = 0; from < n;)
    {
        int to = from;
        double widest = 0.0;
        while (to + 1 < n && close (to))
            widest = std::max (widest, gap (to++));

        const bool together = to > from && to - from <= 2 && gap (from - 1) > 2.2 * widest && gap (to) > 2.2 * widest
                              && anchors[(size_t) to].position - anchors[(size_t) from].position < 60.0 * ms;
        if (together)
        {
            // The loop itself starts on time, whatever it starts with.
            int main = from;
            for (int i = from + 1; i <= to && from > 0; ++i)
                if (strength[(size_t) i] > strength[(size_t) main])
                    main = i;
            for (int i = from; i <= to; ++i)
                anchors[(size_t) i].beat = anchors[(size_t) main].position;
        }
        from = to + 1;
    }
}

} // namespace

//==============================================================================
namespace
{

/** What was hit brings in something sharp. The reverb only swells, and mostly far below. */
void findStrokes (std::vector<Anchor>& anchors, const AudioData& audio, int apart)
{
    // Curvature: what is up high counts most.
    auto power = [&] (double from, double to)
    {
        double sum = 1.0e-12;
        for (int i = (int) from; i < (int) to; ++i)
            for (int c = 0; c < audio.channels; ++c)
            {
                const double x = audio.at (c, i + apart) - 2.0 * audio.at (c, i) + audio.at (c, i - apart);
                sum += x * x;
            }
        return sum / (to - from);
    };
    const double ms = audio.sampleRate * 0.001;
    for (size_t a = 1; a < anchors.size(); ++a)
    {
        const double p = anchors[a].position, before = power (p - 20.0 * ms, p - 2.0 * ms);
        anchors[a].stroke = std::max (power (p, p + 8.0 * ms), power (p + 4.0 * ms, p + 20.0 * ms)) > 2.5 * before;      // 4 dB
    }
}

} // namespace

Layers splitLayers (const AudioData& audio, const std::vector<Hit>& hits)
{
    // Lengths in samples are meant for 44.1 and 48 kHz; twice that for 96 kHz, half for 22 kHz.
    const double octaves = std::exp2 (std::round (std::log2 (audio.sampleRate / 44100.0)));
    auto scaled = [octaves] (int samples) { return std::max (1, (int) std::lround (samples * octaves)); };
    const double ms = audio.sampleRate * 0.001;

    const Decimated low (audio, scaled (16), 200.0, scaled (700));
    const Decimated half (audio, scaled (2), std::min (9000.0, 0.41 * audio.sampleRate / scaled (2)), std::max (24, scaled (24)));

    Layers out;
    out.anchors.push_back ({});
    std::vector<float> strength { 1.0f };

    // Does a hit bring new bass, new tones? Half as much power again counts as yes.
    double loudLow = 1.0e-12, loudHalf = 1.0e-12;
    int lastBass = 0;
    for (const Hit& h : hits)
    {
        loudLow  = std::max (loudLow,  low.power  (h.position, h.position + (int) (30 * ms)));
        loudHalf = std::max (loudHalf, half.power (h.position, h.position + (int) (30 * ms)));
    }
    for (const Hit& h : hits)
    {
        if (h.position < (int) (3 * ms))
            continue;
        auto rises = [&] (const Decimated& d, double loudest)
        {
            const double was = d.power (h.position - (int) (25 * ms), h.position - (int) (3 * ms));
            const double is  = d.power (h.position + (int) (2 * ms), h.position + (int) (30 * ms));
            return is > 1.5 * was + 1.0e-6 * loudest;
        };
        const bool bass = rises (low, loudLow) || (low.power (h.position, h.position + (int) (30 * ms)) > 1.0e-3 * loudLow
                                                   && replaces (low, lastBass, h.position, audio.sampleRate));
        if (bass)
            lastBass = h.position;
        out.anchors.push_back ({ h.position, bass, rises (half, loudHalf), h.position });
        strength.push_back (h.strength);
    }
    pairUp (out.anchors, strength, audio.sampleRate);

    out.bass  = makeBass (low, out.anchors, audio.frames, audio.sampleRate);
    out.body  = makeBody (half, out.bass, out.anchors, audio);
    out.noise = makeNoise (audio, out.bass, out.body, out.anchors, scaled (32));
    out.wash = findShortSounds (out, audio.sampleRate);
    findStrokes (out.anchors, audio, scaled (1));
    if (out.wash)
    {
        out.tails = makeRoomTails (audio, out.anchors);
        out.bed = makeBed (audio);
    }
    return out;
}

} // namespace julienne
