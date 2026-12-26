/*
  ==============================================================================
    Julienne - PhaseLock.h

    The heart of every stretch of a tone: how far each bin has to turn so that a
    window goes on where the one before it left off. Shared by TonalPlayer, which
    starts anew at hits, and BedPlayer, which never does.

    Left and right are the real and imaginary input of one transform and always
    turn together, so the stereo image stays. Next to a loud bin its neighbours
    turn with it.
  ==============================================================================
*/
#pragma once

#include <algorithm>
#include <cmath>

namespace julienne
{

/** Turns the window in re, im. before: the recording one hop earlier. phase: the latest window as it was played,
    replaced by this one. room: 6 * (size / 2 + 8) floats. Returns the gain for each bin, 0..size / 2: where the
    neighbours disagree there is no tone but noise, and overlapping windows of noise come out softer by makeUp. */
inline float* lockPhases (float* re, float* im, const float* bre, const float* bim, float* phaseRe, float* phaseIm,
                          int size, float makeUp, float* room) noexcept
{
    const int half = size / 2;
    float* tre = room + 4;                          // sums, with room for two neighbours on either side
    float* tim = tre + half + 8;
    float* weight = tim + half + 8;
    float* turnRe = weight + half + 8;
    float* turnIm = turnRe + half + 8;
    float* louder = turnIm + half + 8;

    // How far each tone has to turn: the phase it was last played with against its phase one
    // hop earlier in the recording. A bin and its mirror image together give the sum over both channels.
    for (int k = 0; k <= half; ++k)
    {
        const int m = (size - k) & (size - 1);
        tre[k] = phaseRe[k] * bre[k] + phaseIm[k] * bim[k] + phaseRe[m] * bre[m] + phaseIm[m] * bim[m];
        tim[k] = phaseIm[k] * bre[k] - phaseRe[k] * bim[k] - phaseIm[m] * bre[m] + phaseRe[m] * bim[m];
    }
    for (int k = 0; k <= half; ++k)
        weight[k] = std::sqrt (tre[k] * tre[k] + tim[k] * tim[k]) + 1.0e-20f;
    for (int i = 1; i <= 2; ++i)
    {
        tre[-i] = tre[i];               tre[half + i] = tre[half - i];
        tim[-i] = -tim[i];              tim[half + i] = -tim[half - i];
        weight[-i] = weight[i];         weight[half + i] = weight[half - i];
    }

    auto around = [] (const float* x, int k) noexcept { return x[k] + 0.6f * (x[k - 1] + x[k + 1]) + 0.2f * (x[k - 2] + x[k + 2]); };

    for (int k = 0; k <= half; ++k)
    {
        // The loudest bin nearby decides.
        const float zr = around (tre, k), zi = around (tim, k), votes = around (weight, k);
        const float length = std::sqrt (zr * zr + zi * zi) + 1.0e-20f;
        louder[k] = 1.0f + makeUp * std::max (0.0f, 1.0f - length / votes);
        turnRe[k] = zr / length;
        turnIm[k] = zi / length;
    }

    for (int k = 0; k <= half; ++k)
    {
        const int m = (size - k) & (size - 1);
        const float zr = turnRe[k], zi = turnIm[k], ar = re[k], ai = im[k], mr = re[m], mi = im[m];
        re[m] = mr * zr + mi * zi;
        im[m] = mi * zr - mr * zi;
        re[k] = ar * zr - ai * zi;
        im[k] = ar * zi + ai * zr;
    }

    std::copy_n (re, size, phaseRe);
    std::copy_n (im, size, phaseIm);
    return louder;
}

} // namespace julienne
