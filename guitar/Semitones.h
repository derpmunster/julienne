/*
  ==============================================================================
    Julienne - Semitones.h

    Which notes sound in a recording at every moment, whatever their octave.
    Beats.cpp finds chord changes with it, and Takes.cpp what two takes have in
    common.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"
#include "../engine/Fft.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace julienne::guitar
{

/** How loud each semitone of the guitar is, every 23 ms. */
class Semitones
{
public:
    static constexpr int lowest = 40, count = 49;           // MIDI notes, E2 to E6

    explicit Semitones (const AudioData& audio) : step (0.0232)
    {
        const double rate = audio.sampleRate;
        const int size = rate > 50000.0 ? 16384 : 8192;
        Fft fft (size);
        std::vector<float> window ((size_t) size), re ((size_t) size), im ((size_t) size), scratch (2 * (size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = (float) (0.5 - 0.5 * std::cos (6.283185307 * i / size));

        // Two steps go through one transform, as its real and its imaginary part.
        const int steps = (int) (audio.frames / rate / step) + 1;
        std::vector<std::array<double, count>> levels ((size_t) steps);
        double loudest = 1.0e-12;
        for (int n = 0; n < steps; n += 2)
        {
            const int start = (int) (n * step * rate) - size / 2, other = (int) ((n + 1) * step * rate) - size / 2;
            for (int i = 0; i < size; ++i)
            {
                re[(size_t) i] = window[(size_t) i] * mono (audio, start + i);
                im[(size_t) i] = window[(size_t) i] * mono (audio, other + i);
            }
            fft.forward (re.data(), im.data(), scratch.data());
            for (int s = 0; s < count; ++s)
            {
                const double low = hertz (s - 0.5) * size / rate, high = hertz (s + 0.5) * size / rate;
                double first = 0.0, second = 0.0;
                for (int k = (int) low; k <= (int) high + 1; ++k)
                {
                    const double part = std::min (high, k + 0.5) - std::max (low, k - 0.5);
                    if (part <= 0.0)
                        continue;
                    const double a = re[(size_t) k], b = im[(size_t) k], c = re[(size_t) (size - k)], d = im[(size_t) (size - k)];
                    first += part * 0.25 * ((a + c) * (a + c) + (b - d) * (b - d));
                    second += part * 0.25 * ((b + d) * (b + d) + (c - a) * (c - a));
                }
                levels[(size_t) n][(size_t) s] = std::sqrt (first);
                loudest = std::max (loudest, std::sqrt (first));
                if (n + 1 < steps)
                {
                    levels[(size_t) n + 1][(size_t) s] = std::sqrt (second);
                    loudest = std::max (loudest, std::sqrt (second));
                }
            }
        }

        // Hearing is closer to a logarithm. Octaves are the same note.
        for (const auto& level : levels)
        {
            std::array<double, 12> notes {};
            for (int s = 0; s < count; ++s)
                notes[(size_t) ((lowest + s) % 12)] += std::log1p (level[(size_t) s] / (0.003 * loudest));
            rows.push_back (notes);
        }
    }

    /** How different the notes are after this moment from those before it, 0 to 1. */
    double changeAt (double seconds, double reach) const
    {
        const auto before = mean (seconds - reach, seconds - 0.06), after = mean (seconds + 0.08, seconds + reach + 0.08);
        double both = 0.0, a = 0.0, b = 0.0;
        for (size_t i = 0; i < 12; ++i)
        {
            both += before[i] * after[i];
            a += before[i] * before[i];
            b += after[i] * after[i];
        }
        return std::min (a, b) < quiet ? 0.0 : 1.0 - both / std::sqrt (a * b);
    }

    /** The twelve notes at step n. */
    const std::vector<std::array<double, 12>>& notes() const noexcept { return rows; }
    double seconds() const noexcept { return step; }        // from one step to the next

private:
    static constexpr double quiet = 4.0;        // before the first strum everything would be a change

    static double hertz (double semitone) { return 440.0 * std::pow (2.0, (lowest + semitone - 69.0) / 12.0); }

    static float mono (const AudioData& audio, int i) { return 0.5f * (audio.at (0, i) + audio.at (1, i)); }

    std::array<double, 12> mean (double from, double to) const
    {
        const int end = std::clamp ((int) std::lround (to / step), 1, (int) rows.size());
        const int start = std::clamp ((int) std::lround (from / step), 0, end - 1);
        std::array<double, 12> sum {};
        for (int n = start; n < end; ++n)
            for (size_t i = 0; i < 12; ++i)
                sum[i] += rows[(size_t) n][i] / (end - start);
        return sum;
    }

    double step;
    std::vector<std::array<double, 12>> rows;
};

} // namespace julienne::guitar
