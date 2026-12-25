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
    s.voice.setPunch (punch);
    s.voice.start (*l->sample, slice.start, slice.end, s.key == wholeLoopKey);
    s.lastLeft = s.left;                         // no fade-in: the attack is the point
    s.lastRight = s.right;
    s.position = (float) slice.start;
    s.ending = false;
    s.phase = Phase::Sounding;
}

void Instrument::end (Slot& s) noexcept
{
    s.plays = nullptr;
    s.phase = Phase::Done;
}

/** Released notes make room by themselves within 3 ms, so only held ones count, and the oldest goes. */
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
    const float cents = std::clamp (s.cents.load(), -2400.0f, 2400.0f);

    float l[chunk] = {}, r[chunk] = {};
    s.voice.setPunch (punch);
    s.voice.add (l, r, n, tempo, std::exp2 (cents / 1200.0), workspace);
    s.position = (float) s.voice.position();

    const float toLeft = s.left, toRight = s.right;
    const float stepLeft = (toLeft - s.lastLeft) / (float) n, stepRight = (toRight - s.lastRight) / (float) n;
    for (int i = 0; i < n; ++i)
    {
        left[i] += l[i] * (s.lastLeft + stepLeft * (float) (i + 1));
        right[i] += r[i] * (s.lastRight + stepRight * (float) (i + 1));
    }
    s.lastLeft = toLeft;
    s.lastRight = toRight;

    if (! s.voice.isActive())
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
