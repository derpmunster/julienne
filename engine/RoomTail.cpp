#include "RoomTail.h"
#include "Layers.h"

namespace julienne
{

namespace
{

/** Everything the sound does by itself: each sample as a sum of the last few, plus something new. */
struct Colour
{
    std::vector<float> from;           // weights of the last samples, the oldest first
    double fresh = 0.0;                // how loud the new part is

    Colour (const std::vector<float>& sound, int order) : from ((size_t) order)
    {
        const int n = (int) sound.size();
        std::vector<double> x ((size_t) n), r ((size_t) order + 1);
        double energy = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (6.283185307179586 * (i + 1) / (n + 1));
            x[(size_t) i] = sound[(size_t) i] * w;
            energy += w * w;
        }
        for (int lag = 0; lag <= order; ++lag)
        {
            double sum = 0.0;
            const double *a = x.data(), *b = x.data() + lag;
            for (int i = 0; i < n - lag; ++i)
                sum += a[i] * b[i];
            r[(size_t) lag] = sum;
        }
        r[0] = r[0] * (1.0 + 1.0e-7) + 1.0e-12;

        // Levinson and Durbin. What it finds always dies away.
        std::vector<double> a ((size_t) order + 1), old (a.size());
        double error = r[0];
        for (int i = 1; i <= order; ++i)
        {
            double sum = r[(size_t) i];
            for (int k = 1; k < i; ++k)
                sum -= a[(size_t) k] * r[(size_t) (i - k)];
            const double reflect = sum / error;
            std::copy (a.begin(), a.begin() + i, old.begin());
            for (int k = 1; k < i; ++k)
                a[(size_t) k] = old[(size_t) k] - reflect * old[(size_t) (i - k)];
            a[(size_t) i] = reflect;
            error *= 1.0 - reflect * reflect;
        }
        for (int k = 1; k <= order; ++k)
            from[(size_t) (order - k)] = (float) a[(size_t) k];
        fresh = std::sqrt (error / energy);
    }
};

struct Noise
{
    uint32_t state;
    float next() noexcept
    {
        float sum = 0.0f;
        for (int i = 0; i < 4; ++i)
        {
            state = state * 1664525u + 1013904223u;
            sum += (float) (state >> 8) * (1.0f / 8388608.0f) - 1.0f;
        }
        return sum * 0.8660254f;       // variance 1
    }
};

} // namespace

RoomTails makeRoomTails (const AudioData& audio, const std::vector<Anchor>& anchors)
{
    const double ms = audio.sampleRate * 0.001;
    const int order = std::clamp ((int) (8.4 * ms), 32, 800);
    const int channels = audio.channels;

    // New noise a little softer than what was there: so it dies away, late and slowly, instead of standing still.
    constexpr float softer = 0.7f;

    RoomTails out;
    out.channels = channels;
    std::vector<int> cuts;
    for (const Anchor& a : anchors)
        if (a.stroke || cuts.empty())
            cuts.push_back (a.position);
    cuts.push_back (audio.frames);

    std::vector<float> line;
    for (size_t c = 0; c + 1 < cuts.size(); ++c)
    {
        RoomTails::Gap gap;
        gap.start = cuts[c];
        gap.next = cuts[c + 1];
        const int room = gap.next - gap.start;
        gap.split = gap.start + (int) (0.9 * room);
        gap.count = (int) std::min (1.1 * room + 10.0 * ms, 450.0 * ms);       // enough for half the tempo
        gap.offset = out.data.size();
        out.data.resize (out.data.size() + (size_t) (2 * gap.count * channels));

        // The colour of the last 90 ms without the attack, but never of less than what it takes.
        const int least = 3 * order, most = std::max (least, (int) (90.0 * ms));
        const int before = std::clamp (gap.split - gap.start - (int) (12.0 * ms), least, most);
        const int after = std::clamp (gap.next - gap.split, least, most);

        // Middle and sides apart, or a deep drum in the middle would begin to wander.
        for (int side = 0; side < channels; ++side)
        {
            auto recorded = [&] (int i)
            {
                return channels == 1 ? audio.at (0, i) : 0.5f * (side == 0 ? audio.at (0, i) + audio.at (1, i) : audio.at (0, i) - audio.at (1, i));
            };
            for (const bool backward : { false, true })
            {
                std::vector<float> sound ((size_t) (backward ? after : before));
                for (int i = 0; i < (int) sound.size(); ++i)
                    sound[(size_t) i] = recorded (backward ? gap.next - 1 - i : gap.split - before + i);
                const Colour colour (sound, order);

                // Goes on from the samples right beside the split.
                line.resize ((size_t) (order + gap.count));
                for (int i = 0; i < order; ++i)
                {
                    const int at = backward ? gap.split + order - 1 - i : gap.split - order + i;
                    line[(size_t) i] = backward && at >= gap.next ? 0.0f : recorded (at);
                }
                Noise noise { (uint32_t) gap.start * 2654435761u + (backward ? 77u : 7u) + (uint32_t) side };
                const float fresh = softer * (float) colour.fresh;
                const float* from = colour.from.data();
                float* to = out.data.data() + gap.offset + (backward ? gap.count * channels : 0);
                for (int i = 0; i < gap.count; ++i)
                {
                    const float* last = line.data() + i;
                    float sum = fresh * noise.next();
                    for (int k = 0; k < order; ++k)
                        sum += from[k] * last[k];
                    line[(size_t) (order + i)] = sum;

                    // The last fifth lets go of it, in case the song is slower still.
                    const float x = 5.0f * (1.0f - (float) i / (float) gap.count), y = x < 1.0f ? sum * x : sum;
                    if (side == 0)
                        for (int k = 0; k < channels; ++k)
                            to[i * channels + k] = y;
                    else
                    {
                        to[i * channels] += y;
                        to[i * channels + 1] -= y;
                    }
                }
            }
        }
        out.gaps.push_back (gap);
    }
    return out;
}

} // namespace julienne
