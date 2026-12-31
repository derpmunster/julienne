#include "Cuts.h"

namespace julienne::tahdistin
{

int Cuts::length() const noexcept
{
    int sum = 0;
    for (const Piece& p : pieces)
        sum += p.length();
    return sum;
}

size_t Cuts::split (int frame)
{
    int at = 0;
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        const Piece p = pieces[i];
        if (frame <= at)
            return i;
        if (frame < at + p.length())
        {
            const int into = frame - at;
            const float gain = p.in + (p.out - p.in) * (float) into / (float) p.length();
            pieces[i] = { p.from, p.from + into, p.in, gain };
            pieces.insert (pieces.begin() + (long) i + 1, { p.from + into, p.to, gain, p.out });
            return i + 1;
        }
        at += p.length();
    }
    return pieces.size();
}

template <typename Change>
void Cuts::each (int from, int to, Change change)
{
    from = std::max (0, from);
    to = std::min (length(), to);
    if (to <= from)
        return;
    const size_t first = split (from), last = split (to);
    int at = from;
    for (size_t i = first; i < last; ++i)
    {
        const int end = at + pieces[i].length();
        change (pieces[i], (float) (at - from) / (float) (to - from), (float) (end - from) / (float) (to - from));
        at = end;
    }
    tidy();
}

/** Pieces that go on in each other are one. */
void Cuts::tidy()
{
    std::erase_if (pieces, [] (const Piece& p) { return p.length() <= 0; });
    for (size_t i = 0; i + 1 < pieces.size();)
    {
        Piece& a = pieces[i];
        const Piece& b = pieces[i + 1];
        const bool level = a.in == a.out && b.in == b.out && a.out == b.in;
        if (a.to == b.from && level)
        {
            a.to = b.to;
            pieces.erase (pieces.begin() + (long) i + 1);
        }
        else
            ++i;
    }
}

void Cuts::remove (int from, int to)
{
    from = std::max (0, from);
    to = std::min (length(), to);
    if (to <= from)
        return;
    const size_t first = split (from), last = split (to);
    pieces.erase (pieces.begin() + (long) first, pieces.begin() + (long) last);
    tidy();
}

void Cuts::keepOnly (int from, int to)
{
    remove (to, length());
    remove (0, from);
}

void Cuts::silence (int from, int to)
{
    each (from, to, [] (Piece& p, float, float) { p.in = p.out = 0.0f; });
}

/** A fade over a fade is no straight line any more, so it gets a few corners. */
void Cuts::bend (int from, int to)
{
    from = std::max (0, from);
    int at = 0;
    std::vector<int> corners;
    for (const Piece& p : pieces)
    {
        if (p.in != p.out && at < to && at + p.length() > from)
            for (int k = 1; k < 16; ++k)
                corners.push_back (at + (int) ((long long) p.length() * k / 16));
        at += p.length();
    }
    for (const int c : corners)
        split (c);
}

void Cuts::fadeIn (int from, int to)
{
    bend (from, to);
    each (from, to, [] (Piece& p, float a, float b) { p.in *= a; p.out *= b; });
}

void Cuts::fadeOut (int from, int to)
{
    bend (from, to);
    each (from, to, [] (Piece& p, float a, float b) { p.in *= 1.0f - a; p.out *= 1.0f - b; });
}

int Cuts::inRecording (int frame) const noexcept
{
    int at = 0;
    for (const Piece& p : pieces)
    {
        if (frame < at + p.length())
            return p.from + std::max (0, frame - at);
        at += p.length();
    }
    return pieces.empty() ? 0 : pieces.back().to;
}

int Cuts::inTake (int frame) const noexcept
{
    int at = 0;
    for (const Piece& p : pieces)
    {
        if (frame >= p.from && frame < p.to)
            return at + frame - p.from;
        at += p.length();
    }
    return -1;
}

std::vector<int> Cuts::joins() const
{
    std::vector<int> out;
    int at = 0;
    for (size_t i = 0; i + 1 < pieces.size(); ++i)
    {
        at += pieces[i].length();
        if (pieces[i].to != pieces[i + 1].from)
            out.push_back (at);
    }
    return out;
}

std::vector<Change> Cuts::changes (int frames) const
{
    std::vector<Change> out;
    int at = 0, expected = 0;                   // the frame of the recording that would come next
    for (const Piece& p : pieces)
    {
        if (p.from != expected)
            out.push_back ({ Change::Kind::cut, at, at, std::abs (p.from - expected) });
        expected = p.to;
        const int end = at + p.length();
        const bool silent = p.in == 0.0f && p.out == 0.0f;
        if (silent || p.in != p.out)
        {
            const Change::Kind kind = silent ? Change::Kind::silence : p.in < p.out ? Change::Kind::fadeIn : Change::Kind::fadeOut;
            if (! out.empty() && out.back().kind == kind && out.back().to == at)       // a bent fade is one all the same
                out.back().to = end;
            else
                out.push_back ({ kind, at, end, 0 });
        }
        at = end;
    }
    if (expected != frames)
        out.push_back ({ Change::Kind::cut, at, at, std::abs (frames - expected) });
    return out;
}

AudioData Cuts::render (const AudioData& recording, int lead) const
{
    AudioData out;
    out.sampleRate = recording.sampleRate;
    out.channels = recording.channels;
    out.frames = lead + length();
    const size_t total = (size_t) out.frames * (size_t) out.channels;
    const bool small = recording.is16Bit();
    if (small)
        out.pcm16.resize (total);
    else
        out.pcmFloat.resize (total);

    auto put = [&] (int frame, int channel, float x)
    {
        const size_t i = (size_t) (lead + frame) * (size_t) out.channels + (size_t) channel;
        if (small)
            out.pcm16[i] = (int16_t) std::clamp ((int) std::lrint (x * 32768.0f), -32768, 32767);
        else
            out.pcmFloat[i] = x;
    };
    auto gainAt = [] (const Piece& p, int into)
    {
        return p.in + (p.out - p.in) * std::clamp ((float) into / (float) p.length(), 0.0f, 1.0f);
    };

    const int half = (int) (0.003 * recording.sampleRate);
    int at = 0;
    for (size_t i = 0; i < pieces.size(); ++i)
    {
        const Piece& p = pieces[i];
        for (int n = 0; n < p.length(); ++n)
            for (int c = 0; c < out.channels; ++c)
                put (at + n, c, gainAt (p, n) * recording.at (c, p.from + n));
        at += p.length();
    }

    // Then every place where something else begins, half of it on either side.
    at = 0;
    for (size_t i = 0; i <= pieces.size(); ++i)
    {
        const Piece* before = i > 0 ? &pieces[i - 1] : nullptr;
        const Piece* after = i < pieces.size() ? &pieces[i] : nullptr;
        const bool same = before != nullptr && after != nullptr && before->to == after->from && std::abs (before->out - after->in) < 0.001f;
        const bool edge = (before == nullptr && after != nullptr && after->from == 0) || (after == nullptr && before != nullptr && before->to == recording.frames);
        if (! same && ! edge)
        {
            const int back = before != nullptr ? std::min (half, before->length() / 2) : 0, on = after != nullptr ? std::min (half, after->length() / 2) : 0;
            for (int n = -back; n < on; ++n)
            {
                const float in = 0.5f - 0.5f * std::cos (3.14159265f * ((float) (n + back) + 0.5f) / (float) (back + on));
                for (int c = 0; c < out.channels; ++c)
                {
                    const float a = before != nullptr ? gainAt (*before, before->length() + n) * recording.at (c, before->to + n) : 0.0f;
                    const float b = after != nullptr ? gainAt (*after, n) * recording.at (c, after->from + n) : 0.0f;
                    put (at + n, c, (1.0f - in) * a + in * b);
                }
            }
        }
        if (after != nullptr)
            at += after->length();
    }
    return out;
}

} // namespace julienne::tahdistin
