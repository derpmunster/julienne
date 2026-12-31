#include "Bridge.h"

#include "../engine/Fft.h"

#include <thread>

namespace julienne::guitar
{

namespace
{

constexpr double pi = 3.14159265358979;
constexpr double keptAfter = 0.040;         // seconds after a strum that are never stretched,
constexpr double keptBefore = 0.030;        // and before the next one,
constexpr double mostAfter = 0.40;          // but no more than this much of the time between them
constexpr double mostBefore = 0.35;
constexpr double longest = 4.0;             // seconds. In a longer pause only the last part of it is stretched
constexpr double window = 0.0427;           // seconds, short enough for a pick; for the lows it is twice as long
constexpr double splitHz = 500.0;
constexpr int overlap = 8;

struct Span
{
    long begin = 0, end = 0;                // samples of the result: in between it is stretched
    long before = 0, after = 0;             // on either side sample n of the result is sample n + this of the recording

    double source (long at) const noexcept { return begin + before + (double) (at - begin) * (double) (end + after - begin - before) / (double) (end - begin); }
};

std::vector<Span> spansOf (const std::vector<Anchor>& anchors, double rate)
{
    std::vector<Span> out;
    for (size_t i = 0; i + 1 < anchors.size(); ++i)
    {
        const Anchor &a = anchors[i], &b = anchors[i + 1];
        if (a.from - a.to == b.from - b.to)
            continue;
        const long was = b.from - a.from, is = b.to - a.to, shorter = std::min (was, is);
        long after = std::min (std::lround (keptAfter * rate), (long) (mostAfter * (double) shorter));
        const long before = std::min (std::lround (keptBefore * rate), (long) (mostBefore * (double) shorter));
        after = std::max (after, shorter - before - std::max (std::lround (longest * rate), 8 * std::abs (was - is)));
        out.push_back ({ a.to + after, b.to - before, a.from - a.to, b.from - b.to });
    }
    return out;
}

/** Plays the whole result block by block, with one length of window. */
class Vocoder
{
public:
    Vocoder (const AudioData& recording, const std::vector<Span>& all, long shiftWithout, int size, long firstBlock)
        : audio (recording), spans (all), otherwise (shiftWithout), n (size), hop (size / overlap), fft (size), scratch ((size_t) size * 2), sumLeft ((size_t) size), sumRight (sumLeft), center (firstBlock + size / 2)
    {
        for (int i = 0; i < n; ++i)
            shape.push_back ((float) (0.5 - 0.5 * std::cos (2.0 * pi * (i + 0.5) / n)));
    }

    int block() const noexcept { return hop; }
    void next (float* left, float* right)
    {
        while (at < spans.size() && center >= spans[at].end)
        {
            ++at;
            turns.clear();
        }
        Frame f;
        if (at < spans.size() && center > spans[at].begin)
        {
            const Span& s = spans[at];
            if (turns.empty())
                plan (s);
            const auto k = (size_t) ((center - firstCenter) / hop);
            load (f, std::lround (s.source (center)));
            const std::vector<float>& turn = turns[k];
            const float part = (float) (k + 1) / (float) (turns.size());
            for (int b = 0; b <= n / 2; ++b)
            {
                const float angle = turn[(size_t) b] - part * turns.back()[(size_t) b], c = std::cos (angle), d = std::sin (angle);
                rotate (f, b, c, d);
                if (b > 0 && b < n / 2)
                    rotate (f, n - b, c, -d);
            }
            fft.inverse (f.re.data(), f.im.data(), scratch.data());
            for (int i = 0; i < n; ++i)
                add (i, f.re[(size_t) i] / (float) n, f.im[(size_t) i] / (float) n);
        }
        else
        {
            const long from = center - n / 2 + (at < spans.size() ? spans[at].before : otherwise);
            for (int i = 0; i < n; ++i)
                add (i, shape[(size_t) i] * audio.at (0, (int) (from + i)), shape[(size_t) i] * audio.at (1, (int) (from + i)));
        }

        const float even = 1.0f / (0.375f * (float) overlap);
        for (int i = 0; i < hop; ++i)
        {
            left[i] = even * sumLeft[(size_t) i];
            right[i] = even * sumRight[(size_t) i];
        }
        std::copy (sumLeft.begin() + hop, sumLeft.end(), sumLeft.begin());
        std::copy (sumRight.begin() + hop, sumRight.end(), sumRight.begin());
        std::fill (sumLeft.end() - hop, sumLeft.end(), 0.0f);
        std::fill (sumRight.end() - hop, sumRight.end(), 0.0f);
        center += hop;
    }

private:
    struct Frame
    {
        std::vector<float> re, im;          // the spectrum of left + i * right
    };

    void add (int i, float l, float r) noexcept
    {
        sumLeft[(size_t) i] += shape[(size_t) i] * l;
        sumRight[(size_t) i] += shape[(size_t) i] * r;
    }

    static void rotate (Frame& f, int bin, float c, float d) noexcept
    {
        const auto b = (size_t) bin;
        const float re = f.re[b], im = f.im[b];
        f.re[b] = re * c - im * d;
        f.im[b] = re * d + im * c;
    }

    void load (Frame& f, long middle)
    {
        f.re.resize ((size_t) n);
        f.im.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            f.re[(size_t) i] = shape[(size_t) i] * audio.at (0, (int) (middle - n / 2 + i));
            f.im[(size_t) i] = shape[(size_t) i] * audio.at (1, (int) (middle - n / 2 + i));
        }
        fft.forward (f.re.data(), f.im.data(), scratch.data());
    }

    /** How far every bin of every frame in this span has to be turned, so that each partial goes on from the frame before.
        The last entry is for the first frame after the span, which is the recording again: what it says is too much. */
    void plan (const Span& s)
    {
        firstCenter = center;
        const auto half = (size_t) n / 2;
        std::vector<float> before (half + 1, 0.0f), power (half + 1);
        std::vector<size_t> peaks;
        Frame last, now, shortly;
        load (last, center - hop + s.before);
        for (long c = center;; c += hop)
        {
            const bool arrived = c >= s.end;
            const long middle = arrived ? c + s.after : std::lround (s.source (c));
            load (now, middle);
            load (shortly, middle - hop);
            for (size_t b = 0; b <= half; ++b)
            {
                const size_t o = b == 0 ? 0 : (size_t) n - b;
                power[b] = now.re[b] * now.re[b] + now.im[b] * now.im[b] + now.re[o] * now.re[o] + now.im[o] * now.im[o];
            }
            peaks.clear();
            for (size_t b = 2; b + 2 <= half; ++b)
                if (power[b] > power[b - 1] && power[b] >= power[b + 1] && power[b] > power[b - 2] && power[b] >= power[b + 2])
                    peaks.push_back (b);

            // Every bin goes along with the peak that it belongs to.
            std::vector<float> turn (half + 1, 0.0f);
            size_t from = 0;
            for (size_t p = 0; p < peaks.size(); ++p)
            {
                const size_t b = peaks[p], o = (size_t) n - b, to = p + 1 < peaks.size() ? (b + peaks[p + 1]) / 2 + 1 : half + 1;
                const float re = last.re[b] * shortly.re[b] + last.im[b] * shortly.im[b] + last.re[o] * shortly.re[o] + last.im[o] * shortly.im[o];
                const float im = last.im[b] * shortly.re[b] - last.re[b] * shortly.im[b] - last.im[o] * shortly.re[o] + last.re[o] * shortly.im[o];
                const float angle = before[b] + (re == 0.0f && im == 0.0f ? 0.0f : std::atan2 (im, re));
                std::fill (turn.begin() + (long) from, turn.begin() + (long) to, angle);
                from = to;
            }
            if (arrived)
                for (float& t : turn)
                    t = std::remainder (t, (float) (2.0 * pi));
            before = turn;
            turns.push_back (std::move (turn));
            std::swap (last, now);
            if (arrived)
                return;
        }
    }

    const AudioData& audio;
    const std::vector<Span>& spans;
    const long otherwise;
    const int n, hop;
    Fft fft;
    std::vector<float> scratch, sumLeft, sumRight, shape;
    long center, firstCenter = 0;
    size_t at = 0;                              // the span that comes next, or that we are in
    std::vector<std::vector<float>> turns;
};

} // namespace

AudioData bridge (const AudioData& audio, const std::vector<Anchor>& anchors, long frames)
{
    const double rate = audio.sampleRate;
    const std::vector<Span> spans = spansOf (anchors, rate);
    const long lastShift = anchors.back().from - anchors.back().to;
    int size = 256;
    while (size * 1.5 < window * rate)
        size *= 2;

    AudioData out;
    out.sampleRate = rate;
    out.channels = audio.channels;
    out.frames = (int) frames;
    out.pcmFloat.resize ((size_t) frames * (size_t) out.channels);

    std::vector<float> lowpass;                 // it delays nothing, since it looks as far ahead as back
    const int reach = (int) std::lround (0.005 * rate);
    for (int i = -reach; i <= reach; ++i)
    {
        const double x = 2.0 * pi * splitHz * i / rate;
        lowpass.push_back ((float) ((i == 0 ? 1.0 : std::sin (x) / x) * (0.5 + 0.5 * std::cos (pi * i / (reach + 1.0)))));
    }
    double sum = 0.0;
    for (const float x : lowpass)
        sum += x;
    for (float& x : lowpass)
        x = (float) (x / sum);
    const int block = 2 * size / overlap, half = block / 2;

    // From one block to another, by itself: every span is planned from its own beginning, so it doesn't matter where one starts.
    const auto play = [&] (long first, long stop)
    {
        // High and low are played on their own, and where both are the recording they are the same.
        size_t next = 0;                            // the first span that could still be heard
        while (next < spans.size() && spans[next].end + 3 * size <= first)
            ++next;
        const long warm = std::min (first, next < spans.size() ? spans[next].begin : first) - 3 * size;
        const long begin = (warm < 0 ? warm - block + 1 : warm) / block * block;
        Vocoder low (audio, spans, lastShift, 2 * size, begin), high (audio, spans, lastShift, size, begin);
        std::vector<float> l ((size_t) block), r (l), hl (l), hr (l);
        std::vector<float> more[2], upper[2];       // how much the two differ, and the high one: this block, and `reach` samples before it
        for (int c = 0; c < 2; ++c)
        {
            more[c].assign ((size_t) (block + 2 * reach), 0.0f);
            upper[c].assign ((size_t) (block + reach), 0.0f);
        }
        std::vector<float> lows ((size_t) block);

        next = 0;
        for (long at = begin; at < stop; at += block)
        {
            high.next (hl.data(), hr.data());
            high.next (hl.data() + half, hr.data() + half);
            low.next (l.data(), r.data());
            while (next < spans.size() && spans[next].end + 3 * size <= at)
                ++next;
            const bool untouched = next == spans.size() || spans[next].begin - 2 * size >= at + block;
            const long shift = next == spans.size() ? lastShift : spans[next].before;
            for (int c = 0; c < 2; ++c)
            {
                const std::vector<float>&u = c == 0 ? hl : hr, &d = c == 0 ? l : r;
                for (size_t i = 0; i < (size_t) block; ++i)
                {
                    more[c][i + 2 * (size_t) reach] = d[i] - u[i];
                    upper[c][i + (size_t) reach] = u[i];
                }
                if (c < out.channels)
                {
                    std::fill (lows.begin(), lows.end(), 0.0f);
                    for (size_t k = 0; k < lowpass.size() && ! untouched; ++k)
                        for (size_t i = 0; i < (size_t) block; ++i)
                            lows[i] += lowpass[k] * more[c][i + k];
                    for (int i = 0; i < block; ++i)
                        if (const long n = at - reach + i; n >= std::max (0l, first - reach) && n < frames)
                            out.pcmFloat[(size_t) n * (size_t) out.channels + (size_t) c] = untouched ? audio.at (c, (int) (n + shift)) : upper[c][(size_t) i] + lows[(size_t) i];
                }
                std::copy (more[c].begin() + block, more[c].end(), more[c].begin());
                std::copy (upper[c].begin() + block, upper[c].end(), upper[c].begin());
            }
        }
    };

    const long blocks = (frames + reach) / block + 1, seconds = std::lround ((double) frames / rate);
    const long parts = std::clamp (seconds / 5, 1l, std::clamp ((long) std::thread::hardware_concurrency(), 1l, 4l));
    std::vector<std::thread> others;
    for (long p = 1; p < parts; ++p)
        others.emplace_back (play, p * blocks / parts * block, (p + 1) * blocks / parts * block);
    play (0, blocks / parts * block);
    for (std::thread& t : others)
        t.join();
    return out;
}

} // namespace julienne::guitar
