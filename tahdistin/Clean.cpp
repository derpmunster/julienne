#include "Clean.h"

#include "../engine/Fft.h"

#include <array>
#include <complex>

namespace julienne::clean
{

namespace
{

constexpr double pi = 3.14159265358979323846;

using Channel = std::vector<float>;

double median (std::vector<double> v)
{
    if (v.empty())
        return 0.0;
    std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
    return v[v.size() / 2];
}

//==============================================================================
/*  Clicks.

    A guitar string can be predicted from what it just did; a click can't. So the recording is predicted from its last
    `order` samples, and whatever is far off for less than two milliseconds is a suspect. The attack of a strum is
    also a surprise, but after it something new rings. After a click, all goes on as before. */

constexpr int order = 28;

/** Coefficients a[1..order] with x[n] close to the sum of a[k] x[n-k] (Levinson and Durbin). false: there is only silence. */
bool predict (const float* x, int count, std::array<double, order + 1>& a)
{
    std::array<double, order + 1> r {};
    for (int k = 0; k <= order; ++k)
        for (int n = k; n < count; ++n)
            r[(size_t) k] += (double) x[n] * x[n - k];
    if (r[0] < 1.0e-9 * count)
        return false;
    r[0] *= 1.0 + 1.0e-7;

    a.fill (0.0);
    double error = r[0];
    for (int i = 1; i <= order; ++i)
    {
        double sum = r[(size_t) i];
        for (int k = 1; k < i; ++k)
            sum -= a[(size_t) k] * r[(size_t) (i - k)];
        const double reflection = sum / error;
        const auto before = a;
        a[(size_t) i] = reflection;
        for (int k = 1; k < i; ++k)
            a[(size_t) k] = before[(size_t) k] - reflection * before[(size_t) (i - k)];
        error *= 1.0 - reflection * reflection;
        if (error <= 0.0)
            return false;
    }
    return true;
}

/** Fills x[from..to) so that prediction works as well as it can on both sides: a small system of linear equations. */
void fill (Channel& x, int from, int to, const std::array<double, order + 1>& a)
{
    const int gap = to - from;
    std::array<double, order + 1> filter {}, match {};         // the prediction error's own filter, and that against itself
    filter[0] = 1.0;
    for (int k = 1; k <= order; ++k)
        filter[(size_t) k] = -a[(size_t) k];
    for (int d = 0; d <= order; ++d)
        for (int k = 0; k + d <= order; ++k)
            match[(size_t) d] += filter[(size_t) k] * filter[(size_t) (k + d)];

    std::vector<double> m ((size_t) (gap * gap), 0.0), b ((size_t) gap, 0.0);
    for (int i = 0; i < gap; ++i)
    {
        for (int k = std::max (0, i - order); k <= i; ++k)
            m[(size_t) (i * gap + k)] = match[(size_t) (i - k)];
        m[(size_t) (i * gap + i)] *= 1.0 + 1.0e-9;
        for (int d = -order; d <= order; ++d)
            if (const int n = from + i + d; (n < from || n >= to) && n >= 0 && n < (int) x.size())
                b[(size_t) i] -= match[(size_t) std::abs (d)] * x[(size_t) n];
    }
    for (int i = 0; i < gap; ++i)                               // Cholesky
        for (int j = std::max (0, i - order); j <= i; ++j)
        {
            double sum = m[(size_t) (i * gap + j)];
            for (int k = std::max (0, i - order); k < j; ++k)
                sum -= m[(size_t) (i * gap + k)] * m[(size_t) (j * gap + k)];
            m[(size_t) (i * gap + j)] = i == j ? std::sqrt (std::max (sum, 1.0e-12)) : sum / m[(size_t) (j * gap + j)];
        }
    for (int i = 0; i < gap; ++i)
    {
        for (int k = std::max (0, i - order); k < i; ++k)
            b[(size_t) i] -= m[(size_t) (i * gap + k)] * b[(size_t) k];
        b[(size_t) i] /= m[(size_t) (i * gap + i)];
    }
    for (int i = gap; --i >= 0;)
    {
        for (int k = i + 1; k < std::min (gap, i + order + 1); ++k)
            b[(size_t) i] -= m[(size_t) (k * gap + i)] * b[(size_t) k];
        b[(size_t) i] /= m[(size_t) (i * gap + i)];
    }
    for (int i = 0; i < gap; ++i)
        if (std::isfinite (b[(size_t) i]))
            x[(size_t) (from + i)] = (float) b[(size_t) i];
}

int removeClicks (Channel& x, double rate, float amount)
{
    const int block = (int) (0.030 * rate), size = (int) x.size();
    const int ms = std::max (1, (int) (0.001 * rate)), longest = 2 * ms;
    const double limit = 60.0 * std::pow (0.12, amount);        // times the usual surprise: from 60, blatant ones only, down to 7
    std::array<double, order + 1> a {};
    std::vector<double> error;
    int found = 0;

    for (int start = order; start + block / 2 < size; start += block)
    {
        const int end = std::min (size, start + block);
        // Learned from a little more than the block, so that a click in it doesn't teach the wrong thing.
        const int from = std::max (0, start - block / 2), to = std::min (size, end + block / 2);
        if (! predict (x.data() + from, to - from, a))
            continue;
        error.clear();
        std::vector<double> sizes;
        for (int n = start; n < end; ++n)
        {
            double e = x[(size_t) n];
            for (int k = 1; k <= order; ++k)
                e -= a[(size_t) k] * x[(size_t) (n - k)];
            error.push_back (std::abs (e));
        }
        const double usual = std::max (median (error) / 0.6745, 3.0e-6);

        for (int i = 0; i < (int) error.size(); ++i)
        {
            if (error[(size_t) i] < limit * usual)
                continue;
            // One click: until it has been quiet for a while.
            int last = i;
            for (int n = i; n < (int) error.size() && n - last <= 12; ++n)
                if (error[(size_t) n] > std::max (4.0, 0.3 * limit) * usual)
                    last = n;
            int first = i;
            while (first > 0 && i - first < 8 && error[(size_t) first - 1] > 4.0 * usual)
                --first;
            const int at = start + first - 1, stop = std::min (size - order, start + last + 2);
            i = last + order;
            if (stop - at > longest || at < 12 * ms || stop + 12 * ms > size)
                continue;

            // Does anything new ring after it?
            auto power = [&] (int p, int q)
            {
                double sum = 0.0, before = 0.0;
                for (int n = p; n < q; ++n)
                {
                    const double high = x[(size_t) n] - 0.9 * x[(size_t) n - 1];
                    sum += high * high;
                    before += (double) x[(size_t) n] * x[(size_t) n];
                }
                return std::pair { sum / (q - p) + 1.0e-13, before / (q - p) + 1.0e-13 };
            };
            const auto [highBefore, before] = power (at - 11 * ms, at - ms);
            const auto [highAfter, after] = power (stop + ms, stop + 11 * ms);
            if (highAfter > 2.0 * highBefore || after > 2.0 * before)
                continue;
            fill (x, at, stop, a);
            // The click itself was part of what the prediction learned from. Once more, without it.
            std::array<double, order + 1> clean {};
            if (const int f = std::max (0, at - block / 2), t = std::min (size, stop + block / 2); predict (x.data() + f, t - f, clean))
                fill (x, at, stop, clean);
            ++found;
        }
    }
    return found;
}

//==============================================================================
/*  Hum.

    The mains hum at exactly 50 or 60 Hz and its multiples, always equally loud. A string near one of these doesn't stay
    in step with it for seconds. So whatever stays in step is hum, and that much is subtracted; the string is left alone. */

int removeHum (std::vector<Channel>& channels, double rate, float amount)
{
    const int size = (int) channels[0].size(), chunk = (int) (0.1 * rate), chunks = size / chunk;
    if (chunks < 20)
        return 0;
    constexpr int harmonics = 24;

    // How much each tenth of a second says: the quiet ones say the most.
    std::vector<double> weight ((size_t) chunks);
    {
        std::vector<double> powers;
        for (int c = 0; c < chunks; ++c)
        {
            double sum = 0.0;
            for (int n = c * chunk; n < (c + 1) * chunk; ++n)
                sum += (double) channels[0][(size_t) n] * channels[0][(size_t) n];
            weight[(size_t) c] = sum / chunk;
            if (sum > 1.0e-10 * chunk)
                powers.push_back (sum / chunk);
        }
        if (powers.size() < 20)
            return 0;
        std::sort (powers.begin(), powers.end());
        const double floor = powers[powers.size() / 50];
        for (double& w : weight)
            w = w < 1.0e-10 ? 0.0 : 1.0 / std::pow (w + floor, 1.5);
    }

    using Complex = std::complex<double>;
    // What there is at one frequency, for every chunk.
    auto listen = [&] (const Channel& x, double hz)
    {
        std::vector<Complex> out ((size_t) chunks);
        const Complex step = std::polar (1.0, -2.0 * pi * hz / rate);
        for (int c = 0; c < chunks; ++c)
        {
            Complex turn = std::polar (1.0, -2.0 * pi * std::fmod (hz * c * chunk / rate, 1.0)), sum = 0.0;
            for (int n = 0; n < chunk; ++n, turn *= step)
                sum += (double) x[(size_t) (c * chunk + n)] * (0.5 - 0.5 * std::cos (2.0 * pi * (n + 0.5) / chunk)) * turn;
            out[(size_t) c] = sum * 4.0 / (double) chunk;
        }
        return out;
    };
    constexpr int around = 25;          // chunks to either side: five seconds together
    auto steady = [&] (const std::vector<Complex>& heard, int at, double detune, double& inStep)
    {
        Complex sum = 0.0;
        double all = 0.0, weights = 0.0;
        for (int c = std::max (0, at - around); c <= std::min (chunks - 1, at + around); ++c)
        {
            const double w = weight[(size_t) c] * (0.5 + 0.5 * std::cos (pi * (c - at) / (around + 1.0)));
            sum += w * heard[(size_t) c] * std::polar (1.0, -2.0 * pi * detune * (c - at) * chunk / rate);
            all += w * std::abs (heard[(size_t) c]);
            weights += w;
        }
        inStep = all > 0.0 ? std::abs (sum) / all : 0.0;
        return weights > 0.0 ? sum / weights : Complex {};
    };

    int best = 0;
    double bestScore = 0.0, bestOff = 0.0;
    std::vector<std::vector<Complex>> kept;
    for (const int mains : { 50, 60 })
    {
        std::vector<std::vector<Complex>> heard;
        for (int h = 1; h <= 8; ++h)
            heard.push_back (listen (channels[0], h * mains));
        auto scoreOf = [&] (double off)
        {
            double score = 0.0;
            for (int h = 1; h <= 8; ++h)
            {
                double sum = 0.0, inStep = 0.0;
                int n = 0;
                for (int at = around / 2; at < chunks; at += around, ++n)
                {
                    steady (heard[(size_t) h - 1], at, h * off, inStep);
                    sum += inStep;
                }
                if (n > 0 && sum / n > 0.75)
                    score += sum / n;
            }
            return score;
        };
        // First roughly, then to a few thousandths: the higher multiples soon get out of step.
        double here = 0.0, off = 0.0;
        for (const auto& [wide, step] : { std::pair { 0.12, 0.02 }, { 0.02, 0.004 }, { 0.004, 0.001 } })
            for (double d = off - wide, last = off + wide + 0.0001; d <= last; d += step)
                if (const double score = scoreOf (d); score > here)
                {
                    here = score;
                    off = d;
                }
        if (here > bestScore)
        {
            bestScore = here;
            best = mains;
            bestOff = off;
        }
    }
    if (bestScore < 1.4)                // at least two multiples that are really in step
        return 0;

    const float share = std::min (1.0f, 2.0f * amount);
    for (Channel& x : channels)
        for (int h = 1; h <= harmonics && h * best < 0.4 * rate; ++h)
        {
            const double hz = h * (best + bestOff);
            const auto heard = listen (x, hz);
            std::vector<Complex> level ((size_t) chunks);
            for (int c = 0; c < chunks; ++c)
            {
                double inStep = 0.0;
                const Complex found = steady (heard, c, 0.0, inStep);
                level[(size_t) c] = found * std::clamp ((inStep - 0.5) / 0.25, 0.0, 1.0);      // where a string drowns it, nothing is sure
            }
            const Complex step = std::polar (1.0, 2.0 * pi * hz / rate);
            for (int c = 0; c <= chunks; ++c)
            {
                // From the middle of one chunk to the middle of the next.
                const Complex a = level[(size_t) std::max (0, c - 1)], b = level[(size_t) std::min (c, chunks - 1)];
                const int from = std::max (0, c * chunk - chunk / 2), to = c == chunks ? size : std::min (size, c * chunk + chunk / 2);
                Complex turn = std::polar (1.0, 2.0 * pi * std::fmod (hz * from / rate, 1.0));
                for (int n = from; n < to; ++n, turn *= step)
                {
                    const double in = std::clamp ((double) (n - c * chunk + chunk / 2) / chunk, 0.0, 1.0);
                    x[(size_t) n] -= share * (float) ((a + in * (b - a)) * turn).real();
                }
            }
        }
    return best;
}

//==============================================================================
/*  Noise.

    What is always there, in each narrow band of its own. Every band gets quieter while there is little more in it than
    that. How much more is judged once forwards and once backwards through the recording: forwards an attack comes as
    a surprise, backwards the end of a tail does, and the better of the two is used. */

class Bands
{
public:
    Bands (std::vector<Channel>& c, double rate)
        : channels (c), size (1 << (int) std::lround (std::log2 (0.045 * rate))), hop (size / 4), fft (size),
          window ((size_t) size), re (window.size()), im (window.size()), scratch (2 * window.size())
    {
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = (float) std::sqrt (0.5 - 0.5 * std::cos (2.0 * pi * i / size));
        frames = ((int) channels[0].size() + size) / hop + 1;
    }

    int bins() const { return size / 2 + 1; }

    /** Two channels go through one transform. */
    void read (int frame)
    {
        const int from = (frame + 1) * hop - size;
        for (int i = 0; i < size; ++i)
        {
            const int n = from + i;
            const bool in = n >= 0 && n < (int) channels[0].size();
            re[(size_t) i] = in ? window[(size_t) i] * channels[0][(size_t) n] : 0.0f;
            im[(size_t) i] = in && channels.size() > 1 ? window[(size_t) i] * channels[1][(size_t) n] : 0.0f;
        }
        fft.forward (re.data(), im.data(), scratch.data());
    }

    /** Both channels together. */
    float power (int bin) const
    {
        const size_t a = (size_t) bin, b = (size_t) ((size - bin) % size);
        return 0.5f * (re[a] * re[a] + im[a] * im[a] + re[b] * re[b] + im[b] * im[b]);
    }

    void write (int frame, const float* gains, std::vector<Channel>& out)
    {
        for (int k = 0; k < size; ++k)
        {
            const float g = gains[std::min (k, size - k)];
            re[(size_t) k] *= g;
            im[(size_t) k] *= g;
        }
        fft.inverse (re.data(), im.data(), scratch.data());
        const int from = (frame + 1) * hop - size;
        const float scale = 0.5f / (float) size;                // squared window, four times over: adds up to 2
        for (int i = std::max (0, -from); i < size && from + i < (int) out[0].size(); ++i)
        {
            out[0][(size_t) (from + i)] += scale * window[(size_t) i] * re[(size_t) i];
            if (out.size() > 1)
                out[1][(size_t) (from + i)] += scale * window[(size_t) i] * im[(size_t) i];
        }
    }

    std::vector<Channel>& channels;
    int size, hop, frames;

private:
    Fft fft;
    std::vector<float> window, re, im, scratch;
};

void removeNoise (std::vector<Channel>& channels, double rate, float amount, const Silence& silence, Report& report)
{
    Bands bands (channels, rate);
    const int bins = bands.bins(), frames = bands.frames;

    // 1. The noise. Without a place that is known to be silent, it is what a band falls back to again and again.
    std::vector<float> noise ((size_t) bins, 0.0f);
    if (silence.known())
    {
        int used = 0;
        for (int f = 0; f < frames; ++f)
        {
            const int from = (f + 1) * bands.hop - bands.size;
            const bool inside = from >= silence.from && from + bands.size <= silence.to;
            const bool around = silence.to - silence.from < 2 * bands.size && std::abs (from + bands.size / 2 - (silence.from + silence.to) / 2) <= bands.hop;
            if (! inside && ! around)
                continue;
            bands.read (f);
            for (int k = 0; k < bins; ++k)
                noise[(size_t) k] += bands.power (k);
            ++used;
        }
        for (float& n : noise)
            n /= (float) std::max (1, used);
    }
    else
    {
        // Smoothed over a few frames, in steps of a quarter dB: a count for every step, not every value.
        constexpr int steps = 640;
        constexpr float lowest = -130.0f, floorToMean = 3.4f;    // dB, measured on noise alone
        std::vector<int> counts ((size_t) (bins * steps), 0);
        std::vector<float> smooth ((size_t) bins, 0.0f);
        int counted = 0, since = 0;
        for (int f = 0; f < frames; ++f)
        {
            bands.read (f);
            double sum = 0.0;
            for (int k = 0; k < bins; ++k)
                sum += bands.power (k);
            if (sum < 1.0e-9 * bands.size)                      // silence that was put there
            {
                since = 0;
                continue;
            }
            for (int k = 0; k < bins; ++k)
                smooth[(size_t) k] = since == 0 ? bands.power (k) : 0.8f * smooth[(size_t) k] + 0.2f * bands.power (k);
            if (++since < 12)
                continue;
            ++counted;
            for (int k = 0; k < bins; ++k)
                ++counts[(size_t) (k * steps + std::clamp ((int) (4.0f * (10.0f * std::log10 (smooth[(size_t) k] + 1.0e-20f) - lowest)), 0, steps - 1))];
        }
        if (counted < 20)
            return;
        // A band's floor may still be a string that never stops ringing. Noise has no such lines, it is much the same in all
        // bands around. So the lower ones among the neighbours decide. Lines that do belong to noise are the hum, see above.
        std::vector<float> floors ((size_t) bins), near;
        for (int k = 0; k < bins; ++k)
        {
            int sum = 0, s = 0;
            while (s < steps - 1 && (sum += counts[(size_t) (k * steps + s)]) <= counted / 25)
                ++s;
            floors[(size_t) k] = lowest + 0.25f * (float) s;
        }
        for (int k = 0; k < bins; ++k)
        {
            const int reach = std::max (12, k / 12);
            near.clear();
            for (int j = std::max (1, k - reach); j <= std::min (bins - 2, k + reach); j += std::max (1, reach / 16))
                near.push_back (floors[(size_t) j]);
            std::nth_element (near.begin(), near.begin() + (long) near.size() / 4, near.end());
            noise[(size_t) k] = std::pow (10.0f, 0.1f * (near[near.size() / 4] + floorToMean));
        }
    }
    double total = 0.0, all = 0.0;
    for (const float n : noise)
        total += n;
    const double noisePower = 2.0 * total / ((double) bands.size * bands.size * 0.5) / (double) channels.size();
    for (const Channel& x : channels)
        for (const float v : x)
            all += (double) v * v;
    all /= (double) channels.size() * (double) std::max<size_t> (1, channels[0].size());
    // In playing that never stops, the quietest that is left is still music. Noise as loud as that has to be shown.
    if (const double most = 0.004 * all; ! silence.known() && noisePower > most)
        for (float& n : noise)
            n *= (float) (most / noisePower);
    report.noiseLevel = 10.0 * std::log10 (noisePower + 1.0e-12);

    // 2. How far every band stands out, and from that its gain. As bytes: a whole song has millions of them.
    const float least = std::pow (10.0f, -amount * 30.0f / 20.0f), over = 0.7f + 1.3f * amount;
    constexpr float remembers = 0.96f;
    std::vector<std::uint8_t> gains ((size_t) frames * (size_t) bins);
    std::vector<float> before ((size_t) bins);
    for (const bool forwards : { false, true })
    {
        std::fill (before.begin(), before.end(), 0.0f);
        for (int i = 0; i < frames; ++i)
        {
            const int f = forwards ? i : frames - 1 - i;
            bands.read (f);
            std::uint8_t* to = gains.data() + (size_t) f * (size_t) bins;
            for (int k = 0; k < bins; ++k)
            {
                const float ratio = bands.power (k) / (over * noise[(size_t) k] + 1.0e-20f);
                const float stands = remembers * before[(size_t) k] + (1.0f - remembers) * std::max (0.0f, ratio - 1.0f);
                const float g = stands / (1.0f + stands);
                before[(size_t) k] = g * g * ratio;
                to[k] = std::max (to[k], (std::uint8_t) std::lround (255.0f * std::sqrt (g)));
            }
        }
    }

    // 3. The sound. A band alone among quiet ones is an accident of the noise, so neighbours have a say.
    std::vector<Channel> out (channels.size(), Channel (channels[0].size(), 0.0f));
    std::vector<float> g ((size_t) bins);
    auto gainAt = [&] (int f, int k)
    {
        const float root = (float) gains[(size_t) std::clamp (f, 0, frames - 1) * (size_t) bins + (size_t) std::clamp (k, 0, bins - 1)] / 255.0f;
        return root * root;
    };
    for (int f = 0; f < frames; ++f)
    {
        for (int k = 0; k < bins; ++k)
        {
            const float here = gainAt (f, k), around = 0.25f * (gainAt (f, k - 1) + gainAt (f, k + 1) + gainAt (f - 1, k) + gainAt (f + 1, k));
            g[(size_t) k] = std::max (least, here > 0.7f ? here : std::min (here, 0.5f * (here + around)));
        }
        bands.read (f);
        bands.write (f, g.data(), out);
    }
    channels = std::move (out);
}

//==============================================================================
/*  Peaks: strokes far above what is usual in this take come down to it, whole, as if turned down by hand. */

void levelPeaks (std::vector<Channel>& channels, double rate, float amount)
{
    const int step = std::max (1, (int) (0.001 * rate)), size = (int) channels[0].size(), count = size / step + 1;
    std::vector<float> peak ((size_t) count, 0.0f);
    for (const Channel& x : channels)
        for (int n = 0; n < size; ++n)
            peak[(size_t) (n / step)] = std::max (peak[(size_t) (n / step)], std::abs (x[(size_t) n]));

    // The usual: the loudest moment of each quarter of a second in which something is played.
    std::vector<float> tops;
    for (int i = 0; i < count; i += 250)
        tops.push_back (*std::max_element (peak.begin() + i, peak.begin() + std::min (count, i + 250)));
    const float loudest = *std::max_element (tops.begin(), tops.end());
    std::erase_if (tops, [&] (float t) { return t < 0.05f * loudest; });
    if (tops.empty() || loudest <= 0.0f)
        return;
    std::sort (tops.begin(), tops.end());
    const float usual = 1.25f * tops[tops.size() / 2];
    const float limit = usual * std::pow (std::max (1.0f, loudest / usual), 1.0f - amount);

    // Down within 5 ms before it, up again over 150 ms.
    std::vector<float> gain ((size_t) count + 1, 1.0f);
    for (int i = 0; i < count; ++i)
        if (peak[(size_t) i] > limit)
            for (int k = std::max (0, i - 5); k <= std::min (count, i + 1); ++k)
                gain[(size_t) k] = std::min (gain[(size_t) k], limit / peak[(size_t) i]);
    const float up = std::pow (10.0f, 12.0f / 20.0f / 150.0f), down = std::pow (10.0f, 12.0f / 20.0f / 5.0f);
    for (int i = 1; i <= count; ++i)
        gain[(size_t) i] = std::min (gain[(size_t) i], gain[(size_t) i - 1] * up);
    for (int i = count; --i >= 0;)
        gain[(size_t) i] = std::min (gain[(size_t) i], gain[(size_t) i + 1] * down);
    for (Channel& x : channels)
        for (int n = 0; n < size; ++n)
        {
            const float in = (float) (n % step) / (float) step;
            x[(size_t) n] *= gain[(size_t) (n / step)] * (1.0f - in) + gain[(size_t) (n / step) + 1] * in;
        }
}

} // namespace

AudioData cleaned (const AudioData& audio, const Amounts& amounts, const Silence& silence, Report* report)
{
    Report mine;
    Report& r = report != nullptr ? *report : mine;
    r = {};
    std::vector<Channel> channels ((size_t) audio.channels, Channel ((size_t) audio.frames));
    for (int c = 0; c < audio.channels; ++c)
        for (int n = 0; n < audio.frames; ++n)
            channels[(size_t) c][(size_t) n] = audio.at (c, n);

    if (audio.frames > (int) (0.1 * audio.sampleRate))
    {
        if (amounts.clicks > 0.0f)
            for (Channel& x : channels)
                r.clicks += removeClicks (x, audio.sampleRate, amounts.clicks);
        if (amounts.noise > 0.0f)
        {
            r.humHz = removeHum (channels, audio.sampleRate, amounts.noise);
            removeNoise (channels, audio.sampleRate, amounts.noise, silence, r);
        }
        if (amounts.peaks > 0.0f)
            levelPeaks (channels, audio.sampleRate, amounts.peaks);
    }

    AudioData out;
    out.sampleRate = audio.sampleRate;
    out.channels = audio.channels;
    out.frames = audio.frames;
    out.pcmFloat.resize ((size_t) out.frames * (size_t) out.channels);
    for (int c = 0; c < out.channels; ++c)
        for (int n = 0; n < out.frames; ++n)
            out.pcmFloat[(size_t) n * (size_t) out.channels + (size_t) c] = channels[(size_t) c][(size_t) n];
    return out;
}

} // namespace julienne::clean
