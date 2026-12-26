#include "WashPlayer.h"

namespace julienne
{

void WashPlayer::restart (const AudioData& a, const Wash& w, double position, double attackToUse, int nextToUse, int from, int to, bool repeats) noexcept
{
    audio = &a;
    wash = &w;
    at = position;
    attack = attackToUse;
    next = nextToUse;
    first = from;
    last = to;
    repeating = repeats;
    level = 1.0f;
    jumps = 0;
    plan = {};
    fadeLength = 0.0;
}

double WashPlayer::missing (const Clock& clock) const noexcept
{
    return (clock.due - clock.now) * clock.step / clock.rate - (next - at);
}

/** Finds the best place to go back from, and to. Runs once per hit or so, on the coarse copy: some 100,000 products. */
void WashPlayer::look (const Clock& clock) noexcept
{
    const double ms = audio->sampleRate * 0.001, room = next - attack;
    const double needed = missing (clock);
    const double latest = next - 1.0 * ms;
    if (needed < 0.5 * ms || at < attack)
        return;

    // Only the last part of the way to the next hit, unless the song has just slowed down and there is no time left.
    const double length = std::clamp (0.25 * room, 2.0 * ms, 30.0 * ms);
    if (at < std::min (attack + 0.75 * room, latest - length))
        return;

    // No attack is heard twice, and no piece so long that it would be noticed as one.
    const double fade = std::clamp (latest - at, 1.0 * ms, length);
    const double lowest = attack + std::min (20.0 * ms, 0.25 * room);
    const int cell = wash->cell, channels = wash->channels, points = std::max (2, (int) (fade / cell));
    const int frames = (int) (wash->coarse.size() / (size_t) channels);
    const float* x = wash->coarse.data();

    const int from = (int) (at / cell) + 1, to = std::max (from, (int) ((latest - fade) / cell));
    const double most = std::min (60.0 * ms, std::max (4.0 * ms, at - lowest));
    const int least = std::max (1, (int) std::ceil (std::min (needed, most) / cell));
    const int furthest = std::max (least, (int) (std::min (needed + 14.0 * ms, most) / cell));
    const int apart = std::max (1, (int) (ms / cell));

    float best = -2.0f, here = 1.0f, there = 1.0f;
    int bestFrom = from, bestBack = least;
    for (int t = from; t <= to; t += apart)
    {
        if (t + points >= frames)
            break;
        const float* u = x + (size_t) (t * channels);
        float a = 1.0e-12f;
        for (int i = 0; i < points * channels; ++i)
            a += u[i] * u[i];
        for (int back = least; back <= furthest && back <= t; ++back)
        {
            const float* v = u - back * channels;
            float both = 0.0f, b = 1.0e-12f;
            for (int i = 0; i < points * channels; ++i)
            {
                both += u[i] * v[i];
                b += v[i] * v[i];
            }
            const float score = both / std::sqrt (a * b);
            if (score > best)
            {
                best = score;
                bestFrom = t;
                bestBack = back;
                here = a;
                there = b;
            }
        }
    }

    plan.from = std::max (at, (double) bestFrom * cell);
    plan.back = (double) bestBack * cell;
    plan.fade = fade;
    plan.likeness = std::clamp (best, 0.0f, 0.98f);

    // Going back in a sound that dies away makes it louder again. Mostly let it go on dying away instead.
    const float louder = std::min (1.0f, std::sqrt (here / there));
    plan.gain = jumps == 0 ? std::pow (louder, 0.6f) : louder;
}

void WashPlayer::read (double position, const Kernel& kernel, float& l, float& r) const noexcept
{
    // Before the first hit of a repeating loop comes the end of the loop.
    if (repeating && position < first)
        position += last - first;
    const int frame = (int) std::floor (position);
    const float* taps = kernel.at (position - frame);
    l = r = 0.0f;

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
}

void WashPlayer::render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept
{
    const Kernel& kernel = Kernel::forSpeed (clock.step);
    Clock time = clock;

    if (fadeLength <= 0.0 && plan.from < 0.0)
        look (time);

    for (int i = 0; i < n; ++i, at += clock.step, gain += gainStep, time.now += clock.rate)
    {
        if (plan.from >= 0.0 && at >= plan.from)
        {
            const double needed = missing (time), ms = audio->sampleRate * 0.001;
            if (needed > 0.5 * ms)
            {
                // If the tempo has changed since, that match no longer fits. Being on time matters more.
                const bool fits = std::abs (plan.back - needed) < 16.0 * ms || plan.back < needed;
                older = at;
                olderLevel = level;
                at = std::max (attack, at - (fits ? plan.back : needed));
                level *= plan.gain;
                likeness = plan.likeness;
                fadeLength = plan.fade;
                fadeAt = 0.0;
                ++jumps;
            }
            plan = {};
        }

        float l, r;
        read (at, kernel, l, r);
        if (fadeLength > 0.0)
        {
            // Equal power for strangers, equal amplitude for lookalikes, and everything in between.
            float a, b;
            read (older, kernel, a, b);
            const float in = (float) (fadeAt / fadeLength), out = 1.0f - in;
            const float even = 1.0f / std::sqrt (in * in + out * out + 2.0f * likeness * in * out);
            l = (l * in * level + a * out * olderLevel) * even;
            r = (r * in * level + b * out * olderLevel) * even;
            older += clock.step;
            fadeAt += clock.step;
            if (fadeAt >= fadeLength)
                fadeLength = 0.0;
        }
        else
        {
            l *= level;
            r *= level;
        }
        left[i] += l * gain;
        right[i] += r * gain;
    }
}

} // namespace julienne
