/*
  ==============================================================================
    Julienne - SoundScore.h

    How clean a corrected take sounds, as far as numbers can tell: clicks that
    the recording doesn't have, strokes that come twice or not at all, and places
    where the sound dips or changes its color because something was joined there.
    Whether that is heard is up to the ears.
  ==============================================================================
*/
#pragma once

#include "../../guitar/Corrected.h"

#include <array>

namespace julienne::tests
{

/** The seconds at which something clicks: far more high sound than right before and right after. Strokes are left out,
    because what they begin with stays for a while. */
inline std::vector<double> clicksIn (const AudioData& audio)
{
    const int block = std::max (1, (int) (0.0005 * audio.sampleRate));
    std::vector<double> peaks;
    for (int c = 0; c < audio.channels; ++c)
        for (int b = 0; b < audio.frames / block; ++b)
        {
            double peak = 0.0;
            for (int n = b * block; n < (b + 1) * block; ++n)
                peak = std::max (peak, (double) std::abs (audio.at (c, n) - 3.0f * audio.at (c, n - 1) + 3.0f * audio.at (c, n - 2) - audio.at (c, n - 3)));
            if (c == 0)
                peaks.push_back (peak);
            else
                peaks[(size_t) b] = std::max (peaks[(size_t) b], peak);
        }

    std::vector<double> out;
    constexpr int around = 20;
    for (int b = around; b + around < (int) peaks.size(); ++b)
    {
        const double peak = peaks[(size_t) b];
        if (peak < 0.0005 || peak < peaks[(size_t) b - 1] || peak <= peaks[(size_t) b + 1])
            continue;
        std::vector<double> before (peaks.begin() + b - around, peaks.begin() + b - 1), after (peaks.begin() + b + 2, peaks.begin() + b + around + 1);
        std::sort (before.begin(), before.end());
        std::sort (after.begin(), after.end());
        if (peak > 5.0 * before[before.size() * 9 / 10] && peak > 5.0 * after[after.size() * 9 / 10])
            out.push_back ((b + 0.5) * block / audio.sampleRate);
    }
    return out;
}

struct SoundScore
{
    int joins = 0;
    int clicksBefore = 0, clicksAfter = 0;      // all of them
    int newClicks = 0;                          // those that the recording doesn't have at that place, or that come twice
    int strums = 0;
    int changed = 0;                            // strums whose first 20 ms aren't the recording's own, apart from their loudness
    int twice = 0;                              // strokes that the take doesn't have
    std::vector<double> dips;                   // dB, for every join: how far its loudest or softest moment is outside of both sides
    std::vector<double> steps;                  // dB, for every join: how much its color changes from right before to right after
    std::vector<double> off;                    // ms, for every strum: how far it is from where it was wanted
};

inline SoundScore scoreSound (const AudioData& before, const AudioData& after, const guitar::Correction& correction, const guitar::Plan& plan, double timing)
{
    SoundScore out;
    out.joins = (int) plan.joins.size();
    // Whether a click stands out enough to be counted also depends on what is around it, so every one is looked up.
    const double rate = before.sampleRate;
    const std::vector<double> clicks = clicksIn (after);
    out.clicksBefore = (int) clicksIn (before).size();
    out.clicksAfter = (int) clicks.size();
    std::vector<long> known;
    for (const double seconds : clicks)
    {
        const long n = std::lround (seconds * rate), ms = std::lround (0.001 * rate);
        double gain = 1.0;
        for (const guitar::Level& l : plan.levels)
            if (l.at <= n)
                gain = std::max (1.0, (double) l.gain);
        auto sharpest = [ms] (const AudioData& a, long at)
        {
            double most = 0.0;
            for (int c = 0; c < a.channels; ++c)
                for (int k = (int) (at - ms); k < (int) (at + ms); ++k)
                    most = std::max (most, (double) std::abs (a.at (c, k) - 3.0f * a.at (c, k - 1) + 3.0f * a.at (c, k - 2) - a.at (c, k - 3)));
            return most;
        };
        long place = n;
        double was = 0.0;                                           // in a crossfade it can come from either side
        for (size_t i = 0; i <= plan.joins.size(); ++i)
        {
            const long from = i == 0 ? 0 : plan.joins[i - 1].at, to = i == plan.joins.size() ? plan.frames : plan.joins[i].at + plan.joins[i].fade;
            const long shift = i == 0 ? 0 : plan.joins[i - 1].shift;
            if (n + ms >= from && n - ms < to)
                if (const double here = sharpest (before, n + shift); here > was)
                {
                    was = here;
                    place = n + shift;
                }
        }
        const bool again = std::any_of (known.begin(), known.end(), [&] (long k) { return std::abs (k - place) < 2 * ms; });
        out.newClicks += again || sharpest (after, n) > 1.4 * gain * was;
        known.push_back (place);
    }

    // Five bands, about two octaves each.
    constexpr std::array edges { 150.0, 500.0, 1500.0, 4500.0 };
    constexpr std::array weights { 0.1, 0.2, 0.3, 0.25, 0.15 };
    using Bands = std::array<std::vector<double>, 5>;               // sums of the power before every sample
    auto split = [&] (const AudioData& a)
    {
        Bands sums;
        std::array<double, 4> once {}, twice {};
        std::array<double, 5> sum {};
        for (auto& s : sums)
            s.assign (1, 0.0);
        for (int n = 0; n < a.frames; ++n)
        {
            double rest = a.at (0, n) + a.at (1, n);
            for (size_t b = 4; b-- > 0;)
            {
                const double amount = 1.0 - std::exp (-6.2832 * edges[b] / rate);
                once[b] += amount * (rest - once[b]);
                twice[b] += amount * (once[b] - twice[b]);
                sum[b + 1] += (rest - twice[b]) * (rest - twice[b]);
                rest = twice[b];
            }
            sum[0] += rest * rest;
            for (size_t b = 0; b < 5; ++b)
                sums[b].push_back (sum[b]);
        }
        return sums;
    };
    const Bands old = split (before), now = split (after);
    double usual = 0.0;
    for (const auto& b : old)
        usual += b.back() / before.frames;
    auto level = [&] (const Bands& s, size_t band, long from, long to)
    {
        const long last = (long) s[band].size() - 1;
        const double power = (s[band][(size_t) std::clamp (to, 0l, last)] - s[band][(size_t) std::clamp (from, 0l, last)]) / (double) (to - from);
        return 10.0 * std::log10 (power + 1.0e-4 * usual);          // what is 40 dB below the take doesn't count
    };

    long shift = 0;
    for (const guitar::Join& j : plan.joins)
    {
        // The window is long enough for the low notes.
        const long middle = j.at + j.fade / 2, half = std::max (j.fade / 4, std::lround (0.004 * rate)), window = std::lround (0.025 * rate);
        double dip = 0.0, step = 0.0;
        for (size_t b = 0; b < 5; ++b)
        {
            const double here = level (now, b, middle - half, middle + half), left = level (old, b, middle - half + shift, middle + half + shift), right = level (old, b, middle - half + j.shift, middle + half + j.shift);
            dip += weights[b] * std::max ({ 0.0, here - std::max (left, right), std::min (left, right) - here });
            step += weights[b] * std::abs (level (old, b, middle - window + shift, middle + shift) - level (old, b, middle - window + j.shift, middle + j.shift));
        }
        out.dips.push_back (dip);
        out.steps.push_back (step);
        shift = j.shift;
    }

    std::vector<double> strumsAt;
    for (size_t i = 0; i < plan.strums.size(); ++i)
    {
        const long to = plan.strums[i], from = std::lround (correction.moves[i].from * rate);
        strumsAt.push_back ((double) to / rate);
        out.off.push_back (1000.0 * std::abs (strumsAt.back() - correction.moves[i].at (timing)));
        double both = 0.0, one = 1.0e-20, other = 1.0e-20;
        for (long n = 0; n < std::lround (0.02 * rate); ++n)
        {
            const double a = before.at (0, (int) (from + n)), b = after.at (0, (int) (to + n));
            both += a * b;
            one += a * a;
            other += b * b;
        }
        out.changed += both < 0.999 * std::sqrt (one * other) - 1.0e-9;
    }
    out.strums = (int) strumsAt.size();

    // A stroke that isn't one of the take: something begins near a join, and at that place of the recording it doesn't,
    // or it does but comes a second time. findStrums is no help here: it judges every strum by the whole take, so it
    // finds others as soon as anything moves.
    auto riseIn = [&] (const Bands& s, long n)
    {
        double most = 0.0;
        const long ms = std::lround (0.001 * rate);
        for (size_t b = 1; b < 5; ++b)                              // the lowest band is too slow for this
            if (const double here = level (s, b, n, n + 8 * ms); here > 10.0 * std::log10 (b == 4 ? 0.0003 * usual : 0.003 * usual))
                most = std::max (most, here - level (s, b, n - 15 * ms, n - ms));
        return most;
    };
    shift = 0;
    long heardUntil = 0;
    const long near = std::lround (0.012 * rate);
    for (size_t i = 0; i < plan.joins.size(); ++i)
    {
        const guitar::Join& j = plan.joins[i];
        const long back = shift - j.shift, next = i + 1 < plan.joins.size() ? plan.joins[i + 1].at : plan.frames;
        const long from = std::max (heardUntil, j.at), to = std::min (next, j.at + j.fade + std::max (std::lround (0.01 * rate), back));
        for (long n = from; n < to; n += std::lround (0.002 * rate))
        {
            if (std::any_of (strumsAt.begin(), strumsAt.end(), [&] (double at) { return std::abs (std::lround (at * rate) - n) < near; }))
                continue;
            const double rise = riseIn (now, n);
            if (rise < 6.0)
                continue;
            double was = 0.0;
            for (long k = -4; k <= 4; ++k)
                was = std::max (was, riseIn (old, n + j.shift + k * std::lround (0.001 * rate)));
            if (rise > was + 3.0 || n < j.at + j.fade / 2 + back)
            {
                ++out.twice;
                heardUntil = n + std::lround (0.03 * rate);
                break;
            }
        }
        shift = j.shift;
    }
    return out;
}

} // namespace julienne::tests
