#include "Instrument.h"

namespace julienne
{

Instrument::Instrument()
{
    rate = wantedRate;
    for (Slot& s : all)
        s.voice.prepare (rate);                  // all the memory a voice will ever need
}

//==============================================================================
void Instrument::setLoop (std::shared_ptr<const Loop> next)
{
    const Loop* raw = next.get();
    kept.push_back (std::move (next));
    current = raw;
    tidy();
}

int Instrument::tidy()
{
    // `held` first, then the slots: the audio thread marks the slot before it lets go of `held`,
    // so whatever it is about to play shows up in one of the two.
    const Loop* const inRender = held;
    std::erase_if (kept, [&] (const std::shared_ptr<const Loop>& l)
    {
        if (l == kept.back() || l.get() == inRender)
            return false;
        return std::none_of (all.begin(), all.end(), [&] (const Slot& s) { return s.plays == l.get(); });
    });
    return std::max (0, (int) kept.size() - 1);
}

const Loop* Instrument::holdLoop() noexcept
{
    const Loop* l = current;
    for (;;)
    {
        held = l;
        const Loop* again = current;
        if (again == l)
            return l;                            // it was still current after we marked it, so it stays alive
        l = again;
    }
}

//==============================================================================
int Instrument::noteOn (int key, Levels levels, bool hostEnds) noexcept
{
    for (int i = 0; i < slots; ++i)
    {
        Slot& s = all[(size_t) i];
        Phase expected = Phase::Free;
        if (! s.phase.compare_exchange_strong (expected, Phase::Filling))
            continue;

        const int round = (s.round + 1) & 0xffffff;
        s.round = round;
        s.key = key;
        s.left = levels.left;
        s.right = levels.right;
        s.cents = levels.cents;
        s.released = false;
        s.killed = ! hostEnds;
        s.order = noteCount++;
        s.phase = Phase::Ready;
        return round * slots + i;
    }
    return none;
}

Instrument::Slot* Instrument::slotFor (int handle) noexcept
{
    if (handle < 0)
        return nullptr;
    Slot& s = all[(size_t) (handle % slots)];
    return s.round == handle / slots && s.phase != Phase::Free ? &s : nullptr;
}

void Instrument::noteOff (int handle) noexcept
{
    if (Slot* s = slotFor (handle))
        s->released = true;
}

void Instrument::kill (int handle) noexcept
{
    if (Slot* s = slotFor (handle))
    {
        s->released = true;
        s->killed = true;
    }
}

void Instrument::setLevels (int handle, Levels levels) noexcept
{
    if (Slot* s = slotFor (handle))
    {
        s->left = levels.left;
        s->right = levels.right;
        s->cents = levels.cents;
    }
}

bool Instrument::finished (int handle) const noexcept
{
    const Slot* s = slotFor (handle);
    return s != nullptr && s->phase == Phase::Done;
}

Instrument::Playing Instrument::playing (int slot) const noexcept
{
    const Slot& s = all[(size_t) slot];
    return s.phase == Phase::Sounding ? Playing { s.key, s.position } : Playing {};
}

//==============================================================================
void Instrument::begin (Slot& s, const Loop* l) noexcept
{
    const Slice slice = l != nullptr ? onKey (*l, s.key) : Slice();
    if (slice.end <= slice.start)
    {
        end (s);
        return;
    }
    s.plays = l;
    s.voice.setPunch (slice.reversed != nullptr ? 0.0f : punch.load());
    s.voice.setTails (slice.reversed != nullptr ? 0.0f : tails.load());
    if (const Reversed* r = slice.reversed)
    {
        s.voice.start (r->sample, r->start, r->start + slice.end - slice.start, false);
        s.due = r->start;
    }
    else
    {
        s.voice.start (*l->sample, slice.start, slice.end, s.key == wholeLoopKey);
        carryOn (s, *l, slice);
    }
    s.reversed = slice.reversed;
    s.shape = slice.shape;
    s.played = 0;
    s.lastLeft = s.left;                         // no fade-in: the attack is the point
    s.lastRight = s.right;
    s.position = (float) (s.reversed != nullptr ? slice.end : slice.start);
    s.ending = false;
    s.phase = Phase::Sounding;
}

/** Slices that follow each other as they were recorded sound like the loop, not like chops. */
void Instrument::carryOn (Slot& s, const Loop& l, const Slice& slice) noexcept
{
    const Slice &earliest = l.slices.front(), &latest = l.slices.back();
    for (Slot& other : all)
    {
        if (&other == &s || other.phase != Phase::Sounding || other.plays != &l || other.reversed != nullptr || other.key == wholeLoopKey)
            continue;
        const Slice before = onKey (l, other.key);
        if (before.end == slice.start || (before.end == latest.end && slice.start == earliest.start))
            if (s.voice.follow (other.voice, workspace))
            {
                other.voice.stop (true);
                other.ending = true;
                return;
            }
    }
}

void Instrument::end (Slot& s) noexcept
{
    s.plays = nullptr;
    s.phase = Phase::Done;
}

/** Released notes make room by themselves within 15 ms, so only held ones count, and the oldest goes. */
void Instrument::stealVoices() noexcept
{
    for (;;)
    {
        int count = 0;
        Slot* oldest = nullptr;
        for (Slot& s : all)
        {
            if (s.phase != Phase::Sounding || s.ending)
                continue;
            ++count;
            if (oldest == nullptr || (int32_t) (s.order - oldest->order) < 0)
                oldest = &s;
        }
        if (count <= polyphony)
            return;
        oldest->voice.stop();
        oldest->ending = true;
    }
}

/** The swells keep their recorded speed and peak on time; the quiet part on the way there takes up what a slower or
    faster song adds or takes away. Works from what is left at every moment, so the tempo may change at any time. */
void Instrument::renderReversed (Slot& s, float* left, float* right, int n, double tempo, double pitch) noexcept
{
    const Reversed& r = *s.reversed;
    const double sourceRate = r.sample.audio.sampleRate, perSample = sourceRate / rate;
    tempo = std::clamp (tempo, 0.05, 20.0);

    while (n > 0 && s.voice.isActive())
    {
        const auto next = std::find_if (r.swells.begin(), r.swells.end() - 1, [&] (const Reversed::Swell& w) { return w.peak > s.due; });

        // Both in source samples at the recorded speed: the sound that is left, and the time that is left for it.
        const double sound = next->peak - s.voice.position(), time = (next->peak - s.due) / tempo, swell = next->peak - next->start;
        double speed = 1.0;
        if (std::abs (sound - time) >= 48.0)        // otherwise in step, and a millisecond is not worth a stretch
            speed = sound > swell && time > swell ? (sound - swell) / (time - swell) : sound / std::max (time, 1.0);

        const int m = std::clamp ((int) std::ceil (time / perSample), 1, std::min (n, 32));
        s.voice.add (left, right, m, std::clamp (speed, 0.05, 20.0), pitch, workspace);
        s.due += m * tempo * perSample;
        left += m;
        right += m;
        n -= m;
    }
    s.position = (float) (r.start + r.to - s.voice.position());
}

void Instrument::shapeSound (Slot& s, float* left, float* right, int n) noexcept
{
    if (s.shape.attack <= 0.0f && s.shape.decay <= 0.0f)
        return;

    // Exact every 16 samples, and a straight line in between.
    constexpr int step = 16;
    for (int at = 0; at < n; at += step)
    {
        const int m = std::min (step, n - at);
        const auto from = (float) s.shape.gainAt ((double) s.played / rate), to = (float) s.shape.gainAt ((double) (s.played + m) / rate);
        for (int i = 0; i < m; ++i)
        {
            const float gain = from + (to - from) * (float) i / (float) m;
            left[at + i] *= gain;
            right[at + i] *= gain;
        }
        s.played += m;
    }
}

void Instrument::renderSlot (Slot& s, const Loop* now, float* left, float* right, int n) noexcept
{
    const Loop& own = *s.plays.load();
    const bool sameSound = now != nullptr && now->sample == own.sample;

    if (! s.ending && (s.released || ! sameSound))
    {
        s.voice.stop();
        s.ending = true;
    }

    // A corrected BPM is heard at once, also by the notes that are playing.
    const double tempo = songBpm / (sameSound ? now->bpm : own.bpm);
    const float cents = std::clamp (s.cents.load() + 100.0f * (float) pitch.load(), -2400.0f, 2400.0f);

    float l[chunk] = {}, r[chunk] = {};
    if (s.reversed != nullptr)
        renderReversed (s, l, r, n, tempo, std::exp2 (cents / 1200.0));
    else
    {
        s.voice.setPunch (punch);
        s.voice.setTails (tails);
        s.voice.add (l, r, n, tempo, std::exp2 (cents / 1200.0), workspace);
        s.position = (float) s.voice.position();
    }
    shapeSound (s, l, r, n);

    const float toLeft = s.left, toRight = s.right;
    const float stepLeft = (toLeft - s.lastLeft) / (float) n, stepRight = (toRight - s.lastRight) / (float) n;
    for (int i = 0; i < n; ++i)
    {
        left[i] += l[i] * (s.lastLeft + stepLeft * (float) (i + 1));
        right[i] += r[i] * (s.lastRight + stepRight * (float) (i + 1));
    }
    s.lastLeft = toLeft;
    s.lastRight = toRight;

    const bool faded = s.shape.decay > 0.0f && (double) s.played >= (s.shape.attack + s.shape.decay) * rate;
    if (faded || ! s.voice.isActive())
        end (s);
}

void Instrument::render (float* left, float* right, int n) noexcept
{
    const Loop* const now = holdLoop();

    if (const double wanted = wantedRate; wanted != rate)
    {
        rate = wanted;
        for (Slot& s : all)
        {
            if (s.phase == Phase::Sounding)
                end (s);
            s.voice.prepare (rate);              // the memory is there already; this only sets it up
        }
    }

    if (flush.exchange (false))
        for (Slot& s : all)
            if (s.phase == Phase::Sounding)
                end (s);

    bool started = false;
    for (Slot& s : all)
        if (s.phase == Phase::Ready)
        {
            begin (s, now);
            started = true;
        }
    if (started)
        stealVoices();

    for (Slot& s : all)
        for (int at = 0; at < n && s.phase == Phase::Sounding; at += chunk)
            renderSlot (s, now, left + at, right + at, std::min (chunk, n - at));

    for (Slot& s : all)
        if (s.phase == Phase::Done && s.killed)
            s.phase = Phase::Free;

    held = nullptr;
}

} // namespace julienne
