#include "SliceVoice.h"

namespace julienne
{

void SliceVoice::prepare (double rate)
{
    outputRate = rate;

    // Long enough that a low note turns into the next one without a click, short enough to stay
    // clear of the sound before the hit.
    fade = std::clamp ((int) std::lround (0.0027 * rate), block, longestFade);
    bass.prepare (TonalLayer::bassFft);
    body.prepare (TonalLayer::largestFft);
    sample = nullptr;
    for (double speed : { 1.0, 1.2, 1.4, 1.6, 2.0, 2.5, 4.0 })
        Kernel::forSpeed (speed);        // built here, never on the audio thread
}

void SliceVoice::start (const Sample& s, int from, int to, bool repeats) noexcept
{
    sample = nullptr;
    if (s.audio.frames < 64)
        return;                          // a millisecond of sound is no sample

    sample = &s;
    sourceStep = s.audio.sampleRate / outputRate;
    first = std::clamp (from, 0, s.audio.frames - 1);
    last = std::clamp (to, first + 1, s.audio.frames);
    repeating = repeats;
    stopping = ending = false;
    stopGain = 1.0f;
    tailAt = tailEnd = 0;
    fresh = true;
    musical = first;
    anchor = firstAnchor();
}

/** The next hit. A wash isn't cut where nothing was hit. */
int SliceVoice::following() const noexcept
{
    const std::vector<Anchor>& anchors = sample->layers.anchors;
    int next = anchor + 1;
    while (washes && next < (int) anchors.size() && ! anchors[(size_t) next].stroke)
        ++next;
    return next;
}

/** Where the next hit is in the recording. */
int SliceVoice::nextPosition() const noexcept
{
    const std::vector<Anchor>& anchors = sample->layers.anchors;
    const size_t next = (size_t) following();
    return next < anchors.size() ? std::min (last, anchors[next].position) : last;
}

/** When it has to begin, in musical time. */
double SliceVoice::nextTime (const Clock& clock) const noexcept
{
    const std::vector<Anchor>& anchors = sample->layers.anchors;
    const size_t next = (size_t) following();
    return next < anchors.size() && anchors[next].position < last ? clock.timeOf (anchors[next].position, anchors[next].beat) : last;
}

/** Starts layers at `position`, a moment before the attack at `attack`. */
void SliceVoice::restartLayers (double position, double attack, double stretch, int ramp, bool all) noexcept
{
    const Layers& layers = sample->layers;
    const Anchor& hit = layers.anchors[(size_t) anchor];
    const double ms = sample->audio.sampleRate * 0.001;

    // A hit starts with the recording itself, and only what follows is stretched. The longer that lasts the more it
    // sounds like the recording, but the rest has to make up for it: it is stretched up to about twice. That allows
    // 100 ms or 70% of the way to the next hit at a quarter slower, and 30 ms or 40% at half the tempo.
    const double share = std::clamp ((2.2 - stretch) / 1.2, 0.4, 0.7);
    const double longest = (30.0 + 70.0 * (share - 0.4) / 0.3) * ms;
    auto attackEnd = [&] (double end, double least)
    {
        const double room = (end - attack) * std::min (1.0, stretch);
        return attack + std::max (least, std::min (longest, share * room));
    };

    if (all || hit.bass)
    {
        const TonalLayer::Segment& s = layers.bass.segments[(size_t) layers.bass.segmentAt (attack)];
        bass.restart (layers.bass, layers.bass.pieceAt (attack), position, attackEnd (s.end, TonalPlayer::shortestAttack (layers.bass, s)), last, punch);
        bassIn = { ramp, ramp };
    }
    if (all || hit.body)
    {
        const TonalLayer::Segment& s = layers.body.segments[(size_t) layers.body.segmentAt (attack)];
        body.restart (layers.body, layers.body.pieceAt (attack), position, attackEnd (s.end, TonalPlayer::shortestAttack (layers.body, s)), last, punch);
        bodyIn = { ramp, ramp };
    }
    noise.restart (layers, anchor, last, position, attackEnd (nextPosition(), 1.0 * ms), sample->audio.sampleRate, punch);
    noiseIn = { ramp, ramp };

    whole = all || (hit.bass && hit.body);
    recording = position;
}

/** A hit begins: `position` is a moment before its attack. */
void SliceVoice::begin (double position, double attack, double stretch, int ramp, bool all) noexcept
{
    const bool was = washes;
    washes = punch > 0.0f && sample->layers.wash;
    if (washes)
    {
        wash.restart (sample->audio, sample->layers.tails, position, attack, nextPosition(), first, last, repeating);
        bassIn = bodyIn = noiseIn = { ramp, ramp };
    }
    else
        restartLayers (position, attack, stretch, ramp, all || was);
}

/** One hit hands over to the next. */
void SliceVoice::cross (Clock clock, TonalWorkspace& space) noexcept
{
    const int next = nextPosition();
    clock.now = musical;
    clock.target = next;
    clock.due = nextTime (clock);
    const double wait = std::max (0.0, (clock.due - musical) / clock.rate);      // output samples until the attack
    const bool wraps = next >= last;
    const int ramp = std::clamp ((int) wait, 8, fade);
    const std::vector<Anchor>& anchors = sample->layers.anchors;
    const int later = following();
    const bool all = wraps || (anchors[(size_t) later].bass && anchors[(size_t) later].body);

    if (wraps && ! repeating)
    {
        ending = true;
        endLeft = ramp;
        endLength = ramp;
        return;
    }

    // At the loop's own tempo the recording is already where the next hit wants it: just go on.
    const bool aligned = (washes ? wash.reaches (next - wait * clock.step) : whole && std::abs (recording + wait * clock.step - next) < 0.01)
                         && std::abs (clock.rate / clock.step - 1.0) < 1.0e-6;

    if (! aligned)
    {
        // The old sound rings on for the length of the fade and is kept aside.
        std::fill (tailLeft, tailLeft + fade, 0.0f);
        std::fill (tailRight, tailRight + fade, 0.0f);
        const bool bassEnds = all || anchors[(size_t) later].bass, bodyEnds = all || anchors[(size_t) later].body;
        const float slope = 1.0f / (float) ramp;
        for (int i = 0; i < ramp; i += block)
        {
            const int n = std::min (block, ramp - i);
            const float g = 1.0f - (float) i * slope;
            if (washes)
            {
                wash.render (tailLeft + i, tailRight + i, n, clock, g, -slope);
                clock.now += n * clock.rate;
                continue;
            }
            if (bassEnds) { bass.plan (n, clock, space); bass.render (tailLeft + i, tailRight + i, n, clock, g, -slope); }
            if (bodyEnds) { body.plan (n, clock, space); body.render (tailLeft + i, tailRight + i, n, clock, g, -slope); }
            noise.plan (n, clock);
            noise.render (tailLeft + i, tailRight + i, n, clock, g, -slope);
            clock.now += n * clock.rate;
        }
        tailAt = 0;
        tailEnd = ramp;
    }

    double attack = next;
    if (wraps)
    {
        musical -= last - first;
        attack = first;
        anchor = firstAnchor();
    }
    else
        anchor = later;

    begin (attack - wait * clock.step, attack, clock.step / clock.rate, aligned ? 0 : ramp, all);
    whole = whole || aligned;
}

int SliceVoice::firstAnchor() const noexcept
{
    const std::vector<Anchor>& anchors = sample->layers.anchors;
    int a = 0;
    while (a + 1 < (int) anchors.size() && anchors[(size_t) a + 1].position <= first + 32)
        ++a;
    return a;
}

void SliceVoice::add (float* left, float* right, int n, double tempo, double pitch, TonalWorkspace& space) noexcept
{
    if (sample == nullptr)
        return;

    Clock clock;
    clock.rate = (tempo > 0.05 ? std::min (tempo, 20.0) : 0.05) * sourceStep;       // also when a host sends NaN
    clock.step = (pitch > 0.25 ? std::min (pitch, 4.0) : 0.25) * sourceStep;

    if (fresh)
    {
        fresh = false;
        const Anchor& hit = sample->layers.anchors[(size_t) anchor];
        const bool leads = hit.beat != hit.position && std::abs (hit.position - first) <= 32;       // or follows
        musical = leads ? clock.timeOf (first, hit.beat) : first;
        washes = false;
        begin (first, first, clock.step / clock.rate, 0, true);

        // The slice may begin in the middle of a ringing sound. A fade-in would soften the attack;
        // instead the level it jumps to is taken out and let go of slowly.
        startLeft = sample->audio.at (0, first - 1);
        startRight = sample->audio.at (1, first - 1);
        startAt = startLeft == 0.0f && startRight == 0.0f ? fade : 0;
    }

    while (n > 0 && sample != nullptr)
    {
        clock.now = musical;
        clock.target = nextPosition();
        clock.due = nextTime (clock);

        int m = std::min (n, block);
        if (! ending)
        {
            const int wait = (int) std::ceil ((clock.due - musical) / clock.rate - fade - 1.0e-6);
            if (wait <= 0)
            {
                cross (clock, space);
                continue;
            }
            m = std::min (m, wait);
        }
        else
            m = std::min (m, endLeft);
        for (const Ramp* r : { &bassIn, &bodyIn, &noiseIn })
            if (r->left > 0)
                m = std::min (m, r->left);

        renderBlock (left, right, m, clock, space);
        musical += m * clock.rate;
        left += m;
        right += m;
        n -= m;
    }
}

void SliceVoice::renderBlock (float* left, float* right, int n, const Clock& clock, TonalWorkspace& space) noexcept
{
    float l[block] = {}, r[block] = {};

    const bool bassAsRecorded = ! washes && bass.plan (n, clock, space);
    const bool bodyAsRecorded = ! washes && body.plan (n, clock, space);
    const bool noiseAsRecorded = ! washes && noise.plan (n, clock);

    if (washes)
        wash.render (l, r, n, clock, noiseIn.gain(), noiseIn.slope());
    else if (whole && bassAsRecorded && bodyAsRecorded && noiseAsRecorded)
    {
        playRecording (l, r, n, clock.step, noiseIn.gain(), noiseIn.slope());
        bass.skip (n, clock);
        body.skip (n, clock);
        noise.skip (n, clock);
    }
    else
    {
        whole = false;
        bass.render (l, r, n, clock, bassIn.gain(), bassIn.slope());
        body.render (l, r, n, clock, bodyIn.gain(), bodyIn.slope());
        noise.render (l, r, n, clock, noiseIn.gain(), noiseIn.slope());
    }
    bassIn.advance (n);
    bodyIn.advance (n);
    noiseIn.advance (n);

    for (int i = 0; i < n && tailAt < tailEnd; ++i, ++tailAt)
    {
        l[i] += tailLeft[tailAt];
        r[i] += tailRight[tailAt];
    }

    for (int i = 0; i < n && startAt < fade; ++i, ++startAt)
    {
        const float x = 0.5f + 0.5f * std::cos (3.14159265f * (float) startAt / (float) fade);
        l[i] -= startLeft * x;
        r[i] -= startRight * x;
    }

    for (int i = 0; i < n; ++i)
    {
        float g = 1.0f;
        if (ending)
            g = (float) endLeft-- / (float) endLength;
        if (stopping)
            g *= stopGain = std::max (0.0f, stopGain - 1.0f / 128.0f);
        left[i] += l[i] * g;
        right[i] += r[i] * g;
    }

    if ((ending && endLeft <= 0) || stopGain <= 0.0f)
        sample = nullptr;
}

void SliceVoice::playRecording (float* left, float* right, int n, double step, float gain, float slope) noexcept
{
    const AudioData& audio = sample->audio;
    const Kernel& kernel = Kernel::forSpeed (step);
    const float scale = audio.is16Bit() ? 1.0f / 32768.0f : 1.0f;

    for (int i = 0; i < n; ++i, recording += step, gain += slope)
    {
        // Before the first hit of a repeating loop comes the end of the loop.
        const double at = repeating && recording < first ? recording + (last - first) : recording;
        const int frame = (int) std::floor (at);
        const float* taps = kernel.at (at - frame);
        float l = 0.0f, r = 0.0f;

        if (frame >= Kernel::before && frame + Kernel::points / 2 + 1 < audio.frames)
        {
            const size_t k = (size_t) frame * (size_t) audio.channels;
            if (audio.is16Bit())
                audio.channels == 2 ? Kernel::read<2> (audio.pcm16.data() + k, taps, l, r) : Kernel::read<1> (audio.pcm16.data() + k, taps, l, r);
            else
                audio.channels == 2 ? Kernel::read<2> (audio.pcmFloat.data() + k, taps, l, r) : Kernel::read<1> (audio.pcmFloat.data() + k, taps, l, r);
            l *= scale;
            r *= scale;
        }
        else
            for (int k = 0; k < Kernel::points; ++k)
            {
                l += taps[k] * audio.at (0, frame - Kernel::before + k);
                r += taps[k] * audio.at (1, frame - Kernel::before + k);
            }

        left[i] += l * gain;
        right[i] += r * gain;
    }
}

} // namespace julienne
