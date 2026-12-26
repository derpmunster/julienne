#include "WashPlayer.h"
#include "Kernel.h"

namespace julienne
{

void WashPlayer::restart (const AudioData& a, double position, double attackToUse, int nextToUse, int from, int to, bool repeats) noexcept
{
    audio = &a;
    at = position;
    attack = attackToUse;
    next = nextToUse;
    first = from;
    last = to;
    repeating = repeats;
    level = open = 1.0f;
}

double WashPlayer::faded (double position, const Clock& clock) const noexcept
{
    // The part of the way to the next hit that a slower song leaves empty, half as much again: nearly half of the way at a
    // quarter slower, and never more than 70%. A hit keeps its first 40 ms in any case.
    const double slower = clock.step / clock.rate - 1.0, room = next - attack;
    if (slower < 1.0e-6)
        return 0.0;
    const double length = std::min (std::min (0.7, 1.5 * slower) * room, std::max (0.25 * room, room - 0.040 * audio->sampleRate));
    return std::clamp (1.0 - (next - position) / length, 0.0, 1.0);
}

/** 30 dB in a straight line, as a room dies away, and to nothing at the very end. */
float WashPlayer::levelAt (double faded) noexcept
{
    const float x = (float) faded, x2 = x * x, x4 = x2 * x2;
    return std::exp (-3.45f * x) * (1.0f - x4 * x4);
}

void WashPlayer::render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept
{
    const Kernel& kernel = Kernel::forSpeed (clock.step);
    const double end = faded (at + n * clock.step, clock);
    const float each = 1.0f / (float) n;

    // A tempo change may move the fade. The level then gets there within a few milliseconds.
    // And always before the next hit, or that would be heard too early.
    const double rest = next - at - Kernel::points, on = n * clock.step;
    const float most = (float) (on / (0.004 * audio->sampleRate) + (rest > on ? on / rest : 1.0) * (rest < 0.004 * audio->sampleRate ? 1.0 : 0.0));
    const float levelStep = std::clamp (levelAt (end) - level, -most, most) * each;

    // From 16 kHz down to 250 Hz. It is ahead of the level, or there would be nothing left to hear it on.
    const double cutoff = 16000.0 * std::exp2 (-6.0 * std::min (1.0, 2.0 * end)) / audio->sampleRate;
    const float openStep = ((end > 0.0 ? (float) (1.0 - std::exp (-6.2832 * cutoff)) : 1.0f) - open) * each;

    for (int i = 0; i < n; ++i, at += clock.step, gain += gainStep, level += levelStep, open += openStep)
    {
        // Before the first hit of a repeating loop comes the end of the loop.
        const double position = repeating && at < first ? at + (last - first) : at;
        const int frame = (int) std::floor (position);
        const float* taps = kernel.at (position - frame);
        float l = 0.0f, r = 0.0f;

        if (frame >= Kernel::before && frame + Kernel::points / 2 + 1 < audio->frames)
        {
            const size_t k = (size_t) frame * (size_t) audio->channels;
            if (audio->is16Bit())
            {
                audio->channels == 2 ? Kernel::read<2> (audio->pcm16.data() + k, taps, l, r) : Kernel::read<1> (audio->pcm16.data() + k, taps, l, r);
                l *= 1.0f / 32768.0f;
                r *= 1.0f / 32768.0f;
            }
            else
                audio->channels == 2 ? Kernel::read<2> (audio->pcmFloat.data() + k, taps, l, r) : Kernel::read<1> (audio->pcmFloat.data() + k, taps, l, r);
        }
        else
            for (int k = 0; k < Kernel::points; ++k)
            {
                l += taps[k] * audio->at (0, frame - Kernel::before + k);
                r += taps[k] * audio->at (1, frame - Kernel::before + k);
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
