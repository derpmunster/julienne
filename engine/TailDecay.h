/*
  ==============================================================================
    Julienne - TailDecay.h

    What rings between two hits, turned down when the song is slower than the
    loop: the level falls and a low-pass closes with it, as in a drier room. How
    far is up to the producer. At the loop's own tempo, and faster, it does
    nothing.
  ==============================================================================
*/
#pragma once

#include <algorithm>
#include <cmath>

namespace julienne
{

/** How far tails are turned down, from 0 to 1. These three were all there was before 0.0.10. */
struct Tails
{
    static constexpr float soft = 0.0f, medium = 0.5f, strong = 1.0f;
};

class TailDecay
{
public:
    /** A hit begins and is all there. */
    void open() noexcept { level = pass = 1.0f; }

    bool isOpen() const noexcept { return level >= 1.0f && pass >= 1.0f; }

    /** way: how far it is to the next hit at the end of these n samples, 0..1. slower: 1 = as fast as the loop.
        moved: how much sound they are, in milliseconds. */
    void process (float* left, float* right, int n, float tails, double way, double slower, double moved, double sampleRate) noexcept
    {
        // Up to the middle it falls further, and from there on also sooner.
        const double lower = std::min (1.0, 2.0 * tails), upper = std::max (0.0, 2.0 * tails - 1.0);
        struct { double from, decibels, octaves; } const a { 0.40 - 0.15 * upper, 9.0 * lower + 6.0 * upper, 3.0 * lower + 1.5 * upper };

        // From 30% slower on it is all there. In dB it falls in a nearly straight line, and the low-pass in octaves from 16 kHz.
        const double share = std::clamp ((slower - 1.0) / 0.3, 0.0, 1.0);
        const double fallen = tails > 0.0f && way > a.from ? share * std::pow ((std::min (way, 1.0) - a.from) / (1.0 - a.from), 1.2) : 0.0;
        if (fallen <= 0.0 && isOpen())
            return;

        // A tempo change takes a few milliseconds to be heard.
        const float each = 1.0f / (float) n, most = (float) (moved / 4.0);
        const float opens = fallen > 0.0 ? (float) (1.0 - std::exp (-6.2832 * 16000.0 * std::exp2 (-a.octaves * fallen) / sampleRate)) : 1.0f;
        const float toLevel = level + std::clamp ((float) std::pow (10.0, -0.05 * a.decibels * fallen) - level, -most, most);
        const float toPass = pass + std::clamp (opens - pass, -most, most);
        const float levelStep = (toLevel - level) * each, passStep = (toPass - pass) * each;
        for (int i = 0; i < n; ++i, level += levelStep, pass += passStep)
            next (left[i], right[i]);
        level = toLevel > 0.99999f ? 1.0f : toLevel;
        pass = toPass > 0.99999f ? 1.0f : toPass;
    }

    /** The old sound under the start of a hit stays where it has fallen to. */
    void hold (float* left, float* right, int n) noexcept
    {
        if (! isOpen())
            for (int i = 0; i < n; ++i)
                next (left[i], right[i]);
    }

private:
    void next (float& left, float& right) noexcept
    {
        if (pass >= 1.0f)
        {
            low[0] = low[1] = left;
            low[2] = low[3] = right;
        }
        low[0] += pass * (left - low[0]);
        low[1] += pass * (low[0] - low[1]);
        low[2] += pass * (right - low[2]);
        low[3] += pass * (low[2] - low[3]);
        left = low[1] * level;
        right = low[3] * level;
    }

    float level = 1.0f, pass = 1.0f;    // pass: the low-pass, 1 = not there
    float low[4] = {};                  // its two poles, for each side
};

} // namespace julienne
