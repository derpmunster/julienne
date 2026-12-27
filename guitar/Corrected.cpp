#include "Corrected.h"

#include "../engine/HitDetector.h"

namespace julienne::guitar
{

namespace
{

constexpr double early = 0.003;             // seconds: a strum is cut a little before it begins
constexpr double hidden = 0.007;            // seconds, the crossfade into the next strum

struct Piece
{
    long from, end, length;                 // samples: where it is in the recording, and how long it becomes
};

/** The recording in little: one channel, no highs, enough to see whether two places sound alike. */
struct Small
{
    int step = 1;
    std::vector<float> sound;
    std::vector<int> attacks;               // how many places with an attack come before this one

    bool attackIn (long from, long to) const noexcept
    {
        const long last = (long) attacks.size() - 1;
        return attacks[(size_t) std::clamp (to, 0l, last)] > attacks[(size_t) std::clamp (from, 0l, last)];
    }
};

Small makeSmall (const AudioData& audio)
{
    const double rate = audio.sampleRate;
    Small out;
    out.step = std::max (1, (int) (rate / 12000.0));
    const double smoothing = 1.0 - std::exp (-6.2832 * 3500.0 / rate);
    double once = 0.0, twice = 0.0;
    for (int i = 0; i < audio.frames; ++i)
    {
        once += smoothing * (audio.at (0, i) + audio.at (1, i) - once);
        twice += smoothing * (once - twice);
        if (i % out.step == 0)
            out.sound.push_back ((float) twice);
    }

    const std::vector<Hit> hits = findHits (audio);
    std::vector<float> strengths;
    for (const Hit& h : hits)
        if (h.strength >= 0.09f)
            strengths.push_back (h.strength);
    std::sort (strengths.begin(), strengths.end());
    const float least = strengths.empty() ? 1.0f : std::max (0.05f, 0.3f * strengths[strengths.size() / 2]);
    std::vector<char> attack (out.sound.size() + 1, 0);
    for (const Hit& h : hits)
        if (h.strength > least)
            for (long k = std::max (0l, (long) ((h.position - 0.004 * rate) / out.step)); k < (long) ((h.position + 0.018 * rate) / out.step) && k < (long) attack.size(); ++k)
                attack[(size_t) k] = 1;
    out.attacks.assign (1, 0);
    for (const char a : attack)
        out.attacks.push_back (out.attacks.back() + a);
    return out;
}

/** Where a piece jumps back to an earlier moment of itself, and how. */
struct Jump
{
    long at = -1, back = 0, fade = 0;       // samples; at is counted in the recording
    double alike = 0.0;                     // 1 = the two places are the same
};

Jump findJump (const Small& in, const Piece& piece, double rate)
{
    Jump out;
    const long missing = piece.length - (piece.end - piece.from);
    if (missing <= 0)
        return out;

    double most = -9.0;
    for (const double ms : { 40.0, 20.0, 10.0 })
    {
        const long fade = (long) (0.001 * ms * rate), count = fade / in.step;
        for (long back = (missing / in.step + 1) * in.step; back <= missing + (long) (0.045 * rate); back += in.step)
        {
            const long first = piece.from + (long) (0.024 * rate) + back, last = piece.end - (long) (0.004 * rate) - fade;
            const long stride = std::max<long> (in.step * 2, (last - first) / 16);
            for (long at = first; at <= last; at += stride)
            {
                const long a = at / in.step, b = (at - back) / in.step;
                if (a + count >= (long) in.sound.size())
                    break;
                double both = 0.0, one = 1.0e-9, other = 1.0e-9;
                for (long k = 0; k < count; k += 2)
                {
                    const double x = in.sound[(size_t) (a + k)], y = in.sound[(size_t) (b + k)];
                    both += x * y;
                    one += x * x;
                    other += y * y;
                }
                const double alike = both / std::sqrt (one * other);
                const double good = alike - (in.attackIn (a, a + count) ? 0.6 : 0.0) - (in.attackIn (b, b + count) ? 0.6 : 0.0)
                                    - (ms < 30.0 ? 0.08 : 0.0) - (ms < 15.0 ? 0.1 : 0.0) - 0.1 * std::abs (10.0 * std::log10 (one / other)) / 6.0;
                if (good > most)
                {
                    most = good;
                    out = { at, back, fade, std::clamp (alike, 0.0, 1.0) };
                }
            }
        }
        if (most > 0.92)
            break;
    }
    return out;
}

} // namespace

AudioData corrected (const AudioData& audio, const Correction& correction, double timing, double loudness)
{
    const double rate = audio.sampleRate;
    const bool moves = timing > 0.0 && ! correction.moves.empty(), levels = loudness > 0.0 && correction.loudness;
    if (! moves && ! levels)
        return audio;

    // The recording in pieces, each from one strum to the next.
    std::vector<Piece> pieces;
    std::vector<double> gains;
    long from = 0, to = 0;
    double gain = 0.0;
    for (const Move& m : correction.moves)
    {
        const long cut = std::lround ((m.from - early) * rate), least = std::lround (0.03 * rate);
        if (cut < from + least)
        {
            if (from == 0)
                gain = m.gain;              // the recording begins with this strum
            continue;
        }
        const long moved = std::max (moves ? std::lround ((m.at (timing) - early) * rate) : cut, to + least);
        pieces.push_back ({ from, cut, moved - to });
        gains.push_back (gain);
        from = cut;
        to = moved;
        gain = m.gain;
    }
    pieces.push_back ({ from, (long) audio.frames, audio.frames - from });
    gains.push_back (gain);

    const Small small = makeSmall (audio);
    AudioData out;
    out.sampleRate = rate;
    out.channels = audio.channels;
    out.frames = (int) (to + pieces.back().length);
    out.pcmFloat.reserve ((size_t) out.frames * (size_t) out.channels);

    double level = levels ? std::pow (10.0, loudness * gains.front() / 20.0) : 1.0;
    const double glide = 1.0 - std::exp (-1.0 / (0.0015 * rate));
    for (size_t p = 0; p < pieces.size(); ++p)
    {
        const Piece& piece = pieces[p];
        const Jump jump = findJump (small, piece, rate);
        const long left = piece.end - piece.from + jump.back - piece.length;       // what doesn't fit anymore
        const long fade = left == 0 || p + 1 == pieces.size() ? 0 : std::min (std::lround (hidden * rate), piece.length / 3);
        const double wanted = levels ? std::pow (10.0, loudness * gains[p] / 20.0) : 1.0;
        for (long n = 0; n < piece.length; ++n)
        {
            level += glide * (wanted - level);
            const long at = piece.from + n;
            for (int c = 0; c < out.channels; ++c)
            {
                double x;
                if (jump.at < 0 || at < jump.at)
                    x = audio.at (c, (int) at);
                else if (at >= jump.at + jump.fade)
                    x = audio.at (c, (int) (at - jump.back));
                else
                {
                    const double in = 0.5 - 0.5 * std::cos (3.14159265 * ((double) (at - jump.at) + 0.5) / (double) jump.fade), old = 1.0 - in;
                    x = (old * audio.at (c, (int) at) + in * audio.at (c, (int) (at - jump.back))) / std::sqrt (in * in + old * old + 2.0 * jump.alike * in * old);
                }
                if (const long k = n - (piece.length - fade); k >= 0)
                {
                    const double in = 0.5 - 0.5 * std::cos (3.14159265 * ((double) k + 0.5) / (double) fade);
                    x = x * (1.0 - in) + in * audio.at (c, (int) (piece.end - fade + k));
                }
                out.pcmFloat.push_back ((float) (level * x));
            }
        }
    }
    return out;
}

} // namespace julienne::guitar
