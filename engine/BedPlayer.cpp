#include "BedPlayer.h"
#include "Fft.h"
#include "PhaseLock.h"
#include "TonalPlayer.h"

#include <bit>

namespace julienne
{

namespace
{
constexpr double pi = 3.14159265358979323846;
constexpr int noiseWindows[] { 176, 192, 256, 352, 384, 704, 768 };       // for 22, 24, 32, 44, 48, 88 and 96 kHz

int64_t wrap (int64_t i, int length) noexcept
{
    i %= length;
    return i < 0 ? i + length : i;
}

/** Within 0.05 dB, and four at a time where the compiler sees a loop. For powers that are not 0. */
inline float quickLog2 (float x) noexcept
{
    const auto bits = std::bit_cast<int32_t> (x);
    const float m = std::bit_cast<float> ((bits & 0x007fffff) | 0x3f800000);
    return (float) (bits >> 23) - 127.0f + (m - 1.0f) * (1.4232f + (m - 1.0f) * (-0.5829f + (m - 1.0f) * 0.1597f));
}

inline float quickExp2 (float x) noexcept
{
    const float y = x + 127.0f;
    const auto whole = (int32_t) y;
    const float f = y - (float) whole;
    return std::bit_cast<float> (whole << 23) * (1.0f + f * (0.6951f + f * (0.2276f + f * 0.0773f)));
}
} // namespace

struct BedPlayer::Tools
{
    explicit Tools (int windowToUse) : window (windowToUse), noise (windowToUse <= 512 ? 512 : 1024)
    {
        for (int i = 0; i < lowFft; ++i)
            tones.push_back ((float) (0.5 - 0.5 * std::cos (2.0 * pi * i / lowFft)));

        // What the windows of the bed leave to the recording while they fade in.
        for (int i = 0; i < lowFft; ++i)
        {
            double sum = 0.0;
            for (int at = i; at >= 0; at -= lowHop)
                sum += (double) tones[(size_t) at] * tones[(size_t) at] / 6.0;
            tonesLeave.push_back ((float) std::max (0.0, 1.0 - sum));
        }

        double power = 0.0;
        for (int i = 0; i < window; ++i)
        {
            noises.push_back ((float) (0.5 - 0.5 * std::cos (2.0 * pi * i / window)));
            power += noises.back() * noises.back();
        }
        for (int i = 0; i < window; ++i)
        {
            double sum = 0.0;
            for (int at = i; at >= 0; at -= window / 4)
                sum += (double) noises[(size_t) at] * noises[(size_t) at] / 1.5;
            noisesLeave.push_back ((float) std::sqrt (std::max (0.0, 1.0 - sum * sum)));     // strangers: equal power
        }
        // The mean of a logarithm lies below the mean, hence the 1.12.
        level = (float) (1.12 / std::sqrt (power) / (1.5 * noise.size()));
    }

    int window;
    Fft lows { lowFft }, noise;
    std::vector<float> tones, tonesLeave, noises, noisesLeave;
    float level;
};

const BedPlayer::Tools& BedPlayer::toolsFor (int window)
{
    static const Tools bank[] { Tools (noiseWindows[0]), Tools (noiseWindows[1]), Tools (noiseWindows[2]), Tools (noiseWindows[3]), Tools (noiseWindows[4]), Tools (noiseWindows[5]), Tools (noiseWindows[6]) };
    for (const Tools& t : bank)
        if (window == t.window)
            return t;
    return bank[4];
}

int BedPlayer::windowFor (double sampleRate) noexcept
{
    return *std::min_element (std::begin (noiseWindows), std::end (noiseWindows), [&] (int a, int b) { return std::abs (a - 0.008 * sampleRate) < std::abs (b - 0.008 * sampleRate); });
}

void BedPlayer::prepare()
{
    toolsFor (0);                           // built here, never on the audio thread
    lows.assign ((size_t) lowRing * 2, 0.0f);
    highs.assign ((size_t) highRing * 2, 0.0f);
    phaseRe.assign ((size_t) lowFft, 0.0f);
    phaseIm.assign ((size_t) lowFft, 0.0f);
    history.assign ((size_t) (memory * 4 * kept), 0.0f);
    white.assign ((size_t) longestWindow * 2, 0.0f);
    for (std::vector<float>& l : logs)
        l.assign ((size_t) longestWindow + 2, 0.0f);
}

/** Even is enough: every bin adds up hundreds of them. */
float BedPlayer::random() noexcept
{
    seed = seed * 1664525u + 1013904223u;
    return (float) ((int32_t) seed) * (1.7320508f / 2147483648.0f);
}

void BedPlayer::clear (std::vector<float>& ring, int64_t& cleared, int64_t to) noexcept
{
    const int size = (int) ring.size() / 2;
    for (; cleared < to; ++cleared)
    {
        const size_t i = (size_t) (cleared & (size - 1));
        ring[i] = ring[i + (size_t) size] = 0.0f;
    }
}

void BedPlayer::depart (const Bed& b, double position, int fromToUse, int lengthToUse, TonalWorkspace& space) noexcept
{
    bed = &b;
    tools = &toolsFor (b.window);
    from = fromToUse;
    length = std::max (1, lengthToUse);
    stream = position;
    seed = (uint32_t) (int64_t) position * 2654435761u + 12345u;
    windows = joining = 0;

    // Up to here the recording. It goes into the rings once, fading out under the windows to come.
    const int channels = b.channels;
    lowCentre = (int64_t) std::floor (stream / b.step) + lowFft / 2 - lowHop;
    const int64_t lowFirst = lowCentre + lowHop - lowFft / 2;
    lowClear = lowFirst + lowFft;
    for (int64_t i = lowFirst - Kernel::points; i < lowClear; ++i)
    {
        const size_t k = (size_t) wrap (i, b.lowFrames) * (size_t) channels, at = (size_t) (i & (lowRing - 1));
        const float g = i < lowFirst ? 1.0f : tools->tonesLeave[(size_t) (i - lowFirst)];
        lows[at] = b.low[k] * g;
        lows[at + lowRing] = b.low[k + (size_t) channels - 1] * g;
    }
    transform (lowCentre, phaseRe.data(), phaseIm.data(), space);

    startNoise (position);
}

/** The recording from `position` at once, fading out under the windows to come. */
void BedPlayer::startNoise (double position) noexcept
{
    const int channels = bed->channels;
    measured[0] = measured[1] = none;
    noiseStart = (int64_t) std::floor (stream);
    const int64_t ahead = (int64_t) std::floor (position) - noiseStart;
    noiseClear = noiseStart + tools->window;
    for (int64_t i = noiseStart - Kernel::points; i < noiseClear; ++i)
    {
        const size_t k = (size_t) wrap (i + ahead, bed->frames) * (size_t) channels, at = (size_t) (i & (highRing - 1));
        const float g = i < noiseStart ? 1.0f : tools->noisesLeave[(size_t) (i - noiseStart)];
        highs[at] = bed->high[k] * g;
        highs[at + highRing] = bed->high[k + (size_t) channels - 1] * g;
    }
    for (int i = 0; i < 2 * tools->window; ++i)
        white[(size_t) i] = random();
}

float* BedPlayer::remembered (int64_t centre) noexcept
{
    return history.data() + (size_t) (((centre + (int64_t (1) << 40)) / lowHop) % memory) * 4 * kept;
}

bool BedPlayer::follow (const BedPlayer& before, double position, TonalWorkspace& space) noexcept
{
    if (before.bed == nullptr || before.windows < memory)
        return false;
    *this = before;                         // into memory that is there already

    // The other one has looked ahead, to where its own slice ended. Those windows are taken back.
    const auto now = (int64_t) std::floor (stream / bed->step);
    while (lowCentre > now)
        lowCentre -= lowHop;
    const int64_t from = now - Kernel::points;
    lowClear = from;
    clear (lows, lowClear, from + lowRing);
    lowClear = lowCentre + lowFft / 2;

    float* re = space.now.data();
    float* im = re + lowFft;
    for (int64_t centre = lowCentre; centre + lowFft / 2 > from; centre -= lowHop)
    {
        const float* played = remembered (centre);
        std::fill (re, re + lowFft, 0.0f);
        std::fill (im, im + lowFft, 0.0f);
        std::copy_n (played, kept, re);
        std::copy_n (played + kept, kept, im);
        std::copy_n (played + 2 * kept, kept, re + lowFft - kept);
        std::copy_n (played + 3 * kept, kept, im + lowFft - kept);
        if (centre == lowCentre)
        {
            std::copy_n (re, lowFft, phaseRe.data());
            std::copy_n (im, lowFft, phaseIm.data());
        }
        addWindow (centre, re, im, space);
    }

    startNoise (position);
    joining = joinLength;
    return true;
}

void BedPlayer::transform (int64_t centre, float* re, float* im, TonalWorkspace& space) const noexcept
{
    const int channels = bed->channels;
    int64_t at = wrap (centre - lowFft / 2, bed->lowFrames);
    for (int i = 0; i < lowFft; ++i)
    {
        const float* x = bed->low.data() + at * channels;
        re[i] = x[0] * tools->tones[(size_t) i];
        im[i] = x[channels - 1] * tools->tones[(size_t) i];
        if (++at == bed->lowFrames)
            at = 0;
    }
    tools->lows.forward (re, im, space.scratch.data());
}

void BedPlayer::addTones (int64_t centre, int64_t source, TonalWorkspace& space) noexcept
{
    float* re = space.now.data();
    float* im = re + lowFft;
    float* bre = space.before.data();
    float* bim = bre + lowFft;
    transform (source, re, im, space);
    transform (source - lowHop, bre, bim, space);
    lockPhases (re, im, bre, bim, phaseRe.data(), phaseIm.data(), lowFft, 0.0f, space.turn.data());

    float* played = remembered (centre);
    std::copy_n (re, kept, played);
    std::copy_n (im, kept, played + kept);
    std::copy_n (re + lowFft - kept, kept, played + 2 * kept);
    std::copy_n (im + lowFft - kept, kept, played + 3 * kept);
    windows = std::min (windows + 1, memory);

    clear (lows, lowClear, centre + lowFft / 2);
    addWindow (centre, re, im, space);
}

void BedPlayer::addWindow (int64_t centre, float* re, float* im, TonalWorkspace& space) noexcept
{
    tools->lows.inverse (re, im, space.scratch.data());
    const int64_t first = centre - lowFft / 2;
    for (int i = 0; i < lowFft; ++i)
    {
        const size_t at = (size_t) ((first + i) & (lowRing - 1));
        const float w = tools->tones[(size_t) i] * (float) (1.0 / (6.0 * lowFft));
        lows[at] += re[i] * w;
        lows[at + lowRing] += im[i] * w;
    }
}

/** The logarithm of each bin's magnitude at one place in the recording, a quarter window apart: middle, then sides. */
void BedPlayer::measure (int64_t frame, float* out, TonalWorkspace& space) const noexcept
{
    const int size = tools->noise.size(), channels = bed->channels;
    float* re = space.now.data();
    float* im = re + size;
    int64_t at = wrap (frame * (tools->window / 4), bed->frames);
    for (int i = 0; i < tools->window; ++i)
    {
        const float *x = bed->high.data() + at * channels, w = tools->noises[(size_t) i];
        re[i] = (x[0] + x[channels - 1]) * w;
        im[i] = (x[0] - x[channels - 1]) * w;
        if (++at == bed->frames)
            at = 0;
    }
    std::fill (re + tools->window, re + size, 0.0f);
    std::fill (im + tools->window, im + size, 0.0f);
    tools->noise.forward (re, im, space.scratch.data());

    // A bin and its mirror image hold the spectra of both.
    for (int k = 0; k <= size / 2; ++k)
    {
        const int m = (size - k) & (size - 1);
        const float a = re[k] + re[m], b = im[k] - im[m], c = im[k] + im[m], d = re[m] - re[k];
        out[k] = 0.5f * quickLog2 (0.125f * (a * a + b * b) + 1.0e-14f);
        out[size / 2 + 1 + k] = 0.5f * quickLog2 (0.125f * (c * c + d * d) + 1.0e-14f);
    }
}

/** source: the middle of the window. */
void BedPlayer::addNoise (double source, TonalWorkspace& space) noexcept
{
    const int window = tools->window, hop = window / 4, size = tools->noise.size(), bins = size / 2 + 1;

    double at = source - from;
    at = from + at - std::floor (at / length) * length;
    const double place = (at - 0.5 * window) / hop;
    const int64_t frame = (int64_t) std::floor (place);
    const float share = (float) (place - (double) frame);
    if (measured[1] == frame)
    {
        std::swap (logs[0], logs[1]);
        std::swap (measured[0], measured[1]);
    }
    for (int i = 0; i < 2; ++i)
        if (measured[i] != frame + i)
        {
            measure (frame + i, logs[i].data(), space);
            measured[i] = frame + i;
        }

    float* re = space.now.data();
    float* im = re + size;
    for (int i = 0; i < window; ++i)
    {
        re[i] = white[(size_t) i] * tools->noises[(size_t) i];
        im[i] = white[(size_t) (window + i)] * tools->noises[(size_t) i];
    }
    std::fill (re + window, re + size, 0.0f);
    std::fill (im + window, im + size, 0.0f);
    tools->noise.forward (re, im, space.scratch.data());

    // The middle is in the real part and the sides in the imaginary one, each with a loudness of its own.
    const float *a = logs[0].data(), *b = logs[1].data();
    float* loud = space.before.data();
    for (int k = 0; k < 2 * bins; ++k)
        loud[k] = quickExp2 (a[k] + share * (b[k] - a[k]));
    for (int k = 0; k < bins; ++k)
    {
        const int m = (size - k) & (size - 1);
        const float middle = loud[k], sides = loud[bins + k];
        const float sum = 0.5f * (middle + sides), difference = 0.5f * (middle - sides);
        const float xr = re[k], xi = im[k], yr = re[m], yi = im[m];
        re[k] = sum * xr + difference * yr;
        im[k] = sum * xi - difference * yi;
        if (m != k)
        {
            re[m] = sum * yr + difference * xr;
            im[m] = sum * yi - difference * xi;
        }
    }
    tools->noise.inverse (re, im, space.scratch.data());

    clear (highs, noiseClear, noiseStart + window);
    for (int i = 0; i < window; ++i)
    {
        const size_t to = (size_t) ((noiseStart + i) & (highRing - 1));
        const float w = tools->noises[(size_t) i] * tools->level * 0.70710678f;
        highs[to] += (re[i] + im[i]) * w;
        highs[to + highRing] += (re[i] - im[i]) * w;
    }

    noiseStart += hop;
    for (int c = 0; c < 2; ++c)
    {
        float* w = white.data() + c * window;
        std::copy (w + hop, w + window, w);
        for (int i = window - hop; i < window; ++i)
            w[i] = random();
    }
}

void BedPlayer::render (float* left, float* right, int n, const Clock& clock, double end, float gain, float gainStep, TonalWorkspace& space) noexcept
{
    const double needed = stream + n * clock.step + Kernel::points;
    while ((double) (lowCentre + lowHop - lowFft / 2) * bed->step <= needed + Kernel::points * bed->step)
    {
        lowCentre += lowHop;
        double source = std::min (clock.after ((double) lowCentre * bed->step - stream), end - 0.25 * lowFft * bed->step) - from;
        source = from + source - std::floor (source / length) * length;
        addTones (lowCentre, std::llround (source / bed->step), space);
    }
    while ((double) noiseStart <= needed)
        addNoise (std::min (clock.after ((double) noiseStart + 0.5 * tools->window - stream), end - 0.5 * tools->window), space);

    const Kernel& forLows = Kernel::forNarrowBand();
    const Kernel& forHighs = Kernel::forSpeed (clock.step);
    auto read = [] (const std::vector<float>& ring, int size, double position, const Kernel& kernel, float& l, float& r) noexcept
    {
        const auto at = (int64_t) std::floor (position);
        const float* taps = kernel.at (position - (double) at);
        const int first = (int) ((at - Kernel::before) & (size - 1));
        float unused;
        if (first + Kernel::points <= size)
        {
            Kernel::read<1> (ring.data() + first + Kernel::before, taps, l, unused);
            Kernel::read<1> (ring.data() + size + first + Kernel::before, taps, r, unused);
            return;
        }
        l = r = 0.0f;
        for (int k = 0; k < Kernel::points; ++k)
        {
            const size_t i = (size_t) ((first + k) & (size - 1));
            l += taps[k] * ring[i];
            r += taps[k] * ring[i + (size_t) size];
        }
    };

    for (int i = 0; i < n; ++i, stream += clock.step, gain += gainStep)
    {
        float l, r, a, b;
        read (lows, lowRing, stream / bed->step, forLows, l, r);
        read (highs, highRing, stream, forHighs, a, b);
        if (joining > 0)
        {
            const float in = 1.0f - (float) joining-- / (float) joinLength;
            l *= in;
            r *= in;
        }
        left[i] += (l + a) * gain;
        right[i] += (r + b) * gain;
    }
}

//==============================================================================
Bed makeBed (const AudioData& audio)
{
    const double octaves = std::exp2 (std::round (std::log2 (audio.sampleRate / 44100.0)));
    auto scaled = [octaves] (int samples) { return std::max (1, (int) std::lround (samples * octaves)); };

    Bed out;
    out.step = scaled (6);
    out.channels = audio.channels;
    out.frames = audio.frames;
    out.lowFrames = (audio.frames + out.step - 1) / out.step;
    out.window = BedPlayer::windowFor (audio.sampleRate);
    out.low.resize ((size_t) out.lowFrames * (size_t) out.channels);
    out.high.resize ((size_t) out.frames * (size_t) out.channels);

    const int half = scaled (96), channels = out.channels, frames = out.frames;
    std::vector<float> taps ((size_t) (2 * half + 1));
    double sum = 0.0;
    for (int i = -half; i <= half; ++i)
    {
        const double a = 2.0 * pi * 1200.0 / audio.sampleRate * i;
        const double t = (0.5 + 0.5 * std::cos (pi * i / (half + 1))) * (i == 0 ? 1.0 : std::sin (a) / a);
        taps[(size_t) (i + half)] = (float) t;
        sum += t;
    }
    for (float& t : taps)
        t /= (float) sum;

    // The loop goes round, so before its beginning comes its end.
    std::vector<float> line ((size_t) (frames + 2 * half + 1));
    const Kernel& kernel = Kernel::forNarrowBand();
    for (int c = 0; c < channels; ++c)
    {
        for (int i = 0; i < (int) line.size(); ++i)
            line[(size_t) i] = audio.at (c, (int) wrap (i - half, frames));
        for (int i = 0; i < out.lowFrames; ++i)
        {
            const float* x = line.data() + i * out.step;
            float y = 0.0f;
            for (int k = 0; k <= 2 * half; ++k)
                y += taps[(size_t) k] * x[k];
            out.low[(size_t) (i * channels + c)] = y;
        }
        for (int i = 0; i < frames; ++i)
        {
            const int at = i / out.step - Kernel::before;
            const float* t = kernel.at ((double) (i % out.step) / out.step);
            float y = 0.0f;
            for (int k = 0; k < Kernel::points; ++k)
                y += t[k] * out.low[(size_t) (wrap (at + k, out.lowFrames) * channels + c)];
            out.high[(size_t) (i * channels + c)] = audio.at (c, i) - y;
        }
    }
    return out;
}

} // namespace julienne
