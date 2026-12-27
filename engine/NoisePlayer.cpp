#include "NoisePlayer.h"

namespace julienne
{

void NoisePlayer::restart (const Layers& l, int anchorIndex, int loopEnd, double position, double attackEndToUse, double sampleRate, float punchToUse) noexcept
{
    layers = &l;
    anchor = anchorIndex;
    begin = l.anchors[(size_t) anchor].position;
    end = anchor + 1 < (int) l.anchors.size() ? std::min (loopEnd, l.anchors[(size_t) anchor + 1].position) : loopEnd;

    stream = position;
    attackEnd = attackEndToUse;
    current = { position, 1.0, 1.0f, true };
    fading = false;
    hop = std::clamp ((end - begin) * 0.3, 64.0, 0.0125 * sampleRate);
    spread = 0.040 * sampleRate;
    attackLength = std::min (0.006 * sampleRate, 0.25 * (end - begin));
    for (Heard& h : heard)
        h = { -1.0e9, 1.0, -1.0e9 };
    nextGrain = std::max (position, attackEnd - 0.5 * hop);
    source = -1.0;

    const Piece& piece = l.noise.pieces[(size_t) anchor];
    punch = punchToUse;
    lasting = std::max (attackEnd, begin + (punch > 0.0f ? piece.length : 0));
    lastLevel = end - std::min (0.012 * sampleRate, 0.25 * (end - begin));
    fall = piece.fall[0];
    ground = l.noise.ground[(size_t) anchor];
    behind = 0.0;
    random = (uint32_t) l.anchors[(size_t) anchor].position * 2654435761u + 12345u;
}

bool NoisePlayer::plan (int n, const Clock& clock) noexcept
{
    const double reach = stream + n * clock.step;

    while (current.verbatim && ! fading && reach > nextGrain)
    {
        // Stay with the recording while it is where the music is.
        const double ahead = clock.after (nextGrain + hop - stream);
        const double drift = steer (clock, nextGrain, clock.after (nextGrain - stream), ahead).source - (nextGrain + hop);
        if (std::abs (drift) > 0.0004 * hop || nextGrain + 2.0 * hop > end)
        {
            if (std::abs (drift) <= 0.0004 * hop && std::abs (clock.rate / clock.step - 1.0) < 1.0e-6)
            {
                nextGrain = end + 1.0e6;
                break;
            }
            return false;
        }
        nextGrain += 0.5 * hop;
    }
    return current.verbatim && ! fading && reach <= nextGrain;
}

void NoisePlayer::startGrain (const Clock& clock) noexcept
{
    const int channels = layers->noise.channels;
    const int16_t* flat = layers->noise.flat.data();

    for (size_t i = std::size (heard) - 1; i > 0; --i)
        heard[i] = heard[i - 1];
    heard[0] = { current.position, current.direction, stream };

    previous = current;
    current.verbatim = false;
    fadeStart = stream;
    fading = true;

    // Where the piece should be at its loudest: the source position when its fade-in ends.
    const double from = clock.after (0.0);
    const double middle = steer (clock, std::clamp (source, begin, end), from, clock.after (hop)).source;
    const double lowest = begin + attackLength + hop + Kernel::points;
    const double highest = end - hop - Kernel::points;

    // The loudness is out of it, so a piece may come from anywhere near. Out of a dozen, take the
    // one that repeats least of what was heard in the last moments. Backwards counts as new.
    double centre = 0.0, leastRepeat = 1.0e9;
    for (int i = 0; i < 12; ++i)
    {
        random = random * 1664525u + 1013904223u;
        const double away = (double) (random >> 8) * (2.0 / 16777216.0) - 1.0;
        const double c = lowest < highest ? std::clamp (middle + away * spread, lowest, highest) : 0.5 * (begin + end);
        const double direction = (i & 1) != 0 ? 1.0 : -1.0;
        const double start = c - direction * hop;
        double repeat = 0.3 * std::abs (away);

        for (const Heard& h : heard)
        {
            if (h.direction != direction)
                continue;
            const double moved = (start - h.position) * direction;           // further on in the recording
            const double shared = 1.0 - std::abs (moved) / (2.0 * hop);
            const double ago = (stream - h.stream) - moved;                  // how long ago that sound was heard
            if (shared > 0.0)
                repeat += shared * std::exp (-std::abs (ago) / (4.0 * hop));
        }
        if (repeat < leastRepeat)
        {
            leastRepeat = repeat;
            centre = c;
            current.direction = direction;
        }
    }

    // Slide it by up to 4 ms to where it continues the piece before it best, either way up.
    // Compared at 11 kHz: above that it is noise anyway.
    constexpr int longest = 160, slides = 44;
    const int skip = std::max (1, layers->noise.cell / 8);
    const int length = std::min (longest, (int) hop / skip);
    float wanted[longest];
    float found[longest + 2 * slides + 1];

    auto coarse = [&] (double position) noexcept
    {
        const int i = std::clamp ((int) position, 0, (int) (layers->noise.flat.size() / (size_t) channels) - skip - 1);
        float sum = 0.0f;
        for (int k = 0; k < skip * channels; ++k)
            sum += (float) flat[i * channels + k];
        return sum;
    };

    for (int i = 0; i < length; ++i)
        wanted[i] = coarse (previous.position + previous.direction * i * skip) * previous.polarity;

    const double first = centre - current.direction * hop;
    for (int i = 0; i < length + 2 * slides + 1; ++i)
        found[i] = coarse (first + current.direction * (i - slides) * skip);

    float wantedEnergy = 1.0f, energy = 1.0f, best = 0.0f, here = 0.0f;
    int bestSlide = slides;
    for (int i = 0; i < length; ++i)
    {
        wantedEnergy += wanted[i] * wanted[i];
        energy += found[i] * found[i];
    }
    for (int s = 0; s <= 2 * slides; ++s)
    {
        float sum = 0.0f;
        for (int i = 0; i < length; ++i)
            sum += wanted[i] * found[s + i];
        const float score = sum / std::sqrt (std::max (1.0f, energy) * wantedEnergy);
        if (s == slides)
            here = score;
        if (std::abs (score) > std::abs (best))
        {
            best = score;
            bestSlide = s;
        }
        energy += found[s + length] * found[s + length] - found[s] * found[s];
    }

    // Pure noise joins equally well everywhere, and the best match would only be the most familiar one.
    if (std::abs (best) < 0.5f)
    {
        best = here;
        bestSlide = slides;
    }

    double start = first + current.direction * (bestSlide - slides) * skip;
    // Never into the next hit, whichever way it runs.
    const double furthest = current.direction > 0.0 ? end - 2.0 * hop - Kernel::points : end - Kernel::points;
    start = std::min (start, furthest);
    current.position = start;
    current.polarity = best < 0.0f ? -1.0f : 1.0f;
    likeness = std::min (0.98f, std::abs (best));
}

/** The loudness at the source position, less what the sound has faded while the source fell behind.
    A snare may not take the ride under it down with it. */
float NoisePlayer::loudness() const noexcept
{
    const float level = layers->noise.levelAt (anchor, std::min (source, lastLevel) - begin);
    const float further = fall * (float) layers->noise.pieces[(size_t) anchor].fadeAfter (behind + punch * std::max (0.0, source - lastLevel));
    return further > 0.0f ? std::max (level * std::exp (-further), std::min (level, ground)) : level;
}

/** Loudness along a straight run through the recording, for up to a few samples at a time. */
struct NoisePlayer::LevelRun
{
    LevelRun (const NoiseLayer& noise, int anchor, double offset, double step) noexcept
        : run (noise.level.data() + noise.firstLevel[(size_t) anchor]),
          last ((double) (noise.firstLevel[(size_t) anchor + 1] - noise.firstLevel[(size_t) anchor]) - 1.001),
          x (offset / noise.cell), dx (step / noise.cell)
    {
    }

    float next() noexcept
    {
        const double at = std::clamp (x, 0.0, last);
        const int i = (int) at;
        x += dx;
        return run[i] + (run[i + 1] - run[i]) * (float) (at - i);
    }

    const float* run;
    double last, x, dx;
};

/** Adds one piece of noise with a loudness and a gain that both run in straight lines. */
void NoisePlayer::play (Grain& grain, float* left, float* right, int n, const Clock& clock, const Kernel& kernel,
                        float curve, float curveStep, float gain, float gainStep) const noexcept
{
    const NoiseLayer& noise = layers->noise;
    const int channels = noise.channels, frames = (int) (noise.flat.size() / (size_t) channels);
    const int16_t* flat = noise.flat.data();
    const double step = grain.direction * clock.step;

    // The first moments of a hit's fade-in still belong to the sound before it.
    const int owner = grain.verbatim && grain.position < begin - 1.0e-6 && anchor > 0 ? anchor - 1 : anchor;
    LevelRun recorded (noise, owner, grain.position - layers->anchors[(size_t) owner].position, step);

    for (int i = 0; i < n; ++i, grain.position += step, curve += curveStep, gain += gainStep)
    {
        const int at = (int) std::floor (grain.position);
        const float* taps = kernel.at (grain.position - at);
        float l = 0.0f, r = 0.0f;

        // Every hit has its own loudness curve. Right at a hit the kernel reaches across to the other sound,
        // whose samples need the loudness they were stored with.
        const int seam = layers->anchors[(size_t) anchor].position;
        if (grain.verbatim && anchor > 0 && at - Kernel::before < seam && at - Kernel::before + Kernel::points > seam)
        {
            for (int k = 0; k < Kernel::points; ++k)
            {
                const int j = at - Kernel::before + k;
                if (j < 0 || j >= frames)
                    continue;
                const int whose = j < seam ? anchor - 1 : anchor;
                const float x = taps[k] * noise.levelAt (whose, j - layers->anchors[(size_t) whose].position);
                l += x * (float) flat[j * channels];
                r += x * (float) flat[j * channels + channels - 1];
            }
            recorded.next();
            left[i] += l * gain * grain.polarity;
            right[i] += r * gain * grain.polarity;
            continue;
        }

        if (at >= Kernel::before && at + Kernel::points / 2 + 1 < frames)
        {
            if (channels == 2) Kernel::read<2> (flat + (size_t) at * 2, taps, l, r);
            else               Kernel::read<1> (flat + at, taps, l, r);
        }
        else
            for (int k = 0; k < Kernel::points; ++k)
            {
                const int j = at - Kernel::before + k;
                if (j < 0 || j >= frames)
                    continue;
                l += taps[k] * (float) flat[j * channels];
                r += taps[k] * (float) flat[j * channels + channels - 1];
            }

        const float g = (grain.verbatim ? recorded.next() : curve) * gain * grain.polarity;
        left[i] += l * g;
        right[i] += r * g;
    }
}

void NoisePlayer::render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept
{
    const Kernel& kernel = Kernel::forSpeed (clock.step);
    Clock time = clock;

    // Equal power for strangers, equal amplitude for lookalikes, and everything in between.
    auto fadeGains = [this] (double at, float& in, float& out) noexcept
    {
        const float x = (float) std::clamp ((at - fadeStart) / hop, 0.0, 1.0) * 1.5707963f;
        const float up = std::sin (x), down = std::cos (x), even = 1.0f / std::sqrt (1.0f + 2.0f * likeness * up * down);
        in = up * even;
        out = down * even;
    };

    while (n > 0)
    {
        if (! fading && stream >= nextGrain - 1.0e-9)
        {
            if (source < 0.0)
                source = std::max (begin, current.position);
            startGrain (time);
        }

        // Straight lines of at most 16 samples, up to the next change.
        const double change = fading ? fadeStart + hop : nextGrain;
        int m = std::clamp ((int) std::ceil ((change - stream) / clock.step), 1, std::min (n, 16));
        if (current.verbatim && current.position < begin - 1.0e-6)
            m = std::clamp ((int) std::ceil ((begin - current.position) / clock.step), 1, m);
        const float each = 1.0f / (float) m;

        float curve = 0.0f, curveStep = 0.0f;
        if (source >= 0.0)
        {
            curve = loudness();
            const Clock::Step next = steer (time, source, time.now, time.now + m * time.rate);
            source = next.source;
            behind += next.behind;
            curveStep = (loudness() - curve) * each;
        }

        if (fading)
        {
            float in, out, inEnd, outEnd;
            fadeGains (stream, in, out);
            fadeGains (stream + m * clock.step, inEnd, outEnd);
            const float gainEnd = gain + (float) m * gainStep;
            play (current, left, right, m, clock, kernel, curve, curveStep, in * gain, (inEnd * gainEnd - in * gain) * each);
            play (previous, left, right, m, clock, kernel, curve, curveStep, out * gain, (outEnd * gainEnd - out * gain) * each);
        }
        else
            play (current, left, right, m, clock, kernel, curve, curveStep, gain, gainStep);

        stream += m * clock.step;
        time.now += m * time.rate;
        gain += (float) m * gainStep;
        left += m;
        right += m;
        n -= m;

        if (fading && stream >= fadeStart + hop - 1.0e-9)
        {
            fading = false;
            nextGrain = stream;
        }
    }
}

} // namespace julienne
