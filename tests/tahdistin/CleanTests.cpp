/*
  ==============================================================================
    Tahdistin - CleanTests.cpp

    Dirties clean takes on purpose and measures how much of the dirt goes, and
    how much of the guitar goes with it.

      tahdistin_clean_tests                       the promises
      tahdistin_clean_tests in.wav out.wav [noise clicks peaks]     0 to 100, to listen
  ==============================================================================
*/
#include "../Check.h"

#include "../../tahdistin/Clean.h"
#include "../../tools/Wav.h"
#include "../guitar/MadeUp.h"

#include <random>

using namespace julienne;
using namespace julienne::tests;
using clean::cleaned;

namespace
{

AudioData floats (const AudioData& a)
{
    return cleaned (a, {});
}

double level (const AudioData& a, double from = 0.0, double to = 1.0e9)
{
    double sum = 0.0;
    int n = 0;
    for (int i = (int) std::min ((double) a.frames, from * a.sampleRate); i < a.frames && i < to * a.sampleRate; ++i, ++n)
        sum += (double) a.at (0, i) * a.at (0, i);
    return 10.0 * std::log10 (sum / std::max (1, n) + 1.0e-14);
}

AudioData minus (AudioData a, const AudioData& b)
{
    for (size_t i = 0; i < a.pcmFloat.size(); ++i)
        a.pcmFloat[i] -= b.pcmFloat[i];
    return a;
}

/** The take with a second of nothing before it, as recordings have. */
AudioData withLeadIn (const AudioData& take)
{
    AudioData a = floats (take);
    a.pcmFloat.insert (a.pcmFloat.begin(), (size_t) a.sampleRate * (size_t) a.channels, 0.0f);
    a.frames += (int) a.sampleRate;
    return a;
}

AudioData guitar (int which)
{
    const auto all = patterns (false);
    return withLeadIn (makeUp (all[(size_t) which], all[(size_t) which].slow, 7u + (unsigned) which).audio);
}

AudioData hiss (const AudioData& like, double dB, unsigned seed, bool coloured)
{
    AudioData n = like;
    std::mt19937 random (seed);
    std::normal_distribution<float> normal;
    float last = 0.0f;
    for (float& x : n.pcmFloat)
        x = last = coloured ? 0.85f * last + normal (random) : normal (random);
    const float gain = (float) std::pow (10.0, (dB - level (n)) / 20.0);
    for (float& x : n.pcmFloat)
        x *= gain;
    return n;
}

AudioData plus (AudioData a, const AudioData& b)
{
    for (size_t i = 0; i < a.pcmFloat.size(); ++i)
        a.pcmFloat[i] += b.pcmFloat[i];
    return a;
}

void noise()
{
    std::puts ("Steady noise");
    for (const int which : { 1, 5, 6 })
    {
        const AudioData take = guitar (which);
        const double loud = level (take, 1.0);
        for (const bool coloured : { false, true })
        {
            const AudioData dirt = hiss (take, loud - 32.0, 3, coloured), dirty = plus (take, dirt);
            const AudioData out = cleaned (dirty, { 1.0f, 0.0f, 0.0f });
            const double before = level (dirty, 0.1, 0.9), after = level (out, 0.1, 0.9);
            const double off = level (minus (out, take), 1.0) - loud, was = level (dirt, 1.0) - loud;
            check (before - after > 20.0 && off < was, "%s, %s: %.0f dB quieter before the first strum, and in all %.1f dB from the clean take instead of %.1f",
                   patterns (false)[(size_t) which].name, coloured ? "rumbling" : "hissing", before - after, off, was);
        }
    }
    const AudioData take = guitar (0);
    const double loud = level (take, 1.0);
    const AudioData dirty = plus (take, hiss (take, loud - 25.0, 4, false));
    const AudioData half = cleaned (dirty, { 0.5f, 0.0f, 0.0f }), shown = cleaned (dirty, { 1.0f, 0.0f, 0.0f }, { 2000, (int) (0.9 * take.sampleRate) });
    check (std::abs (level (dirty, 0.1, 0.9) - level (half, 0.1, 0.9) - 15.0) < 4.0, "half way it is %.0f dB quieter", level (dirty, 0.1, 0.9) - level (half, 0.1, 0.9));
    check (level (dirty, 0.1, 0.9) - level (shown, 0.1, 0.9) > 24.0 && level (minus (shown, take), 1.0) < loud - 25.0, "with a place shown to it: %.0f dB quieter, %.1f dB from the clean take instead of -25",
           level (dirty, 0.1, 0.9) - level (shown, 0.1, 0.9), level (minus (shown, take), 1.0) - loud);

    const AudioData untouched = cleaned (take, { 1.0f, 0.0f, 0.0f });
    check (level (minus (untouched, take)) < loud - 30.0, "a take without noise changes by %.0f dB", level (minus (untouched, take)) - loud);
}

void hum()
{
    std::puts ("Hum");
    for (const int mains : { 50, 60 })
    {
        const AudioData take = guitar (mains == 50 ? 1 : 5);
        const double loud = level (take, 1.0);
        AudioData dirt = take;
        for (int i = 0; i < dirt.frames; ++i)
        {
            double x = 0.0;
            for (const auto& [h, g] : { std::pair { 1, 1.0 }, { 2, 0.7 }, { 3, 0.5 }, { 5, 0.3 }, { 7, 0.2 } })
                x += g * std::sin (6.283185307 * h * (mains + 0.03) * i / take.sampleRate + h);
            for (int c = 0; c < dirt.channels; ++c)
                dirt.pcmFloat[(size_t) (i * dirt.channels + c)] = (float) x;
        }
        const float gain = (float) std::pow (10.0, (loud - 24.0 - level (dirt)) / 20.0);
        for (float& x : dirt.pcmFloat)
            x *= gain;
        clean::Report r;
        const AudioData dirty = plus (take, dirt), out = cleaned (dirty, { 1.0f, 0.0f, 0.0f }, {}, &r);
        check (r.humHz == mains && level (dirty, 0.1, 0.9) - level (out, 0.1, 0.9) > 15.0 && level (minus (out, take), 1.0) - loud < -28.0,
               "%d Hz is found (%d): %.0f dB quieter in the gap, %.1f dB from the clean take instead of -24", mains, r.humHz,
               level (dirty, 0.1, 0.9) - level (out, 0.1, 0.9), level (minus (out, take), 1.0) - loud);
    }
    int wrong = 0;
    for (int which = 0; which < 6; ++which)
    {
        clean::Report r;
        const AudioData take = guitar (which);
        cleaned (plus (take, hiss (take, -60.0, 9, false)), { 1.0f, 0.0f, 0.0f }, {}, &r);
        wrong += r.humHz != 0;
    }
    check (wrong == 0, "none is found in %d of 6 takes without it", 6 - wrong);
}

void clicks()
{
    std::puts ("Clicks");
    for (const int which : { 1, 6 })
    {
        const AudioData take = plus (guitar (which), hiss (guitar (which), -70.0, 1, false));
        clean::Report r;
        const AudioData same = cleaned (take, { 0.0f, 0.6f, 0.0f }, {}, &r);
        const double loud = level (take, 1.0);
        check (r.clicks <= 3 && level (minus (same, take)) < loud - 40.0, "%s: %d strokes are taken for clicks, the take changes by %.0f dB", patterns (false)[(size_t) which].name, r.clicks, level (minus (same, take)) - loud);

        AudioData dirty = take;
        std::mt19937 random (5);
        std::vector<int> at;
        for (int i = (int) (1.37 * take.sampleRate); i < take.frames - 4000; i += (int) (0.43 * take.sampleRate) + (int) (random() % 7000))
        {
            at.push_back (i);
            const int length = 2 + (int) (random() % 25);
            for (int k = 0; k < length; ++k)
                for (int c = 0; c < take.channels; ++c)
                    dirty.pcmFloat[(size_t) ((i + k) * take.channels + c)] += ((int) (random() % 2) * 2 - 1) * 0.35f * (1.0f - (float) k / (float) length);
        }
        const AudioData out = cleaned (dirty, { 0.0f, 0.6f, 0.0f }, {}, &r);
        const double was = level (minus (dirty, take), 1.0) - loud, now = level (minus (out, take), 1.0) - loud;
        int gone = 0;
        for (const int i : at)
        {
            double a = 0.0, b = 0.0;
            for (int k = -3; k < 30; ++k)
            {
                a += std::pow (dirty.at (0, i + k) - take.at (0, i + k), 2.0);
                b += std::pow (out.at (0, i + k) - take.at (0, i + k), 2.0);
            }
            gone += b < 0.25 * a;
        }
        check (gone >= (int) (0.8 * (double) at.size()), "%d of %d clicks are at least 6 dB softer, %.1f dB from the clean take instead of %.1f", gone, (int) at.size(), now, was);
    }
}

void peaks()
{
    std::puts ("Peaks");
    const AudioData take = guitar (6);
    AudioData dirty = take;
    const int from = (int) (4.0 * take.sampleRate), to = (int) (4.4 * take.sampleRate);
    for (int i = from * take.channels; i < to * take.channels; ++i)
        dirty.pcmFloat[(size_t) i] *= 3.0f;
    const AudioData out = cleaned (dirty, { 0.0f, 0.0f, 1.0f });
    auto top = [] (const AudioData& a, double f, double t) { float m = 0.0f; for (int i = (int) (f * a.sampleRate); i < (int) (t * a.sampleRate) && i < a.frames; ++i) m = std::max (m, std::abs (a.at (0, i))); return m; };
    check (top (dirty, 4.0, 4.4) > 2.0f * top (out, 4.0, 4.4) && top (out, 4.0, 4.4) < 1.1f * top (take, 1.0, 30.0), "a stroke three times too loud comes down from %.2f to %.2f, the loudest other one is at %.2f",
           top (dirty, 4.0, 4.4), top (out, 4.0, 4.4), top (take, 1.0, 30.0));
}

} // namespace

int main (int count, char** arguments)
{
    if (count > 2)
    {
        auto amount = [&] (int i) { return count > i ? (float) std::atof (arguments[i]) / 100.0f : 0.0f; };
        clean::Report r;
        const AudioData in = tools::readWav (arguments[1]), out = cleaned (in, { amount (3), amount (4), amount (5) }, {}, &r);
        std::vector<float> left, right;
        for (int i = 0; i < out.frames; ++i)
        {
            left.push_back (out.at (0, i));
            right.push_back (out.at (1, i));
        }
        tools::writeWav (arguments[2], left, right, (int) out.sampleRate);
        std::printf ("%d clicks, hum %d Hz, noise at %.0f dB, changed by %.0f dB\n", r.clicks, r.humHz, r.noiseLevel, level (minus (out, floats (in))) - level (in));
        return 0;
    }
    noise();
    hum();
    clicks();
    peaks();
    std::printf (failures ? "%d FAILED\n" : "All passed\n", failures);
    return failures != 0;
}
