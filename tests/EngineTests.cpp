/*
  ==============================================================================
    Julienne - EngineTests.cpp

    What the engine promises, measured. No test framework: run the program and
    read the list. The exit code is the number of broken promises.
  ==============================================================================
*/
#include "Check.h"
#include "Midi.h"
#include "TestSounds.h"
#include "../engine/Fft.h"
#include "../engine/SliceVoice.h"
#include "../tools/Wav.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <numeric>

using namespace julienne;
using namespace julienne::tests;

namespace
{

double decibels (double power) { return 10.0 * std::log10 (power + 1.0e-30); }

/** Also true for the engine's own compiler flags, where a comparison would do. */
bool isFinite (float x)
{
    uint32_t bits;
    std::memcpy (&bits, &x, sizeof bits);
    return (bits & 0x7f800000u) != 0x7f800000u;
}

//==============================================================================
/** What a host records from one voice, and where the song was meanwhile. */
struct Take
{
    std::vector<float> left, right;
    std::vector<double> song;           // position in the loop at every block start, in source samples, never wrapping
    int block = 128;

    /** The output sample at which the song passes a position. Negative if it never does. */
    double when (double position) const
    {
        for (size_t b = 0; b + 1 < song.size(); ++b)
            if (position >= song[b] - 1.0e-9 && position < song[b + 1] - 1.0e-9)
                return ((double) b + (position - song[b]) / (song[b + 1] - song[b])) * block;
        return -1.0;
    }
};

using Tempo = std::function<double (double seconds)>;       // song tempo / loop tempo

Take play (const Sample& sample, double seconds, double outputRate, const Tempo& tempo, double pitch = 1.0, int block = 128, float punch = 1.0f, float tails = Tails::soft)
{
    Take take;
    take.block = block;
    const int blocks = (int) (seconds * outputRate / block);
    take.left.resize ((size_t) (blocks * block));
    take.right.resize (take.left.size());

    SliceVoice voice;
    TonalWorkspace space;
    voice.prepare (outputRate);
    voice.setPunch (punch);
    voice.setTails (tails);
    voice.start (sample, 0, sample.audio.frames, true);

    double song = 0.0;
    for (int b = 0; b < blocks; ++b)
    {
        const double t = tempo (b * block / outputRate);
        take.song.push_back (song);
        voice.add (take.left.data() + b * block, take.right.data() + b * block, block, t, pitch, space);
        song += block * t * sample.audio.sampleRate / outputRate;
    }
    take.song.push_back (song);
    return take;
}

Tempo constant (double t) { return [t] (double) { return t; }; }

//==============================================================================
/** Compares an attack in the output with the recording, played from exactly the right moment.
    Compares slopes, so that the tail of an older bass note underneath doesn't matter. */
struct Match { int late; double likeness; };

Match compareAttack (const Take& take, double when, const AudioData& audio, int hit, double step)
{
    const Kernel& kernel = Kernel::forSpeed (step);
    const int length = (int) (0.006 * audio.sampleRate / step), reach = (int) (0.003 * audio.sampleRate / step);
    const int start = (int) std::ceil (when);
    if (start - reach < 1 || start + length + reach >= (int) take.left.size())
        return { 0, 1.0 };

    std::vector<double> recorded;
    for (int i = -1; i < length; ++i)
    {
        const double at = hit + (start + i - when) * step;
        const int whole = (int) std::floor (at);
        const float* taps = kernel.at (at - whole);
        double y = 0.0;
        for (int k = 0; k < Kernel::points; ++k)
            for (int c = 0; c < 2; ++c)
                y += taps[k] * audio.at (c, whole - Kernel::before + k);
        recorded.push_back (y);
    }

    Match best { 0, -1.0 };
    for (int lag = -reach; lag <= reach; ++lag)
    {
        double both = 0.0, a = 1.0e-20, b = 1.0e-20;
        for (int i = 0; i < length; ++i)
        {
            const size_t n = (size_t) (start + lag + i);
            const double x = recorded[(size_t) i + 1] - recorded[(size_t) i];
            const double y = take.left[n] + take.right[n] - take.left[n - 1] - take.right[n - 1];
            both += x * y;
            a += x * x;
            b += y * y;
        }
        const double likeness = both / std::sqrt (a * b);
        if (likeness > best.likeness)
            best = { lag, likeness };
    }
    return best;
}

/** Share of the energy that is not on the given tones, in dB. */
double offTones (const std::vector<float>& x, size_t from, double rate, const std::vector<double>& tones, double pitch)
{
    constexpr int size = 65536;
    std::vector<float> re (size), im (size), scratch (2 * size);
    for (int i = 0; i < size; ++i)
    {
        const double w = 2.0 * pi * i / size;
        re[(size_t) i] = x[from + (size_t) i] * (float) (0.35875 - 0.48829 * std::cos (w) + 0.14128 * std::cos (2.0 * w) - 0.01168 * std::cos (3.0 * w));
    }
    Fft (size).forward (re.data(), im.data(), scratch.data());

    double all = 0.0, off = 0.0;
    for (int k = 1; k < size / 2; ++k)
    {
        const double power = (double) re[(size_t) k] * re[(size_t) k] + (double) im[(size_t) k] * im[(size_t) k];
        bool tone = false;
        for (double hz : tones)
            tone = tone || std::abs (k * rate / size - hz * pitch) < 6.0;
        all += power;
        off += tone ? 0.0 : power;
    }
    return decibels (off / all);
}

/** Loudest moment above 6 kHz, relative to the mean level: a click in a sound that has nothing up there. */
double loudestClick (const std::vector<float>& x, size_t from, size_t to, double rate)
{
    constexpr int size = 256;
    Fft fft (size);
    std::vector<float> re (size), im (size), scratch (2 * size);
    double mean = 0.0, worst = 0.0;
    int count = 0;

    for (size_t at = from; at + size <= to; at += size / 4, ++count)
    {
        for (int i = 0; i < size; ++i)
        {
            const double w = 2.0 * pi * i / size;
            re[(size_t) i] = x[at + (size_t) i] * (float) (0.35875 - 0.48829 * std::cos (w) + 0.14128 * std::cos (2.0 * w) - 0.01168 * std::cos (3.0 * w));
            im[(size_t) i] = 0.0f;
        }
        fft.forward (re.data(), im.data(), scratch.data());
        double all = 0.0, high = 0.0;
        for (int k = 1; k < size / 2; ++k)
        {
            const double power = (double) re[(size_t) k] * re[(size_t) k] + (double) im[(size_t) k] * im[(size_t) k];
            all += power;
            if (k * rate / size > 6000.0)
                high += power;
        }
        mean += all;
        worst = std::max (worst, high);
    }
    return decibels (worst / (mean / count));
}

/** How much the loudness of steady noise wobbles, in dB, and how much of it is heard again within 80 ms. */
struct Grain { double wobble, repeat; };

Grain measureGrain (const std::vector<float>& x, size_t from, size_t to, double rate)
{
    const int cell = (int) (0.010 * rate);
    double sum = 0.0, squares = 0.0;
    int cells = 0;
    for (size_t at = from; at + (size_t) cell <= to; at += (size_t) cell, ++cells)
    {
        double power = 0.0;
        for (int i = 0; i < cell; ++i)
            power += (double) x[at + (size_t) i] * x[at + (size_t) i];
        const double level = decibels (power / cell);
        sum += level;
        squares += level * level;
    }
    const double mean = sum / cells;

    const int length = (int) (0.025 * rate), first = (int) (0.004 * rate), last = (int) (0.080 * rate);
    double repeat = 0.0;
    int windows = 0;
    for (size_t at = from + (size_t) last; at + (size_t) length <= to; at += (size_t) (2 * length), ++windows)
    {
        double most = 0.0;
        for (int lag = first; lag < last; ++lag)
        {
            float both = 0.0f, a = 1.0e-20f, b = 1.0e-20f;
            for (int i = 0; i < length; i += 2)
            {
                const float now = x[at + (size_t) i], then = x[at + (size_t) (i - lag)];
                both += now * then;
                a += now * now;
                b += then * then;
            }
            most = std::max (most, (double) std::abs (both) / std::sqrt ((double) a * b));
        }
        repeat += most;
    }
    return { std::sqrt (std::max (0.0, squares / cells - mean * mean)), repeat / windows };
}

//==============================================================================
void testHits()
{
    std::puts ("Finding the hits");

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const std::vector<Part> parts = beat();
        const std::vector<Hit> hits = findHits (mix (parts, 4.0, rate, 2, true));

        int found = 0, extra = 0;
        double worst = 0.0;
        for (const Part& p : parts)
            for (const Hit& h : hits)
                if (std::abs (h.position - positionOf (p, rate)) < 0.005 * rate)
                {
                    ++found;
                    worst = std::max (worst, std::abs (h.position - positionOf (p, rate)) * 1000.0 / rate);
                    break;
                }
        for (const Hit& h : hits)
        {
            bool real = false;
            for (const Part& p : parts)
                real = real || std::abs (h.position - positionOf (p, rate)) < 0.005 * rate;
            extra += h.strength >= 0.08f && ! real;
        }
        check (found == (int) parts.size() && extra == 0 && worst < 1.0,
               "%.1f kHz: %d of %d hits, %d false ones, none more than %.2f ms off", rate / 1000.0, found, (int) parts.size(), extra, worst);
    }

    const std::vector<Hit> hits = findHits (mix (beat(), 4.0, 44100.0, 2, true));
    const size_t few = pickSlices (hits, 0.0f).size(), some = pickSlices (hits, 0.5f).size(), many = pickSlices (hits, 1.0f).size();
    check (few <= some && some <= many && few < many, "Sensitivity 0, 50, 100%%: %d, %d, %d slices", (int) few, (int) some, (int) many);
}

/** The three layers added up again, against the recording. */
double splitError (const Sample& s)
{
    const Layers& l = s.layers;
    double wrong = 0.0, all = 1.0e-20;
    size_t anchor = 0;

    for (int i = 0; i < s.audio.frames; ++i)
    {
        while (anchor + 1 < l.anchors.size() && i >= l.anchors[anchor + 1].position)
            ++anchor;

        for (int c = 0; c < s.audio.channels; ++c)
        {
            auto read = [&] (const TonalLayer& t)
            {
                float left[Kernel::points], right[Kernel::points], y = 0.0f;
                t.copy (t.segments[(size_t) t.segmentAt (i)], i / t.step - Kernel::before, Kernel::points, left, right);
                const float* taps = t.kernel->at ((double) (i % t.step) / t.step);
                for (int k = 0; k < Kernel::points; ++k)
                    y += taps[k] * (c == 0 ? left[k] : right[k]);
                return y;
            };
            const double noise = l.noise.flat[(size_t) (i * s.audio.channels + c)] * l.noise.levelAt ((int) anchor, i - l.anchors[anchor].position);
            const double x = s.audio.at (c, i), e = read (l.bass) + read (l.body) + noise - x;
            wrong += e * e;
            all += x * x;
        }
    }
    return decibels (wrong / all);
}

void testAsRecorded()
{
    std::puts ("At the loop's own tempo");

    const Sample sample (mix (beat(), 4.0, 44100.0, 2, true));
    const double error = splitError (sample);
    check (error < -85.0, "bass, body and noise add up to the recording: %.0f dB of error", error);

    for (int block : { 1, 47, 512 })
    {
        const Take take = play (sample, 9.0, 44100.0, constant (1.0), 1.0, block);
        size_t different = 0;
        for (size_t i = 0; i < take.left.size(); ++i)
            different += take.left[i] != sample.audio.at (0, (int) i % sample.audio.frames) || take.right[i] != sample.audio.at (1, (int) i % sample.audio.frames);
        check (different == 0, "blocks of %d: two rounds of the loop come out bit for bit, no delay (%d samples differ)", block, (int) different);
    }

    // Repitch: tempo and pitch move together, like a record player.
    const Take take = play (sample, 3.0, 44100.0, constant (1.25), 1.25);
    const Kernel& kernel = Kernel::forSpeed (1.25);
    double wrong = 0.0, all = 0.0;
    for (size_t i = 0; i < take.left.size(); ++i)
    {
        const double at = i * 1.25;
        double y = 0.0;
        for (int k = 0; k < Kernel::points; ++k)
            y += kernel.at (at - std::floor (at))[k] * sample.audio.at (0, (int) at - Kernel::before + k);
        wrong += (y - take.left[i]) * (y - take.left[i]);
        all += y * y;
    }
    check (decibels (wrong / all) < -80.0, "Repitch at 1.25x is the recording at another speed: %.0f dB of error", decibels (wrong / all));

    // Drums that follow each other closely, a quarter slower: not only the attack is the recording, but most of every hit.
    std::vector<Part> parts;
    for (int i = 0; i < 32; ++i)
        parts.push_back ({ i * 0.117, "KSgKSKgS"[i % 8] });
    const Sample close (mix (parts, 32 * 0.117, 44100.0, 2, true));
    const Take slower = play (close, 4.5, 44100.0, constant (0.77), 1.0, 128, 0.0f);       // whatever Punch makes of them
    std::vector<double> likeness;
    for (const Anchor& a : close.layers.anchors)
        if (const double when = slower.when (a.position); a.bass && a.body && when > 0.0 && when < 4.3 * 44100.0)
        {
            const int from = (int) (0.020 * 44100.0), to = (int) (0.055 * 44100.0);
            double best = 0.0;
            for (int lag = -20; lag <= 20; ++lag)
            {
                double both = 0.0, x = 1.0e-20, y = 1.0e-20;
                for (int i = from; i < to; ++i)
                {
                    const double was = close.audio.at (0, a.position + i), is = slower.left[(size_t) ((int) std::lround (when) + lag + i)];
                    both += was * is;
                    x += was * was;
                    y += is * is;
                }
                best = std::max (best, both / std::sqrt (x * y));
            }
            likeness.push_back (best);
        }
    std::sort (likeness.begin(), likeness.end());
    const double usual = likeness.empty() ? 0.0 : likeness[likeness.size() / 4];
    check (likeness.size() >= 12 && usual > 0.98, "close drums at 0.77x are the recording for 55 ms: three in four of %d match better than %.3f", (int) likeness.size(), usual);
}

//==============================================================================
void testOnTime()
{
    std::puts ("On time");

    const std::vector<Part> parts = beat();
    const Sample sample (mix (parts, 4.0, 44100.0, 2, true));

    // The sound may start a few samples after the hit that was found; that bit is never stretched.
    auto trueStart = [&] (const Anchor& h)
    {
        for (const Part& p : parts)
            if (std::abs (positionOf (p, 44100.0) - h.position) < 200)
                return positionOf (p, 44100.0);
        return h.position;
    };

    std::mt19937 dice (5);
    std::uniform_real_distribution<double> any (0.5, 2.0);
    std::vector<double> jumps (200);
    for (double& j : jumps)
        j = any (dice);

    // A jump in the last 64 samples before a hit finds that hit already under way.
    struct Case { const char* name; Tempo tempo; double pitch, outputRate, limit = 0.3; };
    const Case cases[] = {
        { "half the tempo",                   constant (0.5),  1.0, 44100.0 },
        { "0.7x",                             constant (0.7),  1.0, 44100.0 },
        { "1.4x",                             constant (1.4),  1.0, 44100.0 },
        { "double the tempo",                 constant (2.0),  1.0, 44100.0 },
        { "slowing down 1x to 0.5x in 12 s",  [] (double t) { return 1.0 - std::min (0.5, t / 24.0); }, 1.0, 44100.0 },
        { "speeding up 0.5x to 2x in 12 s",   [] (double t) { return 0.5 + std::min (1.5, t / 8.0); },  1.0, 44100.0 },
        { "a new random tempo every 0.3 s",   [&jumps] (double t) { return jumps[(size_t) (t / 0.3) % jumps.size()]; }, 1.0, 44100.0, 1.5 },
        { "0.6x, 12 semitones up",            constant (0.6),  2.0, 44100.0 },
        { "1.3x, 12 semitones down",          constant (1.3),  0.5, 44100.0 },
        { "0.6x into a 48 kHz project",       constant (0.6),  1.0, 48000.0 },
    };

    for (const Case& c : cases)
    {
        const double step = c.pitch * 44100.0 / c.outputRate;
        const Take take = play (sample, 12.0, c.outputRate, c.tempo, c.pitch);
        int hits = 0;
        double likeness = 0.0, least = 1.0, offBeat = 0.0;

        for (int round = 0; round < 8; ++round)
            for (const Anchor& h : sample.layers.anchors)
            {
                if (h.beat != h.position)
                    continue;                   // belongs to a stronger hit right beside it
                const double before = (double) round * sample.audio.frames, when = take.when (h.position + before);
                if (when < 200.0 || when > (double) take.left.size() - 1000.0)
                    continue;
                const Match m = compareAttack (take, when, sample.audio, h.position, step);
                const double sounds = when + m.late + (trueStart (h) - h.position) / step;
                ++hits;
                likeness += m.likeness;
                least = std::min (least, m.likeness);
                offBeat = std::max (offBeat, std::abs (sounds - take.when (trueStart (h) + before)) * 1000.0 / c.outputRate);
            }
        check (hits >= 20 && offBeat < c.limit && likeness / hits > 0.95 && least > 0.7,
               "%-33s %3d hits, none more than %.2f ms off the beat; attacks match %.3f (worst %.2f)", c.name, hits, offBeat, likeness / hits, least);
    }

    // Ten minutes at an odd tempo: errors must not add up.
    SliceVoice voice;
    TonalWorkspace space;
    voice.prepare (44100.0);
    voice.start (sample, 0, sample.audio.frames, true);
    std::vector<float> l (512), r (512);
    double song = 0.0;
    for (int b = 0; b < (int) (600 * 44100.0 / 512); ++b)
    {
        voice.add (l.data(), r.data(), 512, 0.773, 1.0, space);
        song += 512 * 0.773;
    }
    const double drift = std::abs (std::remainder (song - voice.position(), (double) sample.audio.frames));
    check (drift < 0.001, "after ten minutes at 0.773x the voice is %.6f samples off", drift);
}

//==============================================================================
void testSmooth()
{
    std::puts ("Smooth when slowed down");

    const Sample chord (mix ({ { 0.0, 'C' } }, 6.0, 44100.0, 1, false));
    for (double tempo : { 0.7, 0.5, 0.33 })
    {
        const Take take = play (chord, 5.0, 44100.0, constant (tempo));
        double off = 0.0;
        for (size_t from : { 30000, 90000, 150000 })
            off += offTones (take.left, from, 44100.0, chordTones(), 1.0) / 3.0;
        check (off < -32.0, "a chord at %.2fx: everything that is not the chord is at %.1f dB", tempo, off);
    }
    for (double semitones : { -12.0, -5.0, 7.0, 12.0 })
    {
        const double pitch = std::exp2 (semitones / 12.0);
        const Take take = play (chord, 5.0, 44100.0, constant (1.0), pitch);
        const double off = offTones (take.left, 60000, 44100.0, chordTones(), pitch);
        check (off < -32.0, "a chord %+.0f semitones at its own tempo: in tune, the rest is at %.1f dB", semitones, off);
    }

    const Sample noise (steadyNoise (6.0, 44100.0));
    const Grain before = measureGrain (noise.audio.pcmFloat, 10000, 200000, 44100.0);
    for (double tempo : { 0.7, 0.5, 0.33 })
    {
        const Take take = play (noise, 5.0, 44100.0, constant (tempo));
        const Grain after = measureGrain (take.left, 10000, 200000, 44100.0);
        check (after.wobble < before.wobble * 1.25 && after.repeat < before.repeat + 0.10,
               "noise at %.2fx: loudness wobbles %.2f dB (recording %.2f), repeats itself %.2f (recording %.2f)", tempo, after.wobble, before.wobble, after.repeat, before.repeat);
    }

    // With Punch at 0 a drum tail has to fade like the recording, only slower, and without holes:
    // compared every 10 ms at the matching spot.
    const Sample open (mix ({ { 0.0, 'K' }, { 0.5, 'S' }, { 1.0, 'o' } }, 2.0, 44100.0, 1, false));
    const Take take = play (open, 3.9, 44100.0, constant (0.5), 1.0, 128, 0.0f);
    auto level = [] (auto at, int from)
    {
        double power = 0.0;
        for (int i = from - 440; i < from + 440; ++i)
            power += (double) at (i) * at (i);
        return decibels (power / 880.0);
    };
    double deepest = 0.0, highest = 0.0;
    for (const double hit : { 0.0, 0.5, 1.0 })
        for (double t = 0.05; t < (hit < 1.0 ? 0.45 : 0.9); t += 0.005)
        {
            const double was = level ([&] (int i) { return open.audio.at (0, i); }, (int) ((hit + t) * 44100.0));
            const double is  = level ([&] (int i) { return take.left[(size_t) i]; }, (int) ((hit + t) * 88200.0));
            if (was < -60.0)
                continue;
            deepest = std::min (deepest, is - was);
            highest = std::max (highest, is - was);
        }
    check (deepest > -5.0 && highest < 5.0, "drum tails at 0.5x follow the recording's loudness: %.1f to %+.1f dB", deepest, highest);
}

void testClicks()
{
    std::puts ("Clean");

    const Sample chord (mix ({ { 0.0, 'C' } }, 6.0, 44100.0, 1, false));
    std::mt19937 dice (3);
    std::uniform_real_distribution<double> any (0.5, 2.0);
    std::vector<double> jumps (400);
    for (double& j : jumps)
        j = any (dice);

    const Take still = play (chord, 3.0, 44100.0, constant (1.0));
    const Take shaken = play (chord, 3.0, 44100.0, [&] (double t) { return jumps[(size_t) (t * 20.0)]; });
    const Take bent = play (chord, 3.0, 44100.0, [] (double t) { return 1.0 + 0.5 * std::sin (t * 9.0); });
    const double before = loudestClick (still.left, 4000, still.left.size(), 44100.0);
    const double shake = loudestClick (shaken.left, 4000, shaken.left.size(), 44100.0), bend = loudestClick (bent.left, 4000, bent.left.size(), 44100.0);
    check (shake < -55.0 && bend < -55.0, "no clicks while the tempo jumps 20 times a second (%.0f dB) or swings (%.0f dB; recording %.0f)", shake, bend, before);

    // A take on a guitar has hits where hardly anything begins. The layers and their loudness jump there, and none of
    // that may be heard: it may not get sharper around such a hit than the recording is.
    std::vector<Part> strums;
    std::vector<Hit> soft;
    for (int i = 0; i < 6; ++i)
    {
        strums.push_back ({ i * 1.0, 'q', 1.0f, i % 2 * 5.0, 1.0 });
        soft.push_back ({ (int) (i * 44100.0), 1.0f });
        for (int k = 1; k < 8; ++k)
        {
            strums.push_back ({ i + k * 0.12, 'v', 0.05f, k * 2.0 });
            soft.push_back ({ (int) ((i + k * 0.12) * 44100.0), 0.1f });
        }
    }
    const Sample guitar (mix (strums, 6.0, 44100.0, 1, false, true), soft);
    for (double tempo : { 0.77, 0.95, 1.25 })
        for (double pitch : { 1.0, 1.1225 })
        {
            const Take take = play (guitar, 5.8 / tempo, 44100.0, constant (tempo), pitch);
            auto sharpest = [] (auto at, int from, int to)
            {
                double most = 0.0;
                for (int i = from; i < to; ++i)
                    most = std::max (most, std::abs ((double) at (i) - 3.0 * at (i - 1) + 3.0 * at (i - 2) - at (i - 3)));
                return most;
            };
            double worst = 0.0;
            for (const Hit& h : soft)
            {
                const int when = (int) take.when (h.position);
                if (h.strength == 1.0f || when < 1000)
                    continue;
                const double was = sharpest ([&] (int i) { return guitar.audio.at (0, i); }, h.position - 500, h.position + 500);
                worst = std::max (worst, sharpest ([&] (int i) { return take.left[(size_t) i]; }, when - 20, when + 20) / was);
            }
            check (worst < 2.0, "no clicks at hits where hardly anything begins, at %.2fx and %.2f times the pitch: %.1f times as sharp as recorded", tempo, pitch, worst);
        }

    // Nothing of the next hit may be heard before it. Every hit here comes out of silence.
    std::vector<Part> dry;
    for (int i = 0; i < 8; ++i)
        dry.push_back ({ i * 0.75, i % 2 == 0 ? 'K' : 't' });
    const Sample beats (mix (dry, 6.0, 44100.0, 1, false));
    for (double tempo : { 0.5, 1.6 })
    {
        const Take take = play (beats, 9.0, 44100.0, constant (tempo));
        double worst = -200.0;
        for (const Hit& h : beats.hits)
        {
            const int when = (int) take.when (h.position);
            if (when < 2000 || when + 2000 > (int) take.left.size())
                continue;
            double early = 0.0, hit = 0.0;
            for (int i = Kernel::points; i < 900; ++i)      // reading between the samples rings for half a kernel
                early = std::max (early, (double) std::abs (take.left[(size_t) (when - i)]));
            for (int i = 0; i < 900; ++i)
                hit = std::max (hit, (double) std::abs (take.left[(size_t) (when + i)]));
            worst = std::max (worst, 2.0 * decibels (early / hit));
        }
        check (worst < -40.0, "no echo before the hits at %.1fx: the last 20 ms stay below %.0f dB", tempo, worst);
    }
}

//==============================================================================
/** Loudness every millisecond, in dB. */
std::vector<double> loudness (const std::vector<float>& x, double rate, double seconds)
{
    const int half = (int) (0.5 * seconds * rate);
    std::vector<double> sum { 0.0 }, out;
    for (float v : x)
        sum.push_back (sum.back() + (double) v * v);
    for (double at = 0.0; at < (double) x.size(); at += 0.001 * rate)
    {
        const size_t a = (size_t) std::max (0.0, at - half), b = std::min (x.size(), (size_t) (at + half) + 1);
        out.push_back (decibels ((sum[b] - sum[a]) / (double) (b - a)));
    }
    return out;
}

/** Milliseconds from the loudest moment after `from` until a sound is `drop` dB softer. */
double fadeTime (const std::vector<double>& level, double from, double drop)
{
    const auto begin = level.begin() + (int) (from * 1000.0), peak = std::max_element (begin, std::min (begin + 60, level.end()));
    return (double) (std::find_if (peak, level.end(), [&] (double l) { return l < *peak - drop; }) - peak);
}

/** Milliseconds until the pitch of a kick has come down to `hz`, from one wave to the next. */
double dropTime (const std::vector<float>& x, double rate, double from, double hz)
{
    std::vector<float> smooth;                  // the click has no pitch
    const int n = (int) (0.0015 * rate), start = (int) (from * rate);
    for (int i = start; i < std::min (start + (int) (0.3 * rate), (int) x.size() - n); ++i)
        smooth.push_back (std::accumulate (x.begin() + i, x.begin() + i + n, 0.0f));

    double last = -1.0, lastHz = 0.0, lastAt = 0.0;
    for (size_t i = 1; i < smooth.size(); ++i)
        if (smooth[i - 1] < 0.0f && smooth[i] >= 0.0f)
        {
            const double at = (double) i - smooth[i] / (smooth[i] - smooth[i - 1]);
            if (last >= 0.0)
            {
                const double now = rate / (at - last), middle = 0.5 * (at + last);
                if (now <= hz)
                    return 1000.0 / rate * (lastHz > hz ? lastAt + (middle - lastAt) * (lastHz - hz) / (lastHz - now) : middle);
                lastHz = now;
                lastAt = middle;
            }
            last = at;
        }
    return -1.0;
}

void testShortSounds()
{
    std::puts ("Short sounds stay short");

    // Two bars of each, a sound on every half note.
    struct Case { const char* name; char kind; double window, first, second; Sound sound; double settles = 0.0; };
    const Case cases[] = {
        { "kick",         'K', 0.020, 10.0, 20.0, Sound::kick, 55.0 },
        { "long 808",     'B', 0.022, 6.0,  12.0, Sound::kick, 53.0 },
        { "tom",          'm', 0.015, 10.0, 20.0, Sound::kick },
        { "snare",        'S', 0.010, 10.0, 20.0, Sound::drum },
        { "closed hat",   'h', 0.010, 10.0, 20.0, Sound::drum },
        { "synth pluck",  'p', 0.015, 10.0, 20.0, Sound::pluck },
        { "plucked string", 'q', 0.020, 6.0, 10.0, Sound::pluck },
    };

    for (const Case& c : cases)
    {
        std::vector<Part> parts;
        const double steps[] = { 0.0, 5.0, 3.0, 7.0, 0.0, 8.0, 5.0, 10.0 };
        for (int i = 0; i < 8; ++i)
            parts.push_back ({ i * 0.5, c.kind, 1.0f, steps[i] });
        const Sample sample (mix (parts, 4.0, 44100.0, 1, false));

        int named = 0;
        for (const Part& p : parts)
            for (const Anchor& a : sample.layers.anchors)
                named += std::abs (a.position - positionOf (p, 44100.0)) < 220 && a.sound == c.sound;

        const std::vector<float> recorded = play (sample, 4.0, 44100.0, constant (1.0)).left;
        const std::vector<double> was = loudness (recorded, 44100.0, c.window);
        for (double tempo : { 0.5, 0.7, 1.4 })
        {
            const std::vector<float> stretched = play (sample, 4.0 / tempo, 44100.0, constant (tempo)).left;
            const std::vector<double> is = loudness (stretched, 44100.0, c.window);
            double first = 0.0, second = 0.0, drop = 0.0, firstWas = 0.0, secondWas = 0.0, dropWas = 0.0, worst = 0.0;
            for (const Part& p : parts)
            {
                const double a = fadeTime (was, p.seconds, c.first), b = fadeTime (was, p.seconds, c.second);
                const double x = fadeTime (is, p.seconds / tempo, c.first), y = fadeTime (is, p.seconds / tempo, c.second);
                firstWas += a / 8.0;  first += x / 8.0;  secondWas += b / 8.0;  second += y / 8.0;
                worst = std::max (worst, (std::abs (x - a) - 2.0) / a);
                if (tempo < 1.0)                    // in a faster song the end has to go
                    worst = std::max (worst, (std::abs (y - b) - 2.0) / b);
                if (c.settles > 0.0)
                {
                    const double d = dropTime (recorded, 44100.0, p.seconds, c.settles), e = dropTime (stretched, 44100.0, p.seconds / tempo, c.settles);
                    dropWas += d / 8.0;  drop += e / 8.0;
                    worst = std::max (worst, (std::abs (e - d) - 1.0) / d);
                }
            }
            char pitch[80] = "";
            if (c.settles > 0.0)
                std::snprintf (pitch, sizeof pitch, ", pitch down in %.0f ms (%.0f)", drop, dropWas);
            check (named == 8 && worst < 0.10, "%-14s at %.1fx: found %d of 8; -%.0f dB after %.0f ms (recorded %.0f), -%.0f dB after %.0f (%.0f)%s; worst %.0f%% off",
                   c.name, tempo, named, c.first, first, firstWas, c.second, second, secondWas, pitch, 100.0 * std::max (0.0, worst));
        }
    }

    // A row of 808s, each cut off by the next one: the level never moves, but every one of them hits.
    std::vector<Part> row;
    for (int i = 0; i < 16; ++i)
        row.push_back ({ i * 0.25, 'L', 1.0f, 0.0, 0.25 });
    const Sample chain (mix (row, 4.0, 44100.0, 1, false));
    const std::vector<float> chained = play (chain, 4.0, 44100.0, constant (1.0)).left;
    for (double tempo : { 0.5, 0.7 })
    {
        const std::vector<float> stretched = play (chain, 4.0 / tempo, 44100.0, constant (tempo)).left;
        double dropWas = 0.0, drop = 0.0, furthest = 0.0;
        for (const Part& p : row)
        {
            const double d = dropTime (chained, 44100.0, p.seconds, 60.0), e = dropTime (stretched, 44100.0, p.seconds / tempo, 60.0);
            dropWas += d / 16.0;  drop += e / 16.0;
            furthest = std::max (furthest, (std::abs (e - d) - 1.0) / d);
        }
        check (furthest < 0.10, "808s that cut each other off at %.1fx: pitch down in %.0f ms (%.0f); worst %.0f%% off", tempo, drop, dropWas, 100.0 * std::max (0.0, furthest));
    }

    // The same sounds while the song slows down, at other pitches, and as single chops.
    std::vector<Part> parts;
    for (int i = 0; i < 8; ++i)
        parts.push_back ({ i * 0.5, i % 2 == 0 ? 'K' : 'p', 1.0f, i % 4 == 1 ? 0.0 : 5.0 });
    const Sample both (mix (parts, 4.0, 44100.0, 1, false));
    const std::vector<double> was = loudness (play (both, 4.0, 44100.0, constant (1.0)).left, 44100.0, 0.020);

    struct Way { const char* name; Tempo tempo; double pitch; };
    const Way ways[] = {
        { "while the song slows down from 1x to 0.5x", [] (double t) { return 1.0 - std::min (0.5, t / 10.0); }, 1.0 },
        { "while the tempo swings between 0.5x and 1x", [] (double t) { return 0.75 + 0.25 * std::sin (t * 5.0); }, 1.0 },
        { "at 0.5x, 12 semitones up", constant (0.5), 2.0 },
        { "at 0.5x, 12 semitones down", constant (0.5), 0.5 },
    };
    for (const Way& w : ways)
    {
        const Take take = play (both, 9.0, 44100.0, w.tempo, w.pitch);
        const std::vector<double> is = loudness (take.left, 44100.0, 0.020 / w.pitch);
        double worst = 0.0;
        int sounds = 0;
        for (const Part& p : parts)
        {
            const double when = take.when (p.seconds * 44100.0) / 44100.0, a = fadeTime (was, p.seconds, 15.0);
            if (when < 0.0 || when > 8.5)
                continue;
            worst = std::max (worst, (std::abs (fadeTime (is, when, 15.0) * w.pitch - a) - 2.0) / a);
            ++sounds;
        }
        check (sounds >= 5 && worst < 0.10, "%s: %d kicks and plucks fade as recorded, worst %.0f%% off", w.name, sounds, 100.0 * std::max (0.0, worst));
    }

    double worst = 0.0, longest[3] = {};
    TonalWorkspace space;
    for (int i = 0; i + 1 < 8; ++i)
        for (int amount = 0; amount < 3; ++amount)
        {
            const int from = positionOf (parts[(size_t) i], 44100.0), to = positionOf (parts[(size_t) i + 1], 44100.0);
            SliceVoice voice;
            voice.prepare (44100.0);
            voice.setPunch (0.5f * (float) amount);
            voice.start (both, from, to, false);
            std::vector<float> l (44100), r (44100);
            voice.add (l.data(), r.data(), 44100, 0.5, 1.0, space);
            const double a = fadeTime (was, parts[(size_t) i].seconds, 15.0), b = fadeTime (loudness (l, 44100.0, 0.020), 0.0, 15.0);
            longest[amount] += b / a / 7.0;
            if (amount == 2)
                worst = std::max (worst, (std::abs (b - a) - 2.0) / a);
        }
    check (worst < 0.10, "each chop on its own at 0.5x fades as recorded, worst %.0f%% off", 100.0 * std::max (0.0, worst));
    check (longest[0] > 1.5 && longest[1] > longest[2] + 0.1 && longest[1] < longest[0] - 0.1,
           "Punch 0, 50, 100%%: a fade at 0.5x takes %.2f, %.2f, %.2f times as long as recorded", longest[0], longest[1], longest[2]);
}

/** The power of one tone, in n samples (Goertzel). */
double tonePower (const float* x, int n, double hz)
{
    static std::vector<float> hann;
    if ((int) hann.size() != n)
    {
        hann.clear();
        for (int i = 0; i < n; ++i)
            hann.push_back ((float) (0.5 - 0.5 * std::cos (2.0 * pi * i / n)));
    }
    const double turn = 2.0 * std::cos (2.0 * pi * hz / 44100.0);
    double a = 0.0, b = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double next = hann[(size_t) i] * x[i] + turn * a - b;
        b = a;
        a = next;
    }
    return a * a + b * b - turn * a * b;
}

void testHeldSounds()
{
    std::puts ("Held sounds stay long");

    struct Case { const char* name; std::vector<Part> parts; };
    const Case cases[] = {
        { "chords", { { 0.0, 'C' }, { 2.0, 'C', 0.8f } } },
        { "a voice", { { 0.0, 'v' }, { 1.0, 'v', 1.0f, 4.0 }, { 2.0, 'v', 1.0f, 7.0 }, { 3.0, 'v', 1.0f, 2.0 } } },
        { "open hats", { { 0.0, 'o' }, { 1.0, 'o' }, { 2.0, 'o' }, { 3.0, 'o' } } },
        { "crashes", { { 0.0, 'c' }, { 2.0, 'c' } } },
    };
    for (const Case& c : cases)
    {
        const Sample sample (mix (c.parts, 4.0, 44100.0, 1, false));
        int taken = 0;
        for (const Anchor& a : sample.layers.anchors)
            taken += a.sound != Sound::held && a.sure > 0.5f;
        double different = 0.0, all = 0.0;
        for (double tempo : { 0.5, 0.7 })
        {
            const Take full = play (sample, 6.0, 44100.0, constant (tempo)), none = play (sample, 6.0, 44100.0, constant (tempo), 1.0, 128, 0.0f);
            for (size_t i = 0; i < full.left.size(); ++i)
            {
                different += (full.left[i] - none.left[i]) * (full.left[i] - none.left[i]);
                all += none.left[i] * none.left[i];
            }
        }
        check (taken == 0 && decibels (different / all) < -30.0, "%s: %d of %d taken for a short sound; Punch changes %.0f dB of them", c.name, taken, (int) c.parts.size(), decibels (different / all));
    }

    // Drums over a chord. The chord must not be pulled down with them: the same loop with and without Punch.
    // A single chord would mostly show how its tones happen to meet at every hit, so six of them are averaged.
    struct Mix { const char* name; const char* drums; float level; bool low; };
    const Mix mixes[] = {
        { "a chord under a beat", "K.h.S.h.K.K.S.h.K.h.S.h.KhK.S.h.", 1.0f, false },
        { "a soft low note under kicks", "K.h.K.h.K.h.K.h.K.h.K.h.K.h.K.h.", 0.15f, true },
    };
    constexpr int window = 6615;        // 150 ms
    for (const Mix& m : mixes)
        for (double tempo : { 0.5, 0.7 })
        {
            std::vector<double> power[2];
            for (double semitones : { 0.0, 2.0, 3.0, 5.0, 7.0, 10.0 })
            {
                std::vector<Part> parts { { 0.0, 'C', m.level, semitones } };
                for (int i = 0; m.drums[i] != 0; ++i)
                    if (m.drums[i] != '.')
                        parts.push_back ({ i * 0.125, m.drums[i] });
                const Sample sample (mix (parts, 4.0, 44100.0, 1, false));

                for (int punch : { 0, 1 })
                {
                    const std::vector<float> x = play (sample, 3.9 / tempo, 44100.0, constant (tempo), 1.0, 128, (float) punch).left;
                    power[punch].resize ((x.size() - 4410 - window) / 4410);
                    for (size_t w = 0; w < power[punch].size(); ++w)
                        for (double tone : chordTones())
                            if ((tone < 250.0) == m.low)
                                power[punch][w] += tonePower (x.data() + 4410 + w * 4410, window, tone * std::exp2 (semitones / 12.0));
                }
            }

            double softest = 0.0, sum = 0.0;
            int windows = 0;
            for (size_t w = 0; w < power[0].size(); ++w)
            {
                // A kick covers a low note until it has faded, with or without Punch.
                const double loop = (0.1 + 0.1 * (double) w) * tempo, after = loop - 0.5 * std::floor (loop / 0.5);
                if (m.low && (after < 0.200 || after > 0.500 - 0.150 * tempo))
                    continue;
                const double d = decibels (power[1][w]) - decibels (power[0][w]);
                softest = std::min (softest, d);
                sum += d;
                ++windows;
            }
            check (softest > -1.0 && std::abs (sum / windows) < 0.5, "%s at %.1fx: Punch changes it by %+.1f dB on average and makes it at most %.1f dB softer",
                   m.name, tempo, sum / windows, -softest);
        }
}

//==============================================================================
void testTails()
{
    std::puts ("The room behind the drums keeps its own time");

    const char* drums = "K.h.S.h.K.K.S.h.K.S.h.KhS.K.S.h.";
    std::vector<Part> parts;
    for (int i = 0; drums[i] != 0; ++i)
        if (drums[i] != '.')
            parts.push_back ({ i * 0.25, drums[i] });
    const Sample sample (inRoom (mix (parts, 8.0, 22050.0, 1, false), 0.5f));
    const double rate = sample.audio.sampleRate;

    for (double tempo : { 0.766, 0.5 })
    {
        const Take take = play (sample, 7.9 / tempo, rate, constant (tempo));
        std::vector<double> alike;
        double rest = 0.0, before = 0.0;
        for (size_t h = 0; h + 1 < sample.layers.anchors.size(); ++h)
        {
            const int hit = sample.layers.anchors[h].position, gap = sample.layers.anchors[h + 1].position - hit;
            const int start = (int) std::lround (take.when (hit)), next = (int) std::lround (take.when (hit + gap));
            if (gap < 0.2 * rate || start < 0.02 * rate || next < 0)
                continue;
            // Slopes over four samples: the bass has its own rules, and higher up a fraction of a sample would matter.
            auto recorded = [&] (int i) { return (double) sample.audio.at (0, hit + i) - sample.audio.at (0, hit + i - 4); };
            auto played = [&] (int i) { return (double) take.left[(size_t) i] - take.left[(size_t) i - 4]; };

            // A soft stroke just after another one keeps its distance to it, so it isn't exactly where the song has it.
            double best = -1.0;
            for (int lag = -(int) (0.010 * rate); lag <= (int) (0.010 * rate); ++lag)
            {
                double x = 0.0, y = 1.0e-20, z = 1.0e-20;
                for (int i = (int) (0.12 * rate); i < 0.8 * gap; ++i)
                {
                    x += recorded (i) * played (start + lag + i);
                    y += recorded (i) * recorded (i);
                    z += played (start + lag + i) * played (start + lag + i);
                }
                best = std::max (best, x / std::sqrt (y * z));
            }
            alike.push_back (best);
            for (int i = (int) (0.030 * rate); i > (int) (0.010 * rate); --i)
            {
                rest += played (next - i) * played (next - i);
                before += recorded (gap - i) * recorded (gap - i);
            }
        }
        std::sort (alike.begin(), alike.end());
        const double likeness = alike.empty() ? 0.0 : alike[alike.size() / 2], louder = decibels (rest / before);
        check (likeness > 0.8, "at %.2fx the tails are the recording from 120 ms on (likeness %.3f, the middle one of %d)", tempo, likeness, (int) alike.size());
        check (louder < 0.5 && louder > (tempo < 0.6 ? -20.0 : -6.0), "at %.2fx they reach the next hit %.1f dB softer than recorded: faded, and not gone", tempo, -louder);
    }
}

/** Medium and Strong on ordinary loops. */
void testDecay()
{
    std::puts ("Tails can decay further");

    const char* drums = "K.h.S.h.K.K.S.h.K.S.h.KhS.K.S.h.";
    std::vector<Part> parts;
    for (int i = 0; drums[i] != 0; ++i)
        if (drums[i] != '.')
            parts.push_back ({ i * 0.25, drums[i] });
    const Sample sample (inRoom (mix (parts, 8.0, 22050.0, 1, false), 0.5f));
    const double rate = sample.audio.sampleRate;

    const Take soft = play (sample, 7.9 / 0.766, rate, constant (0.766));
    for (float tails : { Tails::medium, Tails::strong })
    {
        const char* name = tails == Tails::medium ? "medium" : "strong";
        const Take same = play (sample, 7.0, rate, constant (1.0), 1.0, 128, 1.0f, tails), fast = play (sample, 5.0, rate, constant (1.3), 1.0, 128, 1.0f, tails);
        check (same.left == play (sample, 7.0, rate, constant (1.0)).left && fast.left == play (sample, 5.0, rate, constant (1.3)).left, "%s: nothing changes unless the song is slower", name);

        const Take slow = play (sample, 7.9 / 0.766, rate, constant (0.766), 1.0, 128, 1.0f, tails);
        std::vector<double> before, first;
        const Anchor* last = nullptr;
        for (const Anchor& hit : sample.layers.anchors)
        {
            if (! hit.stroke)
                continue;
            if (last != nullptr && soft.when (last->position) > 0.0)
            {
                const double from = soft.when (last->position), room = soft.when (hit.position) - from;
                auto softer = [&] (double a, double b)
                {
                    double x = 1.0e-12, y = 1.0e-12;
                    for (int i = (int) (from + a * room); i < (int) (from + b * room); ++i)
                    {
                        x += slow.left[(size_t) i] * slow.left[(size_t) i];
                        y += soft.left[(size_t) i] * soft.left[(size_t) i];
                    }
                    return decibels (x / y);
                };
                first.push_back (std::abs (softer (0.02, 0.24)));
                before.push_back (softer (0.90, 0.97));
            }
            last = &hit;
        }
        std::sort (before.begin(), before.end());
        std::sort (first.begin(), first.end());
        const double wanted = tails == Tails::medium ? -8.5 : -14.0, middle = before[before.size() / 2];
        check (std::abs (middle - wanted) < 4.0 && first[first.size() * 9 / 10] < 0.1, "%s: %.1f dB just before the next hit, and the hits themselves stay (%.2f dB)", name, middle, first[first.size() * 9 / 10]);

        float steepest = 0.0f, reference = 0.0f;
        for (size_t i = 1; i < slow.left.size(); ++i)
        {
            steepest = std::max (steepest, std::abs (slow.left[i] - slow.left[i - 1]));
            reference = std::max (reference, std::abs (soft.left[i] - soft.left[i - 1]));
        }
        check (steepest < 1.3f * reference, "%s: no clicks (steepest step %.2f)", name, steepest / reference);
    }
}

/** Such a loop goes on as one stream, see BedPlayer: its loudness moves as in the recording, only slower. */
void testBed()
{
    std::puts ("A loop that is one long wash is slowed down as one stream");

    const Sample sample (bigRoom (true));
    const double rate = sample.audio.sampleRate;
    check (sample.layers.wash, "it is recognized");
    if (! sample.layers.wash)
        return;

    double off = 0.0;
    for (int i = 0; i < sample.audio.frames; ++i)
    {
        const Bed& b = sample.layers.bed;
        const float* taps = Kernel::forNarrowBand().at ((double) (i % b.step) / b.step);
        double low = 0.0;
        for (int k = 0; k < Kernel::points; ++k)
            low += taps[k] * b.low[(size_t) ((i / b.step - Kernel::before + k + b.lowFrames) % b.lowFrames)];
        off = std::max (off, std::abs (low + b.high[(size_t) i] - sample.audio.at (0, i)));
    }
    check (off < 1.0e-5, "the two halves are the recording again (off by %.1e at most)", off);

    const Take same = play (sample, 9.0, rate, constant (1.0));
    float different = 0.0f;
    for (size_t i = 0; i < same.left.size(); ++i)
        different = std::max (different, std::abs (same.left[i] - sample.audio.at (0, (int) i % sample.audio.frames)));
    check (different < 1.0e-6f, "at its own tempo it is the recording, round after round (off by %.1e at most)", different);

    struct Case { const char* name; Tempo tempo; double pitch, most; };
    const Case cases[] = {
        { "0.77x", constant (0.766), 1.0, 1.6 }, { "0.5x", constant (0.5), 1.0, 2.0 }, { "1.4x", constant (1.4), 1.0, 2.0 }, { "0.77x, two notes up", constant (0.766), 1.1225, 2.0 },
        { "a tempo that keeps changing", [] (double t) { return 0.8 + 0.3 * std::sin (3.0 * t); }, 1.0, 2.2 },
        { "a tempo that jumps", [] (double t) { return std::fmod (t, 0.4) < 0.2 ? 0.5 : 1.1; }, 1.0, 2.8 },
    };
    float steep = 0.0f, peak = 0.0f;
    for (int i = 1; i < sample.audio.frames; ++i)
    {
        steep = std::max (steep, std::abs (sample.audio.at (0, i) - sample.audio.at (0, i - 1)));
        peak = std::max (peak, std::abs (sample.audio.at (0, i)));
    }
    for (const Case& c : cases)
    {
        const Take take = play (sample, 9.0, rate, c.tempo, c.pitch);

        // Every 20 ms of the output against the same moment in the recording, over more than one round.
        const int cell = (int) (0.020 * rate);
        double squares = 0.0, sum = 0.0;
        int count = 0;
        for (size_t b = 4; b + 4 < take.song.size(); ++b)
        {
            const int at = (int) b * take.block;
            const double song = take.song[b], speed = (take.song[b + 1] - take.song[b]) / take.block;
            double played = 1.0e-9, recorded = 1.0e-9;
            for (int i = -cell; i < cell; ++i)
            {
                if (at + i < 0 || at + i >= (int) take.left.size())
                    continue;
                const float x = take.left[(size_t) (at + i)], y = sample.audio.at (0, (int) std::fmod (song + i * speed + sample.audio.frames, sample.audio.frames));
                played += x * x;
                recorded += y * y;
            }
            const double d = decibels (played / recorded);
            squares += d * d;
            sum += d;
            ++count;
        }
        const double typical = std::sqrt (squares / count), louder = sum / count;
        check (typical < c.most && std::abs (louder) < 0.8, "%s: the loudness moves with the song, %.1f dB off (%+.1f dB on average)", c.name, typical, louder);

        float steepest = 0.0f, loudest = 0.0f;
        for (size_t i = 1; i < take.left.size(); ++i)
        {
            steepest = std::max (steepest, std::abs (take.left[i] - take.left[i - 1]));
            loudest = std::max (loudest, isFinite (take.left[i]) ? std::abs (take.left[i]) : 1.0e9f);
        }
        check (steepest < 1.3f * steep && loudest < 1.4f * peak, "%s: no clicks (steepest step %.2f of the recording's, peak %.2f)", c.name, steepest / steep, loudest / peak);
    }
}

/** The same loop for a producer who wants it drier: every chop plays once and dies away in the room, see WashPlayer. */
void testWash()
{
    std::puts ("With medium tails it is neither stretched nor repeated");

    const Sample sample (bigRoom (true));
    const Sample dry (bigRoom (false));
    check (sample.layers.wash && ! dry.layers.wash, "it is recognized, and the same drums without the room are not taken for one");

    const double rate = sample.audio.sampleRate;
    const Take same = play (sample, 3.5, rate, constant (1.0), 1.0, 128, 1.0f, Tails::medium);
    float different = 0.0f;
    for (size_t i = 0; i < same.left.size(); ++i)
        different = std::max (different, std::abs (same.left[i] - sample.audio.at (0, (int) i)));
    check (different < 1.0e-6f, "at its own tempo it is the recording (off by %.1e at most)", different);

    // Softer before a hit, but no pause: the softest 10 ms there against the softest in the last part of the recording.
    for (double tempo : { 0.766, 0.5 })
    {
        const Take slow = play (sample, 3.9 / tempo, rate, constant (tempo), 1.0, 128, 1.0f, Tails::medium);
        const int cell = (int) (0.010 * rate);
        std::vector<double> softer;
        const Anchor* last = nullptr;
        for (const Anchor& hit : sample.layers.anchors)
        {
            if (! hit.stroke)
                continue;
            if (last != nullptr && slow.when (hit.position) > 0.0)
            {
                const int room = hit.position - last->position, from = (int) slow.when (last->position) + (int) (0.6 * room), to = (int) slow.when (hit.position) - (int) (0.003 * rate);
                double played = 1.0e9, recorded = 1.0e9;
                for (int at = from; at + cell <= to; at += cell / 2)
                {
                    double sum = 0.0;
                    for (int i = 0; i < cell; ++i)
                        sum += slow.left[(size_t) (at + i)] * slow.left[(size_t) (at + i)];
                    played = std::min (played, sum);
                }
                for (int at = last->position + (int) (0.6 * room); at + cell <= hit.position - (int) (0.003 * rate); at += cell / 2)
                {
                    double sum = 0.0;
                    for (int i = 0; i < cell; ++i)
                        sum += sample.audio.at (0, at + i) * sample.audio.at (0, at + i);
                    recorded = std::min (recorded, sum);
                }
                if (played < 1.0e8 && recorded < 1.0e8)
                    softer.push_back (decibels (played / recorded));
            }
            last = &hit;
        }
        std::sort (softer.begin(), softer.end());
        const double middle = softer.empty() ? -99.0 : softer[softer.size() / 2];
        check (softer.size() > 8 && middle > -16.0 && middle < -5.0 && softer.front() > -26.0,
               "at %.2fx the sound dies away before %d hits, without a pause (%.1f dB, at worst %.1f dB against the recording)", tempo, (int) softer.size(), middle, softer.empty() ? 0.0 : softer.front());
    }

    struct Case { const char* name; Tempo tempo; double pitch; };
    const Case cases[] = {          // where the tempo moves while a hit begins, a fraction of a sample already shows in a snare
        { "0.77x", constant (0.766), 1.0 }, { "0.5x", constant (0.5), 1.0 }, { "1.4x", constant (1.4), 1.0 }, { "0.77x, two notes up", constant (0.766), 1.1225 },
        { "a tempo that keeps changing", [] (double t) { return 0.8 + 0.3 * std::sin (3.0 * t); }, 1.0 },
        { "a tempo that jumps", [] (double t) { return std::fmod (t, 0.4) < 0.2 ? 0.5 : 1.1; }, 1.0 },
    };
    for (const Case& c : cases)
    {
        const Take take = play (sample, 3.5, rate, c.tempo, c.pitch, 128, 1.0f, Tails::medium);
        int late = 0, tested = 0;
        std::vector<double> alike;
        for (const Anchor& hit : sample.layers.anchors)
        {
            const double when = take.when (hit.position);
            if (! hit.stroke || hit.beat != hit.position || when < 0.02 * rate)
                continue;
            const Match m = compareAttack (take, when, sample.audio, hit.position, c.pitch);
            late = std::max (late, std::abs (m.late));
            alike.push_back (m.likeness);
            ++tested;
        }
        std::sort (alike.begin(), alike.end());

        // No sample may jump further than the recording itself does at its sharpest.
        float steepest = 0.0f, recorded = 0.0f, loudest = 0.0f, peak = 0.0f;
        for (int i = 1; i < sample.audio.frames; ++i)
        {
            recorded = std::max (recorded, std::abs (sample.audio.at (0, i) - sample.audio.at (0, i - 1)));
            peak = std::max (peak, std::abs (sample.audio.at (0, i)));
        }
        for (size_t i = 1; i < take.left.size(); ++i)
        {
            steepest = std::max (steepest, std::abs (take.left[i] - take.left[i - 1]));
            loudest = std::max (loudest, isFinite (take.left[i]) ? std::abs (take.left[i]) : 1.0e9f);
        }
        check (tested > 8 && late <= 1 && alike.front() > 0.65 && alike[alike.size() / 5] > 0.97,
               "%s: %d hits at most %d samples off, likeness %.3f or more, for most %.3f", c.name, tested, late, alike.empty() ? 0.0 : alike.front(), alike.empty() ? 0.0 : alike[alike.size() / 5]);
        check (steepest < 1.25f * recorded && loudest < 1.3f * peak, "%s: no clicks (steepest step %.2f of the recording's, peak %.2f)", c.name, steepest / recorded, loudest / peak);
    }
}

//==============================================================================
void testSlices()
{
    std::puts ("Single slices");

    const std::vector<Part> parts = beat();
    const Sample sample (mix (parts, 4.0, 44100.0, 2, true));
    TonalWorkspace space;

    for (double tempo : { 1.0, 0.5, 1.7 })
    {
        const int from = positionOf (parts[2], 44100.0), to = positionOf (parts[3], 44100.0);
        SliceVoice voice;
        voice.prepare (44100.0);
        voice.start (sample, from, to, false);
        std::vector<float> l (44100), r (44100);
        int active = 0;
        for (size_t at = 0; at + 32 <= l.size(); at += 32)
        {
            voice.add (l.data() + at, r.data() + at, 32, tempo, 1.0, space);
            active += voice.isActive() ? 32 : 0;
        }
        size_t last = l.size();
        while (last > 0 && l[last - 1] == 0.0f)
            --last;
        const double length = (to - from) / tempo;
        check (last >= length && last < length + 700.0 && active < length + 700.0 && std::abs (l[last - 1]) < 0.01f,
               "one slice at %.1fx plays %.0f samples (its length is %.0f), fades out and frees its voice", tempo, (double) last, length);
    }

    // Starting in the middle of a loud tone, and stopping in it.
    const Sample chord (mix ({ { 0.0, 'C' } }, 6.0, 44100.0, 1, false));
    SliceVoice voice;
    voice.prepare (44100.0);
    voice.start (chord, 50000, 200000, false);
    std::vector<float> l (30000), r (30000);
    voice.add (l.data() + 2000, r.data() + 2000, 20000, 0.8, 1.0, space);
    voice.stop();
    voice.add (l.data() + 22000, r.data() + 22000, 8000, 0.8, 1.0, space);
    const double click = loudestClick (l, 1000, l.size(), 44100.0);
    check (! voice.isActive() && click < -50.0, "starting and stopping in the middle of a chord doesn't click: %.0f dB", click);

    // A long bass note is the hardest: nothing in it hides what happens at the ends. All of it is below 200 Hz.
    AudioData bass;
    bass.sampleRate = 44100.0;
    bass.channels = 1;
    bass.frames = 88200;
    for (int i = 0; i < bass.frames; ++i)
        bass.pcmFloat.push_back (0.8f * (float) std::sin (6.283185307 * 50.0 * i / 44100.0));
    const Sample note (std::move (bass));
    float loudest = 0.0f;
    for (const bool letGo : { false, true })
        for (int turn = 0; turn < 8; ++turn)                    // wherever in the wave it starts and ends
        {
            voice.start (note, 20000 + turn * 110, 40000 + turn * 47, false);
            std::vector<float> a (30000), b (30000);
            voice.add (a.data(), b.data(), 9000, 1.0, 1.0, space);
            if (letGo)
                voice.stop();
            voice.add (a.data() + 9000, b.data() + 9000, 21000, 1.0, 1.0, space);
            float low[3] = {};
            for (float x : a)
            {
                for (float& y : low)                            // three times 6 dB per octave below 600 Hz
                {
                    y += 0.082f * (x - y);
                    x -= y;
                }
                loudest = std::max (loudest, std::abs (x));
            }
        }
    const double thud = 20.0 * std::log10 (loudest / 0.8f);
    check (thud < -40.0, "a slice of a long bass note starts and ends without a click: %.0f dB", thud);
}

void testOddFiles()
{
    std::puts ("Any file");

    for (double rate : { 8000.0, 11025.0, 16000.0, 22050.0, 32000.0, 44100.0, 48000.0, 64000.0, 88200.0, 96000.0, 176400.0, 192000.0 })
    {
        const int channels = std::lround (rate / 100.0) % 2 == 0 ? 2 : 1;
        const std::vector<Part> parts = beat();
        const Sample sample (mix (parts, 4.0, rate, channels, channels == 2));
        const double error = splitError (sample);
        const Take take = play (sample, 6.0, 48000.0, constant (0.6));

        int hits = 0, late = 0;
        for (const Hit& h : sample.hits)
        {
            const double when = take.when (h.position);
            if (when < 300.0 || h.strength < 0.3f)
                continue;
            const Match m = compareAttack (take, when, sample.audio, h.position, rate / 48000.0);
            ++hits;
            late += std::abs (m.late) > 1;
        }
        double was = 0.0, is = 0.0;
        for (int i = 0; i < sample.audio.frames; ++i)
            was += (double) sample.audio.at (0, i) * sample.audio.at (0, i) / sample.audio.frames;
        for (float x : take.left)
            is += (double) x * x / (double) take.left.size();
        // The drums keep their length and only the gaps grow: that makes 0.6x softer on average by just that much.
        const double louder = decibels (is) - decibels (was) - decibels (0.6);
        check (error < -75.0 && hits > 6 && late == 0 && std::abs (louder) < 1.5,
               "%.3f kHz, %s: layers %.0f dB, %d of %d hits on time at 0.6x, %+.1f dB louder", rate / 1000.0, channels == 2 ? "stereo 16 bit" : "mono float", error, hits - late, hits, louder);
    }

    // Files nobody should drop, but somebody will.
    int broken = 0, runs = 0;
    for (int frames : { 0, 1, 7, 63, 64, 100, 529, 1000, 5000, 44100 })
        for (int kind = 0; kind < 4; ++kind)
            for (double tempo : { 0.05, 0.5, 1.0, 1.9, 20.0 })
            {
                AudioData a;
                a.frames = frames;
                a.channels = 1 + kind % 2;
                for (int i = 0; i < frames * a.channels; ++i)
                    a.pcm16.push_back ((int16_t) (kind == 0 ? 0 : kind == 1 ? 20000 : kind == 2 ? ((i / 40) % 2 == 0 ? 32767 : -32768) : (i * 7919) % 65536 - 32768));
                const Sample sample (std::move (a));
                SliceVoice voice;
                TonalWorkspace space;
                voice.prepare (48000.0);
                voice.start (sample, 0, frames, true);
                std::vector<float> l (6000), r (6000);
                for (size_t at = 0; at + 100 <= l.size(); at += 100)
                    voice.add (l.data() + at, r.data() + at, 100, at == 3000 ? std::nan ("") : tempo, 1.0, space);
                bool fine = true;
                for (size_t i = 0; i < l.size(); ++i)
                    fine = fine && isFinite (l[i]) && isFinite (r[i]) && std::abs (l[i]) < 4.0f && std::abs (r[i]) < 4.0f;
                broken += ! fine;
                ++runs;
            }
    check (broken == 0, "tiny, silent, stuck and full-scale files at 0.05x to 20x: %d of %d go wrong", broken, runs);
}

//==============================================================================
void testBudget()
{
    std::puts ("Within the budget");

    // From the brief: eight slices take less than 5% on a Mac with an M1 and less than 8% on a Windows PC with an i5.
#ifdef _WIN32
    const double most = 8.0;
#else
    const double most = 5.0;
#endif

    // Four bars at 140 BPM, the size in the brief.
    std::vector<Part> parts;
    for (int bar = 0; bar < 2; ++bar)
        for (Part p : beat())
            parts.push_back ({ (bar * 4.0 + p.seconds) * 120.0 / 140.0, p.kind });

    AudioData audio = mix (parts, 8.0 * 120.0 / 140.0, 44100.0, 2, true);
    const auto begin = std::chrono::steady_clock::now();
    const Sample sample (std::move (audio));
    const double loading = std::chrono::duration<double> (std::chrono::steady_clock::now() - begin).count();
    check (loading < 0.5, "four bars at 140 BPM are analysed in %.0f ms (limit 500)", loading * 1000.0);
    check (sample.bytes() < 10000000, "they take %.1f MB with all layers (the plugin's limit is 50)", (double) sample.bytes() / 1.0e6);

    std::vector<SliceVoice> voices (8);
    TonalWorkspace space;
    for (SliceVoice& v : voices)
        v.prepare (48000.0);
    std::vector<float> l (128), r (128);

    const long before = allocations;
    // The fastest of three times: other work on a shared machine can only make it look slower.
    const int blocks = 10 * 48000 / 128;
    auto percent = [&] (auto&& start)
    {
        double least = 1.0e9;
        for (int again = 0; again < 3; ++again)
        {
            start();
            const auto from = std::chrono::steady_clock::now();
            for (int b = 0; b < blocks; ++b)
                for (SliceVoice& v : voices)
                    v.add (l.data(), r.data(), 128, 0.65 + 0.1 * std::sin (b * 0.01), 1.0, space);
            least = std::min (least, std::chrono::duration<double> (std::chrono::steady_clock::now() - from).count() / (blocks * 128 / 48000.0) * 100.0);
        }
        return least;
    };
    const double cpu = percent ([&]
    {
        for (size_t i = 0; i < voices.size(); ++i)
            voices[i].start (sample, (int) i * sample.audio.frames / 8, sample.audio.frames, true);
    });

    check (allocations == before, "no memory is allocated while playing (%ld allocations)", allocations - before);
    check (cpu < most, "eight stretched stereo voices take %.1f%% of one core here (limit %.0f)", cpu, most);

    // The same for a loop that is one long wash, with its slices taking turns.
    const Sample wash (bigRoom (true, 48000.0, 2));
    for (float tails : { Tails::soft, Tails::strong })
    {
        const long now = allocations;
        const double load = percent ([&]
        {
            for (size_t i = 0; i < voices.size(); ++i)
            {
                voices[i].setTails (tails);
                voices[i].start (wash, (int) i * wash.audio.frames / 8, wash.audio.frames, true);
            }
        });
        voices[1].follow (voices[0], space);
        check (wash.layers.wash && load < most && allocations == now, "eight voices of a wash, %s: %.1f%% (limit %.0f), and no memory is allocated", tails == Tails::soft ? "soft" : "strong", load, most);
    }

    size_t bytes = sizeof (SliceVoice);
    const long count = allocations;
    SliceVoice extra;
    extra.prepare (48000.0);
    check (allocations - count < 32 && bytes < 4096, "a voice is %d bytes and %ld buffers, made once", (int) bytes, allocations - count);
}

//==============================================================================
/** Real drummers, recorded together with what they played: any folder of the Groove MIDI Dataset
    (magenta.tensorflow.org/datasets/groove, CC BY 4.0). Too big to come with the tests. */
void testDrummers (const std::string& folder)
{
    std::puts ("Real drummers");

    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    for (const fs::directory_entry& entry : fs::recursive_directory_iterator (folder))
        if (entry.path().extension() == ".wav" && fs::exists (fs::path (entry.path()).replace_extension (".mid")))
            files.push_back (entry.path());
    std::sort (files.begin(), files.end());

    int kicks = 0, found = 0, others = 0, mistaken = 0, fades = 0, kept = 0;
    for (const fs::path& file : files)
    {
        const Sample sample (tools::readWav (file.string()));
        const std::vector<Note> notes = readMidi (fs::path (file).replace_extension (".mid").string());
        const double rate = sample.audio.sampleRate, length = sample.audio.frames / rate;
        const std::vector<Anchor>& hits = sample.layers.anchors;
        auto nearest = [&] (double seconds)
        {
            double best = 1.0;
            for (const Anchor& a : hits)
                if (std::abs (a.position / rate - seconds) < std::abs (best))
                    best = a.position / rate - seconds;
            return best;
        };

        // The sound comes a little later than the pad was struck.
        std::vector<double> late;
        for (const Note& n : notes)
            if (const double d = nearest (n.seconds); n.velocity > 40 && std::abs (d) < 0.030)
                late.push_back (d);
        if (late.empty())
            continue;
        std::nth_element (late.begin(), late.begin() + (int) late.size() / 2, late.end());
        const double delay = late[late.size() / 2];

        auto isKick = [] (const Note& n) { return n.key == 35 || n.key == 36; };
        int here = 0, foundHere = 0;
        for (const Note& n : notes)
            if (isKick (n) && n.velocity >= 25 && n.seconds + delay < length - 0.1)
            {
                ++here;
                foundHere += std::any_of (hits.begin(), hits.end(), [&] (const Anchor& a)
                                          { return a.sound == Sound::kick && std::abs (a.position / rate - n.seconds - delay) < 0.025; });
            }
        for (const Anchor& a : hits)
            if (std::none_of (notes.begin(), notes.end(), [&] (const Note& n) { return isKick (n) && std::abs (a.position / rate - n.seconds - delay) < 0.030; }))
            {
                ++others;
                mistaken += a.sound == Sound::kick;
            }
        kicks += here;
        found += foundHere;

        // Hits that stand out and fade by 10 dB before the next one: do they still take as long at half the tempo?
        const std::vector<double> was = loudness (play (sample, length, rate, constant (1.0)).left, rate, 0.010);
        const std::vector<double> is = loudness (play (sample, 2.0 * length, rate, constant (0.5)).left, rate, 0.010);
        const double loudest = *std::max_element (was.begin(), was.end());
        for (size_t i = 1; i + 1 < hits.size(); ++i)
        {
            const double at = hits[i].position / rate, gap = 1000.0 * (hits[i + 1].position / rate - at);
            const auto hit = was.begin() + (int) (1000.0 * at);
            if (gap < 80.0 || hit - was.begin() < 30)
                continue;
            const double top = *std::max_element (hit, hit + 60), before = *std::max_element (hit - 30, hit - 11), fade = fadeTime (was, at, 10.0);
            if (top < before + 8.0 || top < loudest - 20.0 || fade > 0.6 * gap)
                continue;
            ++fades;
            kept += std::abs (fadeTime (is, 2.0 * at, 10.0) - fade) < 5.0 + 0.1 * fade;
        }
        std::printf ("        %s: %d of %d kicks\n", file.filename().string().c_str(), foundHere, here);
    }

    check (kicks > 0 && found >= 0.9 * kicks, "%.1f%% of %d kicks are found (at least 90); %.1f%% of %d other hits are taken for kicks",
           100.0 * found / std::max (1, kicks), kicks, 100.0 * mistaken / std::max (1, others), others);
    check (fades > 0 && kept >= 0.9 * fades, "at 0.5x %.0f%% of %d hits fade by 10 dB in the time they take in the recording, to within 10%% (at least 90)",
           100.0 * kept / std::max (1, fades), fades);
}

} // namespace

/** Runs everything, or only the group named on the command line. With real drummers: drummers <folder>. */
int main (int count, char** arguments)
{
    if (count == 3 && std::strcmp (arguments[1], "drummers") == 0)
    {
        testDrummers (arguments[2]);
        return failures;
    }

    struct Group { const char* name; void (*run)(); };
    const Group groups[] = {
        { "hits",    testHits },    { "recorded", testAsRecorded }, { "time", testOnTime }, { "smooth", testSmooth },
        { "clicks",  testClicks },  { "short",    testShortSounds }, { "held", testHeldSounds }, { "tails", testTails }, { "decay", testDecay }, { "bed", testBed }, { "wash", testWash }, { "slices", testSlices }, { "files", testOddFiles },
        { "budget",  testBudget },
    };

    int run = 0;
    for (const Group& g : groups)
        if (count < 2 || std::strcmp (arguments[1], g.name) == 0)
        {
            const auto begin = std::chrono::steady_clock::now();
            g.run();
            std::printf ("  (%.1f s)\n", std::chrono::duration<double> (std::chrono::steady_clock::now() - begin).count());
            ++run;
        }

    std::printf ("%s: %d failed\n", failures == 0 && run > 0 ? "All good" : "NOT GOOD", failures);
    return run > 0 ? failures : 1;
}
