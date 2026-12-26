#include "WashPlayer.h"
#include "Kernel.h"

namespace julienne
{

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

    for (int i = 0; i < n; ++i, at += clock.step, late += clock.step, gain += gainStep)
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
        left[i] += l * gain;
        right[i] += r * gain;
    }
}

} // namespace julienne
