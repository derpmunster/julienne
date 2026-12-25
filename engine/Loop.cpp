#include "Loop.h"

namespace julienne
{

int beatsIn (int frames, double sampleRate, double bpm) noexcept
{
    return std::max (1, (int) std::lround (frames / sampleRate * bpm / 60.0));
}

namespace
{

/** The strongest cuts, when there are more than fit on the keys. */
void keepStrongest (std::vector<int>& cuts, const std::vector<Hit>& hits)
{
    if ((int) cuts.size() <= mostSlices)
        return;

    std::vector<Hit> found;
    for (const Hit& h : hits)
        if (std::binary_search (cuts.begin() + 1, cuts.end(), h.position))
            found.push_back (h);
    std::sort (found.begin(), found.end(), [] (const Hit& a, const Hit& b)
    {
        return a.strength != b.strength ? a.strength > b.strength : a.position < b.position;
    });

    cuts.resize (1);                    // the start of the loop always stays
    for (int i = 0; i < mostSlices - 1; ++i)
        cuts.push_back (found[(size_t) i].position);
    std::sort (cuts.begin(), cuts.end());
}

} // namespace

std::shared_ptr<const Loop> makeLoop (std::shared_ptr<const Sample> sample, int recorded, double bpm, float sensitivity)
{
    auto loop = std::make_shared<Loop>();
    const AudioData& audio = sample->audio;
    const double framesPerBeat = audio.sampleRate * 60.0 / bpm;

    loop->bpm = bpm;
    loop->beats = beatsIn (recorded, audio.sampleRate, bpm);
    loop->length = std::min (audio.frames, (int) std::lround (loop->beats * framesPerBeat));
    loop->sensitivity = sensitivity;

    // A hit right at the start belongs to the first slice, and what rings on after the last beat is no slice.
    const int nearest = (int) (0.02 * audio.sampleRate);
    std::vector<int> cuts = pickSlices (sample->hits, sensitivity);
    std::erase_if (cuts, [&] (int c) { return c != 0 && (c < nearest || c > loop->length - nearest); });
    keepStrongest (cuts, sample->hits);

    double previous = -1.0;
    for (size_t i = 0; i < cuts.size(); ++i)
    {
        Slice s;
        s.start = cuts[i];
        s.end = i + 1 < cuts.size() ? cuts[i + 1] : loop->length;

        // Close to a 1/16 line the note goes on the line, unless a flam has taken it already.
        // The cut itself stays on the hit.
        s.beat = s.start / framesPerBeat;
        const double line = std::round (s.beat * 4.0) / 4.0;
        if (std::abs (line - s.beat) * 60.0 / bpm <= 0.015 && line > previous + 0.01 && line < loop->beats)
            s.beat = line;
        previous = s.beat;
        loop->slices.push_back (s);
    }

    loop->sample = std::move (sample);
    return loop;
}

Slice onKey (const Loop& loop, int key) noexcept
{
    if (key == wholeLoopKey)
        return { 0, loop.length, 0.0 };

    const int i = key - firstSliceKey;
    return i >= 0 && i < (int) loop.slices.size() ? loop.slices[(size_t) i] : Slice();
}

std::vector<PatternNote> patternOf (const Loop& loop)
{
    std::vector<PatternNote> out;
    for (size_t i = 0; i < loop.slices.size(); ++i)
    {
        const double beat = loop.slices[i].beat;
        const double next = i + 1 < loop.slices.size() ? loop.slices[i + 1].beat : (double) loop.beats;
        out.push_back ({ firstSliceKey + (int) i, beat, std::max (0.0, next - beat) });
    }
    return out;
}

} // namespace julienne
