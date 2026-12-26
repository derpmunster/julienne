#include "WashPlayer.h"
#include "Kernel.h"

namespace julienne
{

namespace
{
constexpr double decayFrom = 0.40;      // of the way to the next hit
constexpr double decayBy = 9.0;         // dB, just before it
constexpr double closesBy = 3.0;        // octaves, from 16 kHz
} // namespace

void WashPlayer::restart (const AudioData& a, const RoomTails& t, double position, double attackToUse, int nextToUse, int from, int to, bool repeats) noexcept
{
    audio = &a;
    tails = &t;
    gap = t.find (attackToUse, nextToUse, (int) (0.005 * a.sampleRate));
    next = nextToUse;
    first = from;
    last = to;
    repeating = repeats;
    at = position;
    crossed = 0.0;
    rings = false;
    attack = attackToUse;
    level = open = 1.0f;
}

void WashPlayer::read (Part part, double position, const Kernel& kernel, float& l, float& r) const noexcept
{
    // Before the first hit of a repeating loop comes the end of the loop.
    if (part != Part::late && repeating && position < first)
        position += last - first;
    const int frame = (int) std::floor (position), channels = audio->channels;
    const float* taps = kernel.at (position - frame);
    const int from = frame - Kernel::before, to = from + Kernel::points;
    l = r = 0.0f;

    const bool plain = part == Part::recording || (part == Part::early ? to < gap->split : from >= gap->split);
    if (plain && from >= 0 && to + 1 < audio->frames)
    {
        const size_t k = (size_t) frame * (size_t) channels;
        if (audio->is16Bit())
        {
            channels == 2 ? Kernel::read<2> (audio->pcm16.data() + k, taps, l, r) : Kernel::read<1> (audio->pcm16.data() + k, taps, l, r);
            l *= 1.0f / 32768.0f;
            r *= 1.0f / 32768.0f;
        }
        else
            channels == 2 ? Kernel::read<2> (audio->pcmFloat.data() + k, taps, l, r) : Kernel::read<1> (audio->pcmFloat.data() + k, taps, l, r);
        return;
    }

    for (int k = 0; k < Kernel::points; ++k)
    {
        const int i = from + k, beyond = plain ? -1 : part == Part::early ? i - gap->split : gap->split - 1 - i;
        if (plain || beyond < 0)
        {
            l += taps[k] * audio->at (0, i);
            r += taps[k] * audio->at (channels - 1, i);
        }
        else if (beyond < gap->count)
        {
            const float* x = part == Part::early ? tails->forward (*gap, beyond) : tails->backward (*gap, beyond);
            l += taps[k] * x[0];
            r += taps[k] * x[channels - 1];
        }
    }
}

void WashPlayer::render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept
{
    const Kernel& kernel = Kernel::forSpeed (clock.step);
    const double ms = audio->sampleRate * 0.001;
    const double remaining = std::max (0.0, (clock.due - clock.now) * clock.step / clock.rate);    // until the next hit
    const double missing = remaining - (next - at);

    if (gap != nullptr && crossed <= 0.0 && missing > 0.01)
    {
        // Some 4 ms of the recording on either side of the split take part in the fade.
        const double beside = std::min (4.0 * ms, 0.4 * (gap->next - gap->split));
        if (at + n * clock.step >= gap->split - beside)
        {
            // If the song has only slowed down after the split, it takes what is left.
            rings = at <= gap->split;
            crossing = rings ? missing + 2.0 * beside : std::clamp (next - at - ms, ms, 8.0 * ms);
            likeness = rings ? (float) std::exp (-missing / (4.0 * ms)) : 0.0f;
            crossed = 1.0e-9;
        }
    }
    // The second part has to arrive with the hit. While it is hardly heard it can still be moved.
    if (crossed > 0.0 && crossed < 0.02)
        late = next - remaining;

    // How far the decay has come by the end of this block. From a quarter slower on it is all there. In dB it falls in a
    // nearly straight line, and the low-pass in octaves.
    const double slower = std::clamp ((clock.step / clock.rate - 1.0) / 0.3, 0.0, 1.0), ahead = n * clock.step;
    const double way = std::clamp ((at + ahead - attack) / std::max (1.0, at - attack + remaining), 0.0, 1.0);
    const double fallen = slower * std::pow (std::max (0.0, way - decayFrom) / (1.0 - decayFrom), 1.2);
    const float each = 1.0f / (float) n, most = (float) (ahead / (4.0 * ms));       // a tempo change takes a few milliseconds
    const float levelStep = std::clamp ((float) std::pow (10.0, -0.05 * decayBy * fallen) - level, -most, most) * each;
    const float opens = fallen > 0.0 ? (float) (1.0 - std::exp (-6.2832 * 16000.0 * std::exp2 (-closesBy * fallen) / audio->sampleRate)) : 1.0f;
    const float openStep = std::clamp (opens - open, -most, most) * each;

    for (int i = 0; i < n; ++i, at += clock.step, late += clock.step, gain += gainStep, level += levelStep, open += openStep)
    {
        float l = 0.0f, r = 0.0f;
        if (crossed < 1.0)
        {
            read (rings ? Part::early : Part::recording, at, kernel, l, r);
            // Never into the next hit.
            if (! rings || gap == nullptr)
            {
                const float ends = (float) std::clamp ((next - at - Kernel::points) / (3.0 * ms), 0.0, 1.0);
                if (missing > ms && ends < 1.0f)
                {
                    l *= ends;
                    r *= ends;
                }
            }
        }
        if (crossed > 0.0)
        {
            float a, b;
            read (Part::late, late, kernel, a, b);
            if (remaining - i * clock.step > next - late + ms)
            {
                const float ends = (float) std::clamp ((next - late - Kernel::points) / (3.0 * ms), 0.0, 1.0);
                a *= ends;
                b *= ends;
            }

            // Equal power for strangers, equal amplitude for lookalikes, and everything in between.
            const float x = (float) std::min (1.0, crossed) * 1.5707963f, in = std::sin (x), out = std::cos (x);
            const float even = 1.0f / std::sqrt (1.0f + 2.0f * likeness * in * out);
            l = (l * out + a * in) * even;
            r = (r * out + b * in) * even;
            crossed = std::min (1.0, crossed + clock.step / crossing);
        }
        if (open == 1.0f)
        {
            lowLeft[0] = lowLeft[1] = l;
            lowRight[0] = lowRight[1] = r;
        }
        lowLeft[0]  += open * (l - lowLeft[0]);
        lowLeft[1]  += open * (lowLeft[0] - lowLeft[1]);
        lowRight[0] += open * (r - lowRight[0]);
        lowRight[1] += open * (lowRight[0] - lowRight[1]);
        left[i]  += lowLeft[1] * level * gain;
        right[i] += lowRight[1] * level * gain;
    }
}

} // namespace julienne
