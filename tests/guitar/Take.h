/*
  ==============================================================================
    Julienne - Take.h

    A recording of a guitar together with the truth about it, and ways to make
    it harder: looser playing, or another place where it starts.
  ==============================================================================
*/
#pragma once

#include "../../engine/SliceVoice.h"

#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>

namespace julienne::tests
{

struct TrueStrum
{
    double seconds = 0.0;       // where it really begins
    double beat = 0.0;          // where it was meant to be, in beats from Take::beats[0]
};

struct Take
{
    std::string name;
    AudioData audio;
    std::vector<double> beats;          // seconds
    int beatsInBar = 4, firstBar = 0;   // 6/8 has two beats in a bar; firstBar is the first beat that begins one
    std::vector<TrueStrum> strums;

    double seconds() const noexcept { return audio.frames / audio.sampleRate; }
    double beatLength() const noexcept { return (beats.back() - beats.front()) / (double) (beats.size() - 1); }

    /** The moment of a place in the music, also between the beats and outside of them. */
    double timeOf (double beat) const noexcept
    {
        const int i = std::clamp ((int) std::floor (beat), 0, (int) beats.size() - 2);
        return beats[(size_t) i] + (beat - i) * (beats[(size_t) i + 1] - beats[(size_t) i]);
    }
};

/** Numbers around 0 with a spread of 1. std::normal_distribution is a different one in every standard library; this is
    the one of GCC's, so that a take is loosened in the same way everywhere. */
class Gauss
{
public:
    explicit Gauss (unsigned seed) : generator (seed) {}

    double operator()()
    {
        if (kept)
        {
            kept = false;
            return other;
        }
        double x, y, square;
        do
        {
            x = 2.0 * uniform() - 1.0;
            y = 2.0 * uniform() - 1.0;
            square = x * x + y * y;
        }
        while (square > 1.0 || square == 0.0);
        const double scale = std::sqrt (-2.0 * std::log (square) / square);
        other = x * scale;
        kept = true;
        return y * scale;
    }

    double uniform()
    {
        const double low = (double) generator(), high = (double) generator();
        return (low + high * 4294967296.0) / 18446744073709551616.0;
    }

private:
    std::mt19937 generator;
    double other = 0.0;
    bool kept = false;
};

/** Which moment of one recording belongs to which moment of another. */
struct TimeMap
{
    std::vector<double> from, to;

    double at (double x) const noexcept
    {
        const size_t i = std::clamp<size_t> ((size_t) (std::upper_bound (from.begin(), from.end(), x) - from.begin()), 1, from.size() - 1);
        return to[i - 1] + (x - from[i - 1]) * (to[i] - to[i - 1]) / (from[i] - from[i - 1]);
    }
};

/** Moves every place to its new one. The first 50 ms after each keep their length, so that attacks stay as they are. */
inline TimeMap moveStrums (const std::vector<double>& from, const std::vector<double>& to)
{
    TimeMap out;
    for (size_t i = 0; i < from.size(); ++i)
    {
        out.from.push_back (from[i]);
        out.to.push_back (to[i]);
        if (i == 0 || i + 1 == from.size())
            continue;
        const double attack = std::min ({ 0.05, 0.45 * (from[i + 1] - from[i]), 0.45 * (to[i + 1] - to[i]) });
        if (attack > 0.004)
        {
            out.from.push_back (from[i] + attack);
            out.to.push_back (to[i] + attack);
        }
    }
    return out;
}

/** The take as if played less evenly: every strum off by a random amount (jitter, in seconds), and the tempo slowly
    swinging up and down (drift 0.03 = 3%). Julienne's own stretcher moves the sound. */
inline Take loosen (Take take, double jitter, double drift, unsigned seed)
{
    constexpr double swing = 12.0 / 6.2832;         // the tempo needs 12 s to go up, down and back
    Gauss gauss (seed);
    const double phase = gauss(), length = take.seconds(), rate = take.audio.sampleRate;
    auto drifted = [&] (double t) { return t + drift * swing * (std::sin (t / swing + phase) - std::sin (phase)); };

    std::vector<double> from { 0.0 }, to { 0.0 };
    for (const TrueStrum& s : take.strums)
    {
        const double moved = drifted (s.seconds) + std::clamp (gauss(), -2.2, 2.2) * jitter;
        if (s.seconds < from.back() + 0.03)
            continue;
        from.push_back (s.seconds);
        to.push_back (std::max (moved, to.back() + 0.03));
    }
    from.push_back (length);
    to.push_back (std::max (drifted (length), to.back() + 0.05));
    const TimeMap map = moveStrums (from, to);

    const Sample sample (std::move (take.audio));
    SliceVoice voice;
    TonalWorkspace workspace;
    voice.prepare (rate);
    voice.start (sample, 0, sample.audio.frames, false);
    std::vector<float> left, right;
    for (size_t i = 1; i < map.from.size(); ++i)
    {
        const int start = (int) std::lround (map.to[i - 1] * rate), end = (int) std::lround (map.to[i] * rate);
        if (end <= start)
            continue;
        left.resize ((size_t) end);
        right.resize ((size_t) end);
        const double tempo = (map.from[i] - map.from[i - 1]) * rate / (end - start);
        for (int at = start; at < end; at += 64)
            voice.add (left.data() + at, right.data() + at, std::min (64, end - at), tempo, 1.0, workspace);
    }

    take.audio = {};
    take.audio.sampleRate = rate;
    take.audio.frames = (int) left.size();
    take.audio.pcmFloat = std::move (left);
    for (double& b : take.beats)
        b = drifted (b);
    for (TrueStrum& s : take.strums)
        s.seconds = map.at (s.seconds);
    return take;
}

/** The take from a random strum of its first two bars on, after a short silence. Every take of GuitarSet starts on the
    first beat of a bar, exactly at 0 seconds, and a beat finder must not get away with counting on that. */
inline Take startElsewhere (Take take, unsigned seed)
{
    Gauss random (seed);
    std::vector<double> starts;
    for (const TrueStrum& s : take.strums)
        if (s.seconds > take.beats.front() + 0.1 && s.seconds < take.timeOf (2.0 * take.beatsInBar))
            starts.push_back (s.seconds);
    if (starts.empty())
        return take;

    const double rate = take.audio.sampleRate;
    const int cut = std::max (0, (int) ((starts[(size_t) (random.uniform() * (double) starts.size())] - 0.010) * rate));
    const int silence = (int) ((0.1 + 0.5 * random.uniform()) * rate), fade = (int) (0.008 * rate);

    AudioData out;
    out.sampleRate = rate;
    out.frames = silence + take.audio.frames - cut;
    out.pcmFloat.assign ((size_t) out.frames, 0.0f);
    for (int i = silence; i < out.frames; ++i)
        out.pcmFloat[(size_t) i] = take.audio.at (0, cut + i - silence) * std::min (1.0f, (float) (i - silence) / (float) fade);

    const double moved = (silence - cut) / rate, start = silence / rate;
    int gone = 0;
    while (take.beats[(size_t) gone] + moved < start - 0.02)
        ++gone;
    take.beats.erase (take.beats.begin(), take.beats.begin() + gone);
    for (double& b : take.beats)
        b += moved;
    take.firstBar = ((take.firstBar - gone) % take.beatsInBar + take.beatsInBar) % take.beatsInBar;
    std::erase_if (take.strums, [&] (const TrueStrum& s) { return s.seconds + moved < start; });
    for (TrueStrum& s : take.strums)
    {
        s.seconds += moved;
        s.beat -= gone;
    }
    take.audio = std::move (out);
    return take;
}

} // namespace julienne::tests
