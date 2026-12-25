/*
  ==============================================================================
    Julienne - AudioData.h

    The loaded loop. One buffer, filled once by the loader thread and read-only
    from then on; every slice and every voice is a pair of positions into it.

    16-bit files stay 16-bit in memory (half the RAM of float), anything finer
    is kept as float.
  ==============================================================================
*/
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace julienne
{

struct AudioData
{
    double sampleRate = 44100.0;
    int channels = 1;              // 1 or 2
    int frames = 0;

    std::vector<int16_t> pcm16;    // interleaved; one of the two is filled
    std::vector<float> pcmFloat;

    bool is16Bit() const noexcept { return ! pcm16.empty(); }

    /** Nominal full scale is 1. Reads outside the loop are silent. */
    float at (int channel, int frame) const noexcept
    {
        if (frame < 0 || frame >= frames)
            return 0.0f;

        const size_t i = (size_t) frame * (size_t) channels + (size_t) std::min (channel, channels - 1);
        return is16Bit() ? (float) pcm16[i] * (1.0f / 32768.0f) : pcmFloat[i];
    }

    size_t bytes() const noexcept { return pcm16.size() * 2 + pcmFloat.size() * 4; }
};

} // namespace julienne
