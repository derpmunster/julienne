/*
  ==============================================================================
    Julienne - TestSounds.h

    Sounds for the tests, made from scratch: nothing to store or license, and
    every hit is exactly where the tests expect it.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

#include <random>

namespace julienne::tests
{

constexpr double pi = 3.14159265358979323846;

struct Part
{
    double seconds;       // where it starts
    char kind;            // short:  K kick, B long 808, S snare, g ghost note, h closed hat, m tom, t dry tick, p synth pluck, q string
                          // held:   C chord, v voice, o open hat, c crash, L 808 that hardly fades
    float level = 1.0f;
    double semitones = 0.0;     // for p, q, v and C
    double length = 1.0e9;      // seconds until it is cut off, as the next note of the same instrument does
};

/** The tones of the test chord, in Hz: A minor 7 with three overtones each. */
inline std::vector<double> chordTones()
{
    std::vector<double> out;
    for (double root : { 110.0, 220.0, 261.63, 329.63, 392.0 })
        for (int k = 1; k <= 4; ++k)
            out.push_back (root * k);
    return out;
}

inline int positionOf (const Part& p, double sampleRate) { return (int) std::lround (p.seconds * sampleRate); }

/** Mixes the parts. In stereo the hats sit to the right and the snares to the left.
    sameNoise: std::normal_distribution is a different one in every standard library; this gives the same sound everywhere. */
inline AudioData mix (const std::vector<Part>& parts, double seconds, double sampleRate, int channels, bool sixteenBit, bool sameNoise = false)
{
    AudioData out;
    out.sampleRate = sampleRate;
    out.channels = channels;
    out.frames = (int) std::lround (seconds * sampleRate);
    std::vector<float> sum ((size_t) (out.frames * channels));
    std::mt19937 generator (sameNoise ? 3 : 1);
    std::normal_distribution<double> gauss;
    auto next = [&]
    {
        if (! sameNoise)
            return gauss (generator);
        double sum12 = -6.0;
        for (int i = 0; i < 12; ++i)
            sum12 += (double) generator() / 4294967296.0;
        return sum12;
    };

    for (const Part& p : parts)
    {
        const int start = positionOf (p, sampleRate);
        const double hz = std::exp2 (p.semitones / 12.0);
        double phase = 0.0, lastNoise = 0.0;

        for (int i = start; i < out.frames; ++i)
        {
            const double t = (i - start) / sampleRate, noise = next(), bright = (noise - lastNoise) * 0.7;
            lastNoise = noise;
            double y = 0.0;

            switch (p.kind)
            {
                case 'K':
                    phase += 2.0 * pi * (48.0 + 150.0 * std::exp (-t * 35.0)) / sampleRate;
                    y = 0.7 * std::cos (phase) * std::exp (-t * 14.0) + 0.1 * noise * std::exp (-t * 300.0);
                    break;
                case 'S':
                case 'g':
                    y = (p.kind == 'S' ? 1.0 : 0.3) * (0.3 * std::cos (2.0 * pi * 185.0 * t) * std::exp (-t * 18.0) + 0.2 * noise * std::exp (-t * 14.0));
                    break;
                case 'h': y = 0.12 * bright * std::exp (-t * 40.0); break;
                case 'o': y = 0.10 * bright * std::exp (-t * 7.0);  break;
                case 'c': y = 0.15 * bright * std::exp (-t * 1.6);  break;
                case 't': y = 0.6 * bright * std::exp (-t * 400.0); break;
                case 'B':
                    phase += 2.0 * pi * (46.0 + 110.0 * std::exp (-t * 30.0)) / sampleRate;
                    y = 0.6 * std::cos (phase) * std::exp (-t * 3.5) + 0.1 * noise * std::exp (-t * 300.0);
                    break;
                case 'L':
                    phase += 2.0 * pi * (52.0 + 60.0 * std::exp (-t * 25.0)) / sampleRate;
                    y = 0.6 * std::cos (phase) * std::exp (-t * 0.5) + 0.1 * noise * std::exp (-t * 300.0);
                    break;
                case 'm':
                    phase += 2.0 * pi * (105.0 + 40.0 * std::exp (-t * 25.0)) / sampleRate;
                    y = 0.5 * std::cos (phase) * std::exp (-t * 9.0) + 0.1 * noise * std::exp (-t * 200.0);
                    break;
                case 'p':
                    for (int k = 1; k <= 10; ++k)
                        y += 0.25 * std::sin (2.0 * pi * 330.0 * hz * k * t) / k * std::exp (-t * (10.0 + 2.0 * k));
                    break;
                case 'q':
                    for (int k = 1; k <= 12; ++k)
                        y += 0.3 * std::sin (2.0 * pi * 196.0 * hz * k * std::sqrt (1.0 + 0.0002 * k * k) * t) / k * std::exp (-t * (2.0 + 0.7 * k));
                    y += 0.1 * noise * std::exp (-t * 500.0);
                    break;
                case 'v':
                {
                    // Vibrato, soft edges, two formants.
                    const double f = 220.0 * hz * (1.0 + 0.02 * std::sin (2.0 * pi * 5.5 * t));
                    phase += 2.0 * pi * f / sampleRate;
                    for (int k = 1; k <= 14; ++k)
                    {
                        const double a = (k * f - 700.0) / 250.0, b = (k * f - 1200.0) / 300.0;
                        y += 0.2 * std::sin (k * phase) * (0.1 / k + 1.0 / (1.0 + a * a) + 0.6 / (1.0 + b * b));
                    }
                    y *= std::min (1.0, t / 0.05) * std::clamp ((0.9 - t) / 0.1, 0.0, 1.0);
                    break;
                }
                case 'C':
                {
                    // Fades in over 20 ms: no attack, only tones.
                    int k = 0;
                    for (double tone : chordTones())
                        if (tone * hz < 0.45 * sampleRate)
                            y += std::sin (2.0 * pi * tone * hz * t + 1.7 * k) / (1 + k % 4), ++k;
                    y *= 0.06 * std::exp (-t * 0.4) * (t < 0.02 ? 0.5 - 0.5 * std::cos (pi * t / 0.02) : 1.0);
                    break;
                }
                default: break;
            }

            y *= p.level * std::clamp ((p.length - t) / 0.002, 0.0, 1.0);
            if (channels == 1)
                sum[(size_t) i] += (float) y;
            else
            {
                const float right = p.kind == 'h' || p.kind == 'o' ? 0.8f : p.kind == 'S' || p.kind == 'g' ? 0.35f : 0.5f;
                sum[(size_t) (2 * i)] += (float) y * 2.0f * (1.0f - right);
                sum[(size_t) (2 * i + 1)] += (float) y * 2.0f * right;
            }
        }
    }

    if (sixteenBit)
        for (float x : sum)
            out.pcm16.push_back ((int16_t) std::lrint (std::clamp (x, -1.0f, 1.0f) * 32767.0f));
    else
        out.pcmFloat = sum;
    return out;
}

/** Two bars at 120 BPM: kick, snare with ghost notes, closed and open hats. */
inline std::vector<Part> beat()
{
    std::vector<Part> out;
    const char* pattern = "K.h.S.hgh.KhS.o.K.h.S.hg.Kh.S.o.";
    for (int i = 0; pattern[i] != 0; ++i)
        if (pattern[i] != '.')
            out.push_back ({ i * 0.125, pattern[i] });
    return out;
}

/** Noise that never changes: what a stretcher must not turn into a pattern. */
inline AudioData steadyNoise (double seconds, double sampleRate)
{
    AudioData out;
    out.sampleRate = sampleRate;
    out.frames = (int) std::lround (seconds * sampleRate);
    std::mt19937 generator (2);
    std::normal_distribution<float> gauss;
    float low = 0.0f;
    for (int i = 0; i < out.frames; ++i)
    {
        const float white = gauss (generator);
        low += 0.05f * (white - low);
        out.pcmFloat.push_back (0.05f * white + 0.2f * low);
    }
    return out;
}

/** The same loop in a room: every channel gets its own noise, dying away by 40 dB a second. */
inline AudioData inRoom (AudioData audio, float wet)
{
    const int length = (int) (0.9 * audio.sampleRate);
    uint32_t random = 1;
    for (int c = 0; c < audio.channels; ++c)
    {
        std::vector<float> dry ((size_t) audio.frames), room ((size_t) length);
        double energy = 0.0, soft = 0.0;
        for (int i = 0; i < length; ++i)
        {
            random = random * 1664525u + 1013904223u;
            soft += 0.4 * ((double) (random >> 8) / 8388608.0 - 1.0 - soft);        // darker than white noise
            room[(size_t) i] = (float) (soft * std::exp (-4.6 * i / audio.sampleRate));
            energy += (double) room[(size_t) i] * room[(size_t) i];
        }
        for (int i = 0; i < audio.frames; ++i)
            dry[(size_t) i] = audio.at (c, i);
        const float gain = wet / (float) std::sqrt (energy);
        for (int i = 0; i < audio.frames; ++i)
        {
            float sum = 0.0f;
            for (int k = 0; k < length; ++k)
                sum += room[(size_t) k] * dry[(size_t) (i >= k ? i - k : i - k + audio.frames)];
            audio.pcmFloat[(size_t) (i * audio.channels + c)] = 0.5f * (dry[(size_t) i] + gain * sum);
        }
    }
    return audio;
}

/** Big drums on every sixteenth in a big room. */
inline AudioData bigRoom (bool wet, double rate = 22050.0, int channels = 1)
{
    const char* drums = "KmSmKmSKmmKmSmKmKmSmKKSmKmSmmKSm";
    std::vector<Part> parts;
    for (int i = 0; drums[i] != 0; ++i)
        parts.push_back ({ i * 0.125, drums[i] });
    AudioData dry = mix (parts, 4.0, rate, channels, false, true);
    return wet ? inRoom (std::move (dry), 1.0f) : dry;
}

} // namespace julienne::tests
