#include "TonalPlayer.h"
#include "Fft.h"
#include "PhaseLock.h"

namespace julienne
{

struct TonalPlayer::Tools
{
    explicit Tools (int n) : fft (n), window ((size_t) n), synthesis ((size_t) n), handover ((size_t) n)
    {
        const int hop = n / 4;
        for (int i = 0; i < n; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * i / n);
            window[(size_t) i] = (float) w;
            synthesis[(size_t) i] = (float) (w / (1.5 * n));
        }
        // What the windows of a stretch leave to the recording while they fade in.
        for (int i = 0; i < n; ++i)
        {
            double sum = 0.0;
            for (int at = i; at >= 0; at -= hop)
                sum += (double) window[(size_t) at] * window[(size_t) at] / 1.5;
            handover[(size_t) i] = (float) std::max (0.0, 1.0 - sum);
        }
    }

    Fft fft;
    std::vector<float> window, synthesis, handover;
};

const TonalPlayer::Tools& TonalPlayer::toolsFor (int size)
{
    static const Tools bank[] { Tools (256), Tools (512), Tools (1024), Tools (2048) };
    return bank[size <= 256 ? 0 : size <= 512 ? 1 : size <= 1024 ? 2 : 3];
}

TonalWorkspace::TonalWorkspace()
    : now ((size_t) TonalLayer::largestFft * 2), before (now.size()), turn ((size_t) TonalLayer::largestFft * 3 + 64), scratch (now.size())
{
}

void TonalPlayer::prepare (int largestFft)
{
    toolsFor (largestFft);              // built here, never on the audio thread
    ringLeft.assign ((size_t) largestFft * 2, 0.0f);
    ringRight.assign ((size_t) largestFft * 2, 0.0f);
    phaseRe.assign ((size_t) largestFft, 0.0f);
    phaseIm.assign ((size_t) largestFft, 0.0f);
    mask = largestFft * 2 - 1;
}

void TonalPlayer::restart (const TonalLayer& l, int pieceIndex, double position, double attackEnd, int end, float punchToUse) noexcept
{
    layer = &l;
    segment = &l.segments[(size_t) l.segmentAt (l.pieces[(size_t) pieceIndex].start)];
    tools = &toolsFor (segment->fftSize);
    stream = position / l.step;
    lastCentre = (int) std::lround (attackEnd / l.step);
    lastSource = (double) lastCentre * l.step;
    verbatim = true;
    loopEnd = end;
    punch = punchToUse;
    std::fill (std::begin (faded), std::end (faded), 0.0f);
    enter (pieceIndex, attackEnd);
}

void TonalPlayer::enter (int index, double least) noexcept
{
    piece = index;
    late = 0.0;
    const Piece& p = layer->pieces[(size_t) index];
    pieceEnd = endBeat = loopEnd;
    if ((size_t) index + 1 < layer->pieces.size() && layer->pieces[(size_t) index + 1].start < loopEnd)
    {
        pieceEnd = layer->pieces[(size_t) index + 1].start;
        endBeat = layer->pieces[(size_t) index + 1].beat;
    }
    lasting = std::max (least, (double) p.start + (punch > 0.0f ? p.length : 0));
}

bool TonalPlayer::plan (int n, const Clock& clock, TonalWorkspace& space) noexcept
{
    const int size = segment->fftSize, hop = size / 4;
    const double needed = stream + n * clock.step / layer->step + Kernel::points / 2 + 1;
    Clock own = clock;

    while (lastCentre + hop - size / 2 <= needed)
    {
        const int centre = lastCentre + hop;
        const double from = clock.after ((lastCentre - stream) * layer->step);
        const double to = clock.after ((centre - stream) * layer->step);

        // A sound that joins this one, rather than replacing it, comes in here.
        while (from >= clock.timeOf (pieceEnd, endBeat) - 1.0 && pieceEnd < loopEnd && ! layer->pieces[(size_t) piece + 1].restarts)
        {
            std::copy_n (layer->pieces[(size_t) piece].fall.data(), Piece::bands, leaving);
            enter (piece + 1, 0.0);
            for (int b = 0; b < Piece::bands; ++b)
                if ((layer->pieces[(size_t) piece].fresh >> b & 1) != 0)
                    faded[b] = 0.0f;
        }

        own.target = pieceEnd;
        own.due = clock.timeOf (pieceEnd, endBeat);
        const Clock::Step next = own.steer (lastSource, from, to, lasting, punch);
        double source = next.source;

        if (verbatim && std::abs (source - (double) centre * layer->step) < 0.75 * layer->step)
            source = (double) centre * layer->step;
        else
        {
            if (verbatim)
                depart (space);
            if (segment->end <= pieceEnd + 1.0)
                source = std::min (source, (double) segment->end);

            const Piece& p = layer->pieces[(size_t) piece];
            const double was = late;
            late = std::max (0.0, late + next.behind + punch * (next.source - source));
            const float behind = (float) (p.fadeAfter (late) - p.fadeAfter (was));
            const float moved = (float) (source - lastSource);
            for (int b = 0; b < Piece::bands; ++b)
            {
                // Down to what lies underneath. After a join that may be higher up: then the older sound
                // gives way to it, as fast as it fades.
                const float lowest = -p.most[(size_t) b], further = faded[b] - behind * p.fall[(size_t) b];
                faded[b] = faded[b] < lowest ? std::min (lowest, faded[b] + moved * leaving[b]) : std::clamp (further, lowest, 0.0f);
            }
            addWindow (centre, (int) std::lround (source / layer->step), space);
        }

        lastCentre = centre;
        lastSource = source;
    }
    return verbatim;
}

/** The recording hands over: it goes into the ring once, fading out under the windows to come. */
void TonalPlayer::depart (TonalWorkspace& space) noexcept
{
    const int size = segment->fftSize, hop = size / 4;
    const int from = (int) stream - Kernel::points, first = lastCentre + hop - size / 2, to = lastCentre + size / 2;

    for (int i = from; i < to; ++i)
    {
        float l, r;
        layer->copy (*segment, i, 1, &l, &r);
        const float g = i < first ? 1.0f : tools->handover[(size_t) (i - first)];
        ringLeft[(size_t) (i & mask)] = l * g;
        ringRight[(size_t) (i & mask)] = r * g;
    }

    transform (lastCentre, phaseRe.data(), phaseIm.data(), space);
    verbatim = false;
}

void TonalPlayer::transform (int centre, float* re, float* im, TonalWorkspace& space) const noexcept
{
    const int size = segment->fftSize, channels = layer->channels;
    const int from = centre - size / 2 - segment->first;
    const int a = std::clamp (-from, 0, size), b = std::clamp (segment->count - from, a, size);
    const float* source = layer->data.data() + segment->offset + (ptrdiff_t) from * channels;
    const float* window = tools->window.data();

    std::fill (re, re + a, 0.0f);
    std::fill (im, im + a, 0.0f);
    if (channels == 2)
        for (int i = a; i < b; ++i)
        {
            re[i] = source[2 * i] * window[i];
            im[i] = source[2 * i + 1] * window[i];
        }
    else
        for (int i = a; i < b; ++i)
            im[i] = re[i] = source[i] * window[i];
    std::fill (re + b, re + size, 0.0f);
    std::fill (im + b, im + size, 0.0f);

    tools->fft.forward (re, im, space.scratch.data());
}

void TonalPlayer::addWindow (int centre, int source, TonalWorkspace& space) noexcept
{
    const int size = segment->fftSize, half = size / 2, hop = size / 4;
    float* re = space.now.data();
    float* im = re + size;
    float* bre = space.before.data();
    float* bim = bre + size;

    transform (source, re, im, space);
    transform (source - hop, bre, bim, space);
    float* louder = lockPhases (re, im, bre, bim, phaseRe.data(), phaseIm.data(), size, layer->makeUp, space.turn.data());

    fade (louder);
    for (int k = 0; k <= half; ++k)
    {
        const int m = (size - k) & (size - 1);
        re[k] *= louder[k];
        im[k] *= louder[k];
        if (m != k)
        {
            re[m] *= louder[k];
            im[m] *= louder[k];
        }
    }
    tools->fft.inverse (re, im, space.scratch.data());

    // Overlap-add. The last quarter of the window is new ground, the rest lies on earlier ones.
    for (int i = 0; i < size;)
    {
        const int at = (centre - half + i) & mask;
        const bool fresh = i >= size - hop;
        const int n = std::min ((fresh ? size : size - hop) - i, mask + 1 - at);
        float* l = ringLeft.data() + at;
        float* r = ringRight.data() + at;
        const float *w = tools->synthesis.data() + i, *x = re + i, *y = im + i;

        if (fresh)
            for (int k = 0; k < n; ++k)
            {
                l[k] = x[k] * w[k];
                r[k] = y[k] * w[k];
            }
        else
            for (int k = 0; k < n; ++k)
            {
                l[k] += x[k] * w[k];
                r[k] += y[k] * w[k];
            }
        i += n;
    }
}

/** Turns the bins of a window down by what their bands have lost. */
void TonalPlayer::fade (float* gains) const noexcept
{
    if (*std::min_element (std::begin (faded), std::end (faded)) > -0.01f)
        return;

    // Bands are thirds of an octave from 200 Hz up; between their centres the gain runs straight.
    const int half = segment->fftSize / 2;
    double centre = layer->firstBand * segment->fftSize * 1.122462;
    float gain = std::exp (faded[0]);
    int k = 0;
    for (; k <= half && k < centre; ++k)
        gains[k] *= gain;
    for (int b = 1; b < Piece::bands && k <= half; ++b)
    {
        const double next = centre * 1.259921;
        const float to = std::exp (faded[b]), slope = (to - gain) / (float) (next - centre);
        for (; k <= half && k < next; ++k)
            gains[k] *= gain + slope * (float) (k - centre);
        centre = next;
        gain = to;
    }
    for (; k <= half; ++k)
        gains[k] *= gain;
}

/** Right at a hit this layer jumps from one segment to the next, and the noise layer holds the opposite jump. The two
    only cancel out when both are read in the same way: the recording's own samples first, then between them. */
void TonalPlayer::readAcross (double source, const Kernel& kernel, float& left, float& right) const noexcept
{
    const int at = (int) std::floor (source);
    const float* outer = kernel.at (source - at);
    left = right = 0.0f;

    for (int k = 0; k < Kernel::points; ++k)
    {
        const int i = at - Kernel::before + k;
        if (i < 0)
            continue;

        const TonalLayer::Segment& s = i < segment->start ? segment[-1] : *segment;
        const float* inner = layer->kernel->at ((double) (i % layer->step) / layer->step);
        float l[Kernel::points], r[Kernel::points];
        layer->copy (s, i / layer->step - Kernel::before, Kernel::points, l, r);
        for (int j = 0; j < Kernel::points; ++j)
        {
            left += outer[k] * inner[j] * l[j];
            right += outer[k] * inner[j] * r[j];
        }
    }
}

void TonalPlayer::render (float* left, float* right, int n, const Clock& clock, float gain, float gainStep) noexcept
{
    const double step = clock.step / layer->step;
    const Kernel& kernel = *layer->kernel;
    float l[Kernel::points], r[Kernel::points];

    for (int i = 0; i < n; ++i, stream += step, gain += gainStep)
    {
        const int at = (int) std::floor (stream);
        const float* taps = kernel.at (stream - at);
        const int from = at - Kernel::before;
        const float *x = l, *y = r;
        float a, b;

        if (verbatim && segment != layer->segments.data() && std::abs (stream * layer->step - segment->start) <= Kernel::points / 2)
        {
            readAcross (stream * layer->step, Kernel::forSpeed (clock.step), a, b);
            left[i] += a * gain;
            right[i] += b * gain;
            continue;
        }

        if (verbatim)
        {
            // The last moment before the hit still belongs to the segment before it.
            const TonalLayer::Segment* s = segment;
            if (stream * layer->step < s->start - 1.0e-6 && s != layer->segments.data())
                --s;

            const int k = from - s->first;
            if (k >= 0 && k + Kernel::points <= s->count)
            {
                const float* source = layer->data.data() + s->offset + (size_t) ((k + Kernel::before) * layer->channels);
                if (layer->channels == 2) Kernel::read<2> (source, taps, a, b);
                else                      Kernel::read<1> (source, taps, a, b);
                left[i] += a * gain;
                right[i] += b * gain;
                continue;
            }
            layer->copy (*s, from, Kernel::points, l, r);
        }
        else if ((from & mask) + Kernel::points <= mask + 1)
        {
            x = ringLeft.data() + (from & mask);
            y = ringRight.data() + (from & mask);
        }
        else
            for (int k = 0; k < Kernel::points; ++k)
            {
                l[k] = ringLeft[(size_t) ((from + k) & mask)];
                r[k] = ringRight[(size_t) ((from + k) & mask)];
            }

        Kernel::read<1> (x + Kernel::before, taps, a, b);
        if (layer->channels == 2)
        {
            float unused;
            Kernel::read<1> (y + Kernel::before, taps, b, unused);
        }
        left[i] += a * gain;
        right[i] += b * gain;
    }
}

} // namespace julienne
