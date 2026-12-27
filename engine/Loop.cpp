#include "Loop.h"

namespace julienne
{

int beatsIn (int frames, double sampleRate, double bpm) noexcept
{
    return std::max (1, (int) std::lround (frames / sampleRate * bpm / 60.0));
}

namespace
{

constexpr float clearHits = 0.5f;           // of what the detector finds: without the faintest ghost notes

/** The strongest hits, when there are more than fit on the keys. */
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

/** One cut per line, on the hit that belongs to it. Without one the cut is on the line itself. */
std::vector<int> cutSections (const Sample& sample, int beats, double section, double framesPerBeat)
{
    const double step = section * framesPerBeat;
    const double reach = std::min (0.06 * sample.audio.sampleRate, step / 3.0);
    const std::vector<int> clear = pickSlices (sample.hits, clearHits);

    std::vector<int> cuts { 0 };
    for (int i = 1; i * section < beats; ++i)
    {
        const double line = i * step;
        double cut = line, best = 0.0;
        for (const Hit& h : sample.hits)
        {
            const double off = std::abs (h.position - line);
            if (off > reach || ! std::binary_search (clear.begin(), clear.end(), h.position))
                continue;
            if (const double score = h.strength * (1.0 - 0.5 * off / reach); score > best)
            {
                best = score;
                cut = h.position;
            }
        }
        cuts.push_back ((int) std::lround (cut));
    }
    return cuts;
}

/** Mean power of both channels. */
double power (const AudioData& audio, int from, int to)
{
    double sum = 0.0;
    for (int c = 0; c < audio.channels; ++c)
        for (int i = from; i < to; ++i)
            sum += (double) audio.at (c, i) * audio.at (c, i);
    return sum / std::max (1, (to - from) * audio.channels);
}

/** Where the sound of a hit really begins. A stick, a finger or a grace note is often there some milliseconds before the
    blow that counts; left in the slice before, it would click at its end. */
int beginningOf (const AudioData& audio, int hit)
{
    const int cell = std::max (1, (int) (0.001 * audio.sampleRate));
    auto bright = [&] (int at)                                  // in the slope a click shows best
    {
        double sum = 0.0;
        for (int c = 0; c < audio.channels; ++c)
            for (int i = hit + at * cell; i < hit + (at + 1) * cell; ++i)
            {
                const double x = audio.at (c, i) - audio.at (c, i - 1);
                sum += x * x;
            }
        return sum;
    };
    double before = 0.0, blow = 0.0;
    for (int i = -45; i < -25; ++i)
        before += bright (i) / 20.0;
    for (int i = 0; i < 20; ++i)
        blow = std::max (blow, bright (i));
    int at = 0;
    const double heard = 8.0 * before + 0.001 * blow;
    for (int i = -1; i >= -25 && i >= at - 3; --i)              // it may waver for a moment
        if (bright (i) > heard)
            at = i;
    return hit + at * cell;
}

/** A place where a slice can start, and how much it matters. */
struct Place
{
    int position;
    double weight;
};

/** Hits that are played as one count as one, from where the first of them starts: a cut between them would leave a
    click at the end of the slice before. */
std::vector<Place> placesIn (const Sample& sample, int length, bool alsoFaint)
{
    const AudioData& audio = sample.audio;
    const double ms = 0.001 * audio.sampleRate;
    const int edge = (int) (20.0 * ms), together = (int) (45.0 * ms);

    std::vector<Place> out;
    int last = 0;                                               // the hit before, which may be the start of the loop
    double loudest = 1.0e-12;
    for (const int hit : pickSlices (sample.hits, clearHits))
    {
        if (hit == 0 || hit < edge || hit > length - edge)
            continue;
        const double louder = std::max (0.0, power (audio, hit, hit + (int) (50.0 * ms)) - power (audio, hit - (int) (20.0 * ms), hit - (int) (2.0 * ms)));
        loudest = std::max (loudest, louder);
        if (hit - last >= together)
            out.push_back ({ hit, louder });
        else if (! out.empty() && last != 0)
            out.back().weight = std::max (out.back().weight, louder);
        last = hit;
    }

    for (Place& p : out)
        p.position = std::max (edge, beginningOf (audio, p.position));

    // What hardly stands out from the sound around it is no place to start: it would sound like a cut in the middle.
    if (! alsoFaint)
        std::erase_if (out, [&] (const Place& p) { return riseAt (audio, p.position) < clearRise; });

    // Kicks and snares before hats, but a hat in the right place before a kick that has just been cut.
    for (Place& p : out)
        p.weight = std::clamp (1.0 + 10.0 * std::log10 (p.weight / loudest + 1.0e-12) / 36.0, 0.35, 1.0);
    return out;
}

/** The best places for up to `count` slices, in time order. Each cut goes where it divides the loop best, so one slice
    more is one cut more: the others stay where they are. */
std::vector<int> cutAtHits (const Sample& sample, int length, double framesPerBeat, int count, bool alsoFaint = false)
{
    std::vector<Place> places = placesIn (sample, length, alsoFaint);
    std::vector<int> cuts { 0 };
    auto place = [&] (std::vector<Place>& from)
    {
        while ((int) cuts.size() < count && ! from.empty())
        {
            auto best = from.begin();
            double most = -1.0;
            for (auto p = from.begin(); p != from.end(); ++p)
            {
                const auto next = std::upper_bound (cuts.begin(), cuts.end(), p->position);
                const int before = p->position - *(next - 1), after = (next == cuts.end() ? length : *next) - p->position;
                if (const double score = p->weight * std::min (before, after); score > most)
                {
                    most = score;
                    best = p;
                }
            }
            cuts.insert (std::upper_bound (cuts.begin(), cuts.end(), best->position), best->position);
            from.erase (best);
        }
    };
    place (places);
    if ((int) cuts.size() == count)
        return cuts;

    // Nothing else is hit. What is held for long can still be cut, on the beats.
    std::vector<Place> beats;
    const double quiet = 1.0e-3 * power (sample.audio, 0, length);
    const int around = (int) (0.02 * sample.audio.sampleRate);
    for (int i = 1; i * framesPerBeat < length; ++i)
    {
        const int line = (int) std::lround (i * framesPerBeat);
        const auto next = std::upper_bound (cuts.begin(), cuts.end(), line);
        const double before = line - *(next - 1), after = (next == cuts.end() ? length : *next) - line;
        if (std::min (before, after) > 0.9 * framesPerBeat && power (sample.audio, line - around, line + around) > quiet)
            beats.push_back ({ line, 1.0 });
    }
    place (beats);
    return cuts;
}

/** A hit right at the start belongs to the first slice, and what rings on after the last beat is no slice. */
void dropEdges (std::vector<int>& cuts, int length, double sampleRate)
{
    const int nearest = (int) (0.02 * sampleRate);
    std::erase_if (cuts, [&] (int c) { return c != 0 && (c < nearest || c > length - nearest); });
}

} // namespace

std::shared_ptr<const Reversed> reverse (const Sample& sample, int from, int to)
{
    // With the sound on both sides, so that the slice neither starts nor ends out of nowhere.
    const AudioData& in = sample.audio;
    const int around = (int) (0.05 * in.sampleRate);

    AudioData out;
    out.sampleRate = in.sampleRate;
    out.channels = in.channels;
    out.frames = to - from + 2 * around;
    auto turn = [&] (const auto& source, auto& dest)
    {
        dest.resize ((size_t) out.frames * (size_t) out.channels);
        for (int i = 0; i < out.frames; ++i)
            if (const int at = to + around - 1 - i; at >= 0 && at < in.frames)
                for (int c = 0; c < in.channels; ++c)
                    dest[(size_t) (i * in.channels + c)] = source[(size_t) at * (size_t) in.channels + (size_t) c];
    };
    if (in.is16Bit())
        turn (in.pcm16, out.pcm16);
    else
        turn (in.pcmFloat, out.pcmFloat);

    std::vector<Reversed::Swell> swells;
    std::vector<Hit> exact;
    int before = around;
    auto add = [&] (int peak)
    {
        const int start = peak - std::min ((int) (0.1 * in.sampleRate), (peak - before) / 2);
        swells.push_back ({ start, peak });
        exact.push_back ({ start, 1.0f });
        exact.push_back ({ peak, 1.0f });
        before = peak;
    };
    const std::vector<int> hits = pickSlices (sample.hits, clearHits);
    const int apart = (int) (0.03 * in.sampleRate);
    for (auto h = hits.rbegin(); h != hits.rend(); ++h)
        if (*h > from + apart && around + to - *h > before + apart)
            add (around + to - *h);
    add (around + to - from);

    return std::make_shared<const Reversed> (Reversed { Sample (std::move (out), std::move (exact)), from, to, around, std::move (swells) });
}

std::vector<int> oldCuts (const Sample& sample, int recorded, double bpm, double section)
{
    const double framesPerBeat = sample.audio.sampleRate * 60.0 / bpm;
    const int beats = beatsIn (recorded, sample.audio.sampleRate, bpm);
    while (section > 0.0 && beats / section > mostSlices)
        section *= 2.0;

    std::vector<int> cuts = section > 0.0 ? cutSections (sample, beats, section, framesPerBeat) : pickSlices (sample.hits, clearHits);
    dropEdges (cuts, std::min (sample.audio.frames, (int) std::lround (beats * framesPerBeat)), sample.audio.sampleRate);
    keepStrongest (cuts, sample.hits);
    return cuts;
}

std::vector<int> firstCuts (const Sample& sample, int recorded, double bpm, int count)
{
    const double framesPerBeat = sample.audio.sampleRate * 60.0 / bpm;
    const int length = std::min (sample.audio.frames, (int) std::lround (beatsIn (recorded, sample.audio.sampleRate, bpm) * framesPerBeat));
    return cutAtHits (sample, length, framesPerBeat, std::clamp (count, 1, mostSlices), true);
}

std::shared_ptr<Loop> makeLoop (std::shared_ptr<const Sample> sample, int recorded, double bpm, int count, const std::vector<int>& own)
{
    auto loop = std::make_shared<Loop>();
    const AudioData& audio = sample->audio;
    const double framesPerBeat = audio.sampleRate * 60.0 / bpm;

    loop->bpm = bpm;
    loop->beats = beatsIn (recorded, audio.sampleRate, bpm);
    loop->length = std::min (audio.frames, (int) std::lround (loop->beats * framesPerBeat));

    std::vector<int> cuts = cutAtHits (*sample, loop->length, framesPerBeat, mostAskedFor);
    loop->most = (int) cuts.size();
    if (! own.empty())
    {
        cuts = own;
        dropEdges (cuts, loop->length, audio.sampleRate);
    }
    else if (count != mostAskedFor)
        cuts = cutAtHits (*sample, loop->length, framesPerBeat, std::clamp (count, 1, mostSlices));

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
        return { 0, loop.length };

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
