#include "Ends.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <vector>

namespace julienne::tahdistin
{

namespace
{

constexpr double stepSeconds = 0.01;

/** How loud each hundredth of a second is, below and above 1.5 kHz, in dB. Hiss is high and hum is low, so what rings on
    quietly stands out in one of them for longer than in both together. */
struct Levels
{
    std::array<std::vector<float>, 2> band;
    int step = 1, count = 0;

    explicit Levels (const AudioData& a) : step (std::max (1, (int) (stepSeconds * a.sampleRate))), count (a.frames / step)
    {
        for (auto& b : band)
            b.assign ((size_t) count, -120.0f);
        std::vector<double> power[2];
        for (auto& p : power)
            p.assign ((size_t) count, 0.0);
        const double w = std::tan (3.14159265358979 * 1500.0 / a.sampleRate), h = std::tan (3.14159265358979 * 30.0 / a.sampleRate);
        const double g = 1.0 / (1.0 + 1.41421356 * w + w * w), slow = h / (1.0 + h);
        for (int c = 0; c < a.channels; ++c)
        {
            double s1 = 0.0, s2 = 0.0, rumble = 0.0;
            for (int n = 0; n < count * step; ++n)
            {
                const double in = a.at (c, n);
                rumble += 2.0 * slow * (in - rumble);                       // what is below 30 Hz is no music
                const double x = in - rumble, high = (x - (1.41421356 + w) * s1 - s2) * g, mid = s1 + w * high, low = s2 + w * mid;
                s1 = mid + w * high;
                s2 = low + w * mid;
                power[0][(size_t) (n / step)] += low * low;
                power[1][(size_t) (n / step)] += (x - low) * (x - low);
            }
        }
        for (size_t b = 0; b < 2; ++b)
            for (size_t i = 0; i < (size_t) count; ++i)
                band[b][i] = (float) std::max (-120.0, 10.0 * std::log10 (power[b][i] / (step * a.channels) + 1.0e-12));
    }
};

float middle (std::vector<float> v, double part = 0.5)
{
    if (v.empty())
        return -120.0f;
    const auto at = v.begin() + (long) (part * (double) (v.size() - 1));
    std::nth_element (v.begin(), at, v.end());
    return *at;
}

struct Sound
{
    int from = 0, to = 0;
    float peak = -120.0f;       // above the limit
    float level = -120.0f;
};

struct Empty
{
    int steps = 0;                      // -1 = nobody plays at all
    std::array<float, 2> limit {};      // nothing but noise is below it, in both bands
    bool noisy = false;                 // and that noise can be heard
};

/** What is empty at the beginning of `level`. The end is looked at the same way, from behind. */
Empty emptyPart (const std::array<std::vector<float>, 2>& level, float loud, const Levels* noise)
{
    constexpr int still = 50;                                               // half a second
    const int count = (int) level[0].size();
    Empty out;
    if (count < 2 * still)
        return out;

    // 1. How loud it is while nobody plays: the quietest half second that stays as it is. A note that rings out gets
    //    quieter all the time, so it isn't that, unless hardly anybody could hear it.
    auto& limit = out.limit;
    for (size_t b = 0; b < 2; ++b)
    {
        float quietest = 1000.0f, wavers = 0.0f;
        const float inaudible = loud - 60.0f;
        if (noise != nullptr && noise->count >= 10)
        {
            quietest = middle (noise->band[b]);
            wavers = middle (noise->band[b], 0.9) - quietest;
        }
        for (int i = 0; i + still <= count; i += 5)
        {
            const auto at = level[b].begin() + i;
            const float all = middle ({ at, at + still }), change = std::abs (middle ({ at, at + still / 2 }) - middle ({ at + still / 2, at + still }));
            if ((change < 2.0f || all < inaudible) && all < quietest)
            {
                quietest = all;
                wavers = middle ({ at, at + still }, 0.9) - all;
            }
        }
        out.noisy = out.noisy || (quietest > inaudible && quietest < 0.0f);
        limit[b] = std::max (inaudible, std::min (quietest + std::clamp (3.0f * wavers, 1.5f, 5.0f), loud - 23.0f));
    }

    // 2. Everything that is louder than that, as single sounds.
    std::vector<Sound> sounds;
    for (int i = 0; i < count; ++i)
    {
        const float over = std::max (level[0][(size_t) i] - limit[0], level[1][(size_t) i] - limit[1]);
        if (over <= 0.0f)
            continue;
        if (sounds.empty() || i - sounds.back().to > 8)
            sounds.push_back ({ i, i, -120.0f, -120.0f });
        Sound& s = sounds.back();
        s.to = i + 1;
        s.peak = std::max (s.peak, over);
        s.level = std::max ({ s.level, level[0][(size_t) i], level[1][(size_t) i] });
    }

    // 3. A pop, a click of the mouse or a bump against the guitar isn't playing: short, by itself, and not as loud.
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        const Sound& s = sounds[i];
        const int length = s.to - s.from, alone = i + 1 < sounds.size() ? sounds[i + 1].from - s.to : count;
        const bool slip = length <= 2 || (length <= 6 && s.peak < 6.0f) || (alone > still && (length <= 4 || (length <= 20 && s.level < loud - 14.0f)));
        if (! slip)
        {
            out.steps = s.from;
            return out;
        }
    }
    out.steps = -1;
    return out;
}

} // namespace

Ends findEnds (const AudioData& a, const AudioData* noiseAlone)
{
    const Ends whole { 0, a.frames, 0 };
    Levels levels (a);
    if (levels.count < 100)
        return whole;
    std::vector<float> all;
    for (size_t i = 0; i < (size_t) levels.count; ++i)
        all.push_back (std::max (levels.band[0][i], levels.band[1][i]));
    const float loud = middle (all, 0.9);
    if (loud < -90.0f)
        return whole;

    std::unique_ptr<const Levels> noise;
    if (noiseAlone != nullptr)
        noise = std::make_unique<const Levels> (*noiseAlone);
    const Empty first = emptyPart (levels.band, loud, noise.get());
    for (auto& b : levels.band)
        std::reverse (b.begin(), b.end());
    const Empty last = emptyPart (levels.band, loud, noise.get());
    for (auto& b : levels.band)
        std::reverse (b.begin(), b.end());
    const int before = first.steps, after = last.steps;
    if (before < 0 || after < 0)
        return whole;

    // A little air, more of it at the end: under the noise a string rings on for a while.
    Ends out = whole;
    if (before > 10)
        out.from = (before - 5) * levels.step;
    if (after > 60)
    {
        out.to = (levels.count - after + 40) * levels.step;
        out.fade = 30 * levels.step;
    }
    if (out.to - out.from < a.sampleRate / 2)
        return whole;

    // The longest part outside that has no pop in it.
    auto listen = [&] (int from, int to, const Empty& e)
    {
        for (int i = from, began = from; e.noisy && i <= to; ++i)
        {
            const bool quiet = i < to && levels.band[0][(size_t) i] < e.limit[0] && levels.band[1][(size_t) i] < e.limit[1]
                               && std::max (levels.band[0][(size_t) i], levels.band[1][(size_t) i]) > -110.0f;
            if (quiet)
                continue;
            if (i - began >= 20 && (i - began) * levels.step > out.noiseTo - out.noiseFrom)
            {
                out.noiseFrom = began * levels.step;
                out.noiseTo = i * levels.step;
            }
            began = i + 1;
        }
    };
    listen (0, out.from / levels.step, first);
    if (out.fade > 0)
        listen (out.to / levels.step, levels.count, last);
    return out;
}

} // namespace julienne::tahdistin
