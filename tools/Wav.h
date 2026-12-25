/*
  ==============================================================================
    Julienne - Wav.h

    Small WAV reader and writer for the command line tools and the tests only.
    The plugin loads files through its own loader, which also takes MP3, AIFF,
    FLAC and OGG.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

namespace julienne::tools
{

inline AudioData readWav (const std::string& path)
{
    std::FILE* f = std::fopen (path.c_str(), "rb");
    if (f == nullptr)
        throw std::runtime_error ("cannot open " + path);

    std::vector<unsigned char> d;
    unsigned char buffer[65536];
    for (size_t got; (got = std::fread (buffer, 1, sizeof buffer, f)) > 0;)
        d.insert (d.end(), buffer, buffer + got);
    std::fclose (f);

    auto u16 = [&] (size_t i) { return (unsigned) d[i] | (unsigned) d[i + 1] << 8; };
    auto u32 = [&] (size_t i) { return u16 (i) | u16 (i + 2) << 16; };

    if (d.size() < 44 || std::memcmp (d.data(), "RIFF", 4) != 0 || std::memcmp (d.data() + 8, "WAVE", 4) != 0)
        throw std::runtime_error (path + " is not a WAV file");

    AudioData a;
    unsigned format = 0, bits = 0, fileChannels = 0;

    for (size_t at = 12; at + 8 <= d.size();)
    {
        const size_t size = u32 (at + 4), body = at + 8;
        const size_t avail = std::min (size, d.size() - body);

        if (std::memcmp (d.data() + at, "fmt ", 4) == 0 && avail >= 16)
        {
            format = u16 (body);
            fileChannels = u16 (body + 2);
            a.sampleRate = u32 (body + 4);
            bits = u16 (body + 14);
            if (format == 0xfffe && avail >= 26)
                format = u16 (body + 24);
        }
        else if (std::memcmp (d.data() + at, "data", 4) == 0 && fileChannels > 0)
        {
            const size_t width = bits / 8, step = width * fileChannels;
            a.channels = fileChannels > 1 ? 2 : 1;
            a.frames = (int) (avail / step);

            for (int i = 0; i < a.frames; ++i)
                for (int c = 0; c < a.channels; ++c)
                {
                    const size_t p = body + (size_t) i * step + (size_t) c * width;
                    if (format == 1 && bits == 16)
                        a.pcm16.push_back ((int16_t) u16 (p));
                    else if (format == 1 && bits == 24)
                        a.pcmFloat.push_back ((float) ((int32_t) (u16 (p) << 8 | (unsigned) d[p + 2] << 24) / 2147483648.0));
                    else if (format == 1 && bits == 32)
                        a.pcmFloat.push_back ((float) ((int32_t) u32 (p) / 2147483648.0));
                    else if (format == 3 && bits == 32)
                    {
                        const unsigned v = u32 (p);
                        float x;
                        std::memcpy (&x, &v, 4);
                        a.pcmFloat.push_back (x);
                    }
                    else
                        throw std::runtime_error (path + ": unsupported WAV format");
                }
            return a;
        }

        at = body + size + (size & 1);
    }

    throw std::runtime_error (path + ": no audio data");
}

inline void writeWav (const std::string& path, const std::vector<float>& left, const std::vector<float>& right, int sampleRate)
{
    std::FILE* f = std::fopen (path.c_str(), "wb");
    if (f == nullptr)
        throw std::runtime_error ("cannot write " + path);

    auto put = [f] (unsigned v, int bytes) { for (int i = 0; i < bytes; ++i) std::fputc ((int) (v >> (8 * i) & 255), f); };
    const unsigned size = (unsigned) left.size() * 4;

    std::fwrite ("RIFF", 1, 4, f);       put (36 + size, 4);
    std::fwrite ("WAVEfmt ", 1, 8, f);   put (16, 4);
    put (1, 2); put (2, 2); put ((unsigned) sampleRate, 4); put ((unsigned) sampleRate * 4, 4); put (4, 2); put (16, 2);
    std::fwrite ("data", 1, 4, f);       put (size, 4);

    std::vector<int16_t> pcm (left.size() * 2);
    for (size_t i = 0; i < left.size(); ++i)
    {
        pcm[2 * i]     = (int16_t) std::lrint (std::clamp (left[i],  -1.0f, 1.0f) * 32767.0f);
        pcm[2 * i + 1] = (int16_t) std::lrint (std::clamp (right[i], -1.0f, 1.0f) * 32767.0f);
    }
    std::fwrite (pcm.data(), 2, pcm.size(), f);
    std::fclose (f);
}

} // namespace julienne::tools
