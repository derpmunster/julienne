/*
  ==============================================================================
    Julienne - Fft.h

    Complex FFT, power-of-two sizes from 16 up, single precision.

    Stockham radix-4 with separate real and imaginary arrays: no bit reversal
    and four butterflies at a time from the first stage to the last. Keeps the
    engine free of third-party code and of its licenses. Two channels travel
    through one transform as real and imaginary part.
  ==============================================================================
*/
#pragma once

#include "Simd.h"

#include <cmath>
#include <utility>
#include <vector>

namespace julienne
{

class Fft
{
public:
    explicit Fft (int sizeToUse) : n (sizeToUse)
    {
        // Three twiddles per butterfly. The first stage reads them four butterflies at a
        // time, so there they lie in groups of four; later stages use one set per group.
        auto add = [this] (int p, int k, int len, bool imaginary)
        {
            const double angle = -2.0 * 3.14159265358979323846 * p * k / len;
            twiddle.push_back ((float) (imaginary ? std::sin (angle) : std::cos (angle)));
        };

        for (int p = 0; p < n / 4; p += 4)
            for (int k = 1; k <= 3; ++k)
                for (bool imaginary : { false, true })
                    for (int i = 0; i < 4; ++i)
                        add (p + i, k, n, imaginary);

        for (int len = n / 4; len >= 4; len /= 4)
            for (int p = 0; p < len / 4; ++p)
                for (int k = 1; k <= 3; ++k)
                    for (bool imaginary : { false, true })
                        add (p, k, len, imaginary);
    }

    int size() const noexcept { return n; }

    /** In place. scratch must hold 2 * size() floats. No scaling in either direction. */
    void forward (float* re, float* im, float* scratch) const noexcept { transform (re, im, scratch); }
    void inverse (float* re, float* im, float* scratch) const noexcept { transform (im, re, scratch); }

private:
    struct Complex4 { Float4 re, im; };

    static Complex4 turn (Complex4 x, Float4 wr, Float4 wi) noexcept
    {
        return { x.re * wr - x.im * wi, x.re * wi + x.im * wr };
    }

    /** Four radix-4 butterflies; the twiddles are left to the caller. */
    static void butterfly (const float* xr, const float* xi, int distance, Complex4 (&y)[4]) noexcept
    {
        const Complex4 a { Float4::load (xr),                Float4::load (xi) };
        const Complex4 b { Float4::load (xr + distance),     Float4::load (xi + distance) };
        const Complex4 c { Float4::load (xr + 2 * distance), Float4::load (xi + 2 * distance) };
        const Complex4 d { Float4::load (xr + 3 * distance), Float4::load (xi + 3 * distance) };

        const Complex4 s { a.re + c.re, a.im + c.im }, t { a.re - c.re, a.im - c.im };
        const Complex4 u { b.re + d.re, b.im + d.im }, v { b.re - d.re, b.im - d.im };

        y[0] = { s.re + u.re, s.im + u.im };
        y[1] = { t.re + v.im, t.im - v.re };
        y[2] = { s.re - u.re, s.im - u.im };
        y[3] = { t.re - v.im, t.im + v.re };
    }

    void transform (float* re, float* im, float* scratch) const noexcept
    {
        float* xr = re;
        float* xi = im;
        float* yr = scratch;
        float* yi = scratch + n;
        const float* w = twiddle.data();
        const int quarter = n / 4;
        Complex4 y[4];

        for (int p = 0; p < quarter; p += 4, w += 24)
        {
            butterfly (xr + p, xi + p, quarter, y);
            for (int k = 1; k < 4; ++k)
                y[k] = turn (y[k], Float4::load (w + 8 * (k - 1)), Float4::load (w + 8 * (k - 1) + 4));

            Float4::transpose (y[0].re, y[1].re, y[2].re, y[3].re);
            Float4::transpose (y[0].im, y[1].im, y[2].im, y[3].im);
            for (int k = 0; k < 4; ++k)
            {
                y[k].re.store (yr + 4 * p + 4 * k);
                y[k].im.store (yi + 4 * p + 4 * k);
            }
        }
        std::swap (xr, yr);
        std::swap (xi, yi);

        int len = quarter, stride = 4;
        for (; len >= 4; len /= 4, stride *= 4)
        {
            const int m = len / 4;
            for (int p = 0; p < m; ++p, w += 6)
            {
                Float4 wr[3], wi[3];
                for (int k = 0; k < 3; ++k)
                {
                    wr[k] = Float4::all (w[2 * k]);
                    wi[k] = Float4::all (w[2 * k + 1]);
                }

                const float* inRe = xr + stride * p;
                const float* inIm = xi + stride * p;
                float* outRe = yr + 4 * stride * p;
                float* outIm = yi + 4 * stride * p;

                for (int q = 0; q < stride; q += 4)
                {
                    butterfly (inRe + q, inIm + q, stride * m, y);
                    y[0].re.store (outRe + q);
                    y[0].im.store (outIm + q);
                    for (int k = 1; k < 4; ++k)
                    {
                        const Complex4 z = turn (y[k], wr[k - 1], wi[k - 1]);
                        z.re.store (outRe + q + k * stride);
                        z.im.store (outIm + q + k * stride);
                    }
                }
            }
            std::swap (xr, yr);
            std::swap (xi, yi);
        }

        if (len == 2)
        {
            for (int q = 0; q < stride; q += 4)
            {
                const Complex4 a { Float4::load (xr + q), Float4::load (xi + q) };
                const Complex4 b { Float4::load (xr + q + stride), Float4::load (xi + q + stride) };
                (a.re + b.re).store (yr + q);
                (a.im + b.im).store (yi + q);
                (a.re - b.re).store (yr + q + stride);
                (a.im - b.im).store (yi + q + stride);
            }
            std::swap (xr, yr);
            std::swap (xi, yi);
        }

        if (xr != re)
            for (int i = 0; i < n; i += 4)
            {
                Float4::load (xr + i).store (re + i);
                Float4::load (xi + i).store (im + i);
            }
    }

    int n;
    std::vector<float> twiddle;
};

} // namespace julienne
