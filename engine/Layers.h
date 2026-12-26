/*
  ==============================================================================
    Julienne - Layers.h

    A drum loop is three things at once, and each of them breaks in its own way
    when it is slowed down:

      bass    everything below about 200 Hz.   Repeating a piece of it makes a flutter.
      body    ringing tones up to 8 kHz.       Same, plus it goes out of tune.
      noise   sticks, snares, hats, air.       Tones made from noise sound like water.

    So the loader splits the loop once into these three. Added together they
    are the recording again, sample for sample. Each voice then stretches the
    tones as tones (TonalPlayer) and the noise as noise (NoisePlayer).

    Each layer is cut at the hits that it takes part in. A hat leaves the bass
    note under it alone; a kick restarts the bass but not the chord on top.
    What a layer holds after its last sample before a hit is a prediction of
    how the old sound would have rung on, never the beginning of the next hit:
    that is what keeps stretched tails free of pre-echo.
  ==============================================================================
*/
#pragma once

#include "HitDetector.h"
#include "Kernel.h"

namespace julienne
{

enum class Sound : uint8_t { held, kick, pluck, drum };

/** A hit as the stretcher sees it. The noise layer restarts at every anchor. */
struct Anchor
{
    int position = 0;
    bool bass = true, body = true;     // these layers restart here too
    int beat = 0;                      // the hit that is on the beat: itself, or a stronger one right beside it
    Sound sound = Sound::held;         // what it is, going by ShortSounds
    float sure = 0.0f;                 // 0..1
};

/** One sound in one layer: from the hit that brings it in to the next one that matters there. */
struct Piece
{
    static constexpr int bands = 16;   // thirds of an octave, from 200 Hz up in the body and from 40 Hz up in the bass

    int start = 0, beat = 0;           // source samples; see Anchor
    bool restarts = true;              // false: it joins an older sound that rings on
    uint16_t fresh = 0xffff;           // the bands it brings something new to
    int length = 0;                    // how long it keeps its recorded speed in a slower song
    std::array<float, bands> fall {};  // how fast it goes on fading after that, per source sample; 0 = held.
    std::array<float, bands> most {};  // and how far at most: down to what lies underneath. Both natural log
    float hurry = 0.0f;                // and how much faster it fades the further it falls behind, per source sample

    /** What a fade of 1 per source sample comes to for a sound that has fallen `behind` by this much. */
    double fadeAfter (double behind) const noexcept { return behind * (1.0 + 0.5 * hurry * behind); }
};

struct TonalLayer
{
    static constexpr int bassFft = 256;        // 93 ms on the bass layer's 2.7 kHz grid
    static constexpr int largestFft = 2048;    // 93 ms on the body layer's 22 kHz grid, for sounds that ring long

    struct Segment
    {
        int start = 0, end = 0;        // source samples, up to the next restart of this layer
        int fftSize = 0;
        int first = 0, count = 0;      // range of stored samples, on the layer's own grid
        size_t offset = 0;
    };

    int step = 1;                      // source samples per stored sample
    int channels = 1;
    const Kernel* kernel = nullptr;    // reads between the stored samples
    float makeUp = 0.0f;               // level a stretch loses where the layer is not a clean tone
    double firstBand = 1.0;            // where Piece::fall begins, as a share of the stored rate
    std::vector<Segment> segments;
    std::vector<Piece> pieces;         // at least one per segment
    std::vector<float> data;           // interleaved

    int segmentAt (double sourcePosition) const noexcept
    {
        int g = 0;
        while (g + 1 < (int) segments.size() && sourcePosition >= segments[(size_t) g + 1].start)
            ++g;
        return g;
    }

    int pieceAt (double sourcePosition) const noexcept
    {
        int p = 0;
        while (p + 1 < (int) pieces.size() && sourcePosition >= pieces[(size_t) p + 1].start)
            ++p;
        return p;
    }

    /** Copies stored samples from..from+n of one segment, silence outside it. */
    void copy (const Segment& s, int from, int n, float* left, float* right) const noexcept
    {
        const float* source = data.data() + s.offset;
        for (int i = 0; i < n; ++i)
        {
            const int k = from + i - s.first;
            const bool inside = k >= 0 && k < s.count;
            left[i]  = inside ? source[k * channels] : 0.0f;
            right[i] = inside ? source[k * channels + channels - 1] : 0.0f;
        }
    }
};

struct NoiseLayer
{
    int channels = 1;
    int cell = 32;                     // source samples per level value: 0.7 ms
    std::vector<int16_t> flat;         // the noise with its loudness taken out, interleaved
    std::vector<float> level;          // the loudness (times the int16 scale), one run per anchor
    std::vector<int> firstLevel;       // where the run of each anchor begins, and one past the last
    std::vector<Piece> pieces;         // one per anchor
    std::vector<float> ground;         // the loudness of what lies under each of them: no sound fades below that

    /** offset = source samples after the anchor. */
    float levelAt (int anchor, double offset) const noexcept
    {
        const float* run = level.data() + firstLevel[(size_t) anchor];
        const int last = firstLevel[(size_t) anchor + 1] - firstLevel[(size_t) anchor] - 1;
        const double x = std::clamp (offset / cell, 0.0, (double) last - 0.001);
        const int i = (int) x;
        return run[i] + (run[i + 1] - run[i]) * (float) (x - i);
    }
};

/** For a loop that is one long wash, see WashPlayer. Empty for all others. */
struct Wash
{
    int cell = 1;                      // source samples per value: a third of a millisecond
    int channels = 1;
    std::vector<float> coarse;         // the recording, only good enough to compare pieces of it; interleaved
};

struct Layers
{
    std::vector<Anchor> anchors;       // the first is always the loop start
    TonalLayer bass, body;
    NoiseLayer noise;
    Wash wash;

    size_t bytes() const noexcept
    {
        return (bass.data.size() + body.data.size() + noise.level.size() + noise.ground.size() + wash.coarse.size()) * sizeof (float)
             + noise.flat.size() * sizeof (int16_t) + anchors.size() * sizeof (Anchor)
             + (bass.pieces.size() + body.pieces.size() + noise.pieces.size()) * sizeof (Piece);
    }
};

/** Runs on the loader thread. */
Layers splitLayers (const AudioData&, const std::vector<Hit>&);

} // namespace julienne
