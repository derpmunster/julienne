/*
  ==============================================================================
    Julienne - Kernel.h

    Reads audio between the samples: 16-point windowed sinc, 512 positions per
    sample. At position 0 the kernel is exactly one sample, so a loop that plays
    at its own rate and tempo comes out bit for bit as recorded.

    Reading faster than recorded (pitch up) folds the top octave back down as
    aliasing. For that there are kernels with a lower cutoff, one per third of
    an octave, instead of oversampling the voice.
  ==============================================================================
*/
#pragma once

#include "Simd.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace julienne
{

class Kernel
{
public:
    static constexpr int points = 16;
    static constexpr int before = 7;      // samples read ahead of the integer position
    static constexpr int steps = 512;

    /** speed = source samples per output sample. */
    static const Kernel& forSpeed (double speed)
    {
        static const std::array<Kernel, 7> bank { Kernel (1.0), Kernel (0.84), Kernel (0.75), Kernel (0.63),
                                                  Kernel (0.53), Kernel (0.40), Kernel (0.25) };
        if (speed <= 1.1)  return bank[0];
        if (speed <= 1.26) return bank[1];
        if (speed <= 1.42) return bank[2];
        if (speed <= 1.68) return bank[3];
        if (speed <= 2.1)  return bank[4];
        if (speed <= 3.0)  return bank[5];
        return bank[6];
    }

    /** For layers that use only the lowest third of their own bandwidth: gives up flatness it
        does not need for images 90 dB down. */
    static const Kernel& forNarrowBand()
    {
        static const Kernel narrow (1.0, 9.5);
        return narrow;
    }

    const float* at (double fraction) const noexcept
    {
        return table.data() + (size_t) ((int) (fraction * steps + 0.5) * points);
    }

    /** data points at the sample of the integer position; frames are interleaved. */
    template <int channels, typename Type>
    static void read (const Type* data, const float* taps, float& left, float& right) noexcept
    {
        data -= before * channels;
        Float4 l = Float4::all (0.0f), r = l;

        for (int k = 0; k < points; k += 4)
        {
            const Float4 t = Float4::load (taps + k);
            if constexpr (channels == 2)
            {
                Float4 a, b;
                Float4::loadPairs (data + 2 * k, a, b);
                l = l + a * t;
                r = r + b * t;
            }
            else
                l = l + Float4::load (data + k) * t;
        }

        left = l.sum();
        right = channels == 2 ? r.sum() : left;
    }

private:
    explicit Kernel (double cutoff, double beta = 5.5) : table ((size_t) ((steps + 1) * points))
    {
        const double pi = 3.14159265358979323846;

        for (int s = 0; s <= steps; ++s)
        {
            double sum = 0.0;
            for (int k = 0; k < points; ++k)
            {
                const double x = k - before - (double) s / steps;
                const double w = x / (points / 2);
                const double window = std::abs (w) >= 1.0 ? 0.0 : bessel (beta * std::sqrt (1.0 - w * w)) / bessel (beta);
                const double a = pi * x * cutoff;
                // On the grid the full-band kernel is exactly 1 or 0, not 1e-17.
                const bool crossing = cutoff >= 1.0 && (s == 0 || s == steps);
                const double value = std::abs (x) < 1.0e-9 ? 1.0 : crossing ? 0.0 : window * std::sin (a) / a;
                table[(size_t) (s * points + k)] = (float) value;
                sum += value;
            }
            for (int k = 0; k < points; ++k)
                table[(size_t) (s * points + k)] /= (float) sum;
        }
    }

    static double bessel (double x)
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 30; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    std::vector<float> table;
};

} // namespace julienne
