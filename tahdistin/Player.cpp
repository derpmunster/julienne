#include "Player.h"

#include "../engine/Kernel.h"

namespace julienne::tahdistin
{

namespace
{

constexpr double fadeSeconds = 0.008;
constexpr double jumpSeconds = 0.025;           // the song's position comes in ticks, so less than this is no jump

template <int channels, typename Type>
void readBetween (const AudioData& a, const Type* data, float scale, double at, const Kernel& kernel, float& l, float& r)
{
    const int whole = (int) std::floor (at);
    const float* taps = kernel.at (at - whole);
    if (whole >= Kernel::before && whole + Kernel::points < a.frames)
    {
        Kernel::read<channels> (data + (size_t) whole * channels, taps, l, r);
        l *= scale;
        r *= scale;
        return;
    }
    l = r = 0.0f;
    for (int k = 0; k < Kernel::points; ++k)
    {
        l += taps[k] * a.at (0, whole - Kernel::before + k);
        r += taps[k] * a.at (1, whole - Kernel::before + k);
    }
}

void readAt (const AudioData& a, double at, const Kernel& kernel, float& l, float& r)
{
    if (at <= -Kernel::points || at >= a.frames + Kernel::points)
    {
        l = r = 0.0f;
        return;
    }
    if (a.is16Bit())
        a.channels == 2 ? readBetween<2> (a, a.pcm16.data(), 1.0f / 32768.0f, at, kernel, l, r) : readBetween<1> (a, a.pcm16.data(), 1.0f / 32768.0f, at, kernel, l, r);
    else
        a.channels == 2 ? readBetween<2> (a, a.pcmFloat.data(), 1.0f, at, kernel, l, r) : readBetween<1> (a, a.pcmFloat.data(), 1.0f, at, kernel, l, r);
}

} // namespace

Player::Player() : ring (ringSize, 0.0f)
{
    Kernel::forSpeed (1.0);                     // builds its tables here and not on the audio thread
}

void Player::setSampleRate (double r)
{
    if (r > 0.0)
        rate = r;
}

//==============================================================================
void Player::publish (std::shared_ptr<const Sound> sound)
{
    const std::lock_guard<std::mutex> guard (lock);
    const Sound* const raw = sound.get();
    if (sound != nullptr)
        alive.push_back (std::move (sound));
    newest = raw;
}

void Player::tidy()
{
    const std::lock_guard<std::mutex> guard (lock);
    std::erase_if (alive, [this] (const auto& s)
    {
        const Sound* const p = s.get();
        return p != newest && p != held[0] && p != held[1] && p != held[2];
    });
}

/** The newest sound, and nobody frees it before held[2] says something else. */
const Sound* Player::hold()
{
    for (;;)
    {
        const Sound* const p = newest;
        held[2] = p;
        if (p == newest)
            return p;
    }
}

void Player::listen (double fromSeconds, double toSeconds)
{
    listenFrom = fromSeconds;
    listenTo = toSeconds;
    ++listenRequests;
    listening = true;
}

//==============================================================================
const AudioData* Player::audioOf (const Head& h)
{
    if (h.sound == nullptr)
        return nullptr;
    return h.version == Version::recorded ? h.sound->recorded.get() : h.version == Version::clean ? h.sound->clean.get() : h.sound->paced.get();
}

void Player::add (Head& h, float* out, int frames, double speed, float target, float step)
{
    const AudioData* const a = audioOf (h);
    if (a == nullptr)
    {
        h.gain = 0.0f;
        return;
    }
    const Kernel& kernel = Kernel::forSpeed (speed);
    for (int i = 0; i < frames; ++i)
    {
        h.gain = target > h.gain ? std::min (target, h.gain + step) : std::max (target, h.gain - step);
        float l, r;
        readAt (*a, h.at, kernel, l, r);
        out[2 * i] += h.gain * l;
        out[2 * i + 1] += h.gain * r;
        h.at += speed;
    }
}

void Player::clicks (float* out, int frames, const Pulse& p, double beatsInBar, double seconds)
{
    if (p.beat <= 0.0)
        return;
    const double step = 1.0 / rate;
    for (int i = 0; i < frames; ++i)
    {
        const double t = seconds + i * step, n = std::floor (p.beatAt (t) + 1.0e-9), since = t - p.timeOf (n);
        if (since < step)
        {
            clickPhase = since;
            const double inBar = n - std::floor (n / beatsInBar) * beatsInBar;
            clickPitch = inBar < 0.5 ? 3500.0 : 2500.0;
        }
        if (clickPhase < 0.0)
            continue;
        const float x = (float) (0.4 * std::sin (6.283185307 * clickPitch * clickPhase) * std::exp (-clickPhase / 0.007));
        out[2 * i] += x;
        out[2 * i + 1] += x;
        clickPhase = clickPhase > 0.05 ? -1.0 : clickPhase + step;
    }
}

double Pulse::timeOf (double n) const noexcept
{
    if (played.size() < 2)
        return line + n * beat;
    const double at = n - first, last = (double) played.size() - 1.0;
    if (at <= 0.0)
        return played.front() + at * beat;
    if (at >= last)
        return played.back() + (at - last) * beat;
    const auto i = (size_t) at;
    return played[i] + (at - (double) i) * (played[i + 1] - played[i]);
}

double Pulse::beatAt (double seconds) const noexcept
{
    if (beat <= 0.0)
        return 0.0;
    if (played.size() < 2)
        return (seconds - line) / beat;
    if (seconds <= played.front())
        return first + (seconds - played.front()) / beat;
    if (seconds >= played.back())
        return first + (double) played.size() - 1.0 + (seconds - played.back()) / beat;
    const auto i = (size_t) (std::upper_bound (played.begin(), played.end(), seconds) - played.begin()) - 1;
    return first + (double) i + (seconds - played[i]) / (played[i + 1] - played[i]);
}

//==============================================================================
void Player::keepInputSilent()
{
    open = through = 0.0f;
}

void Player::rest()
{
    listening = false;
    for (Head& h : heads)
        h = {};
    for (auto& h : held)
        h = nullptr;
    through = open;
    clickPhase = -1.0;
    wasFollowing = false;
    level = 0.0f;
    shownPosition = -1.0;
}

//==============================================================================
void Player::record (bool withTheSong)
{
    state = Recording::off;
    read = written.load();
    firstBeat = -1.0;
    state = withTheSong ? Recording::waiting : Recording::on;
}

void Player::endRecording()
{
    state = Recording::off;
}

void Player::readRecorded (std::vector<float>& to)
{
    const size_t end = written.load (std::memory_order_acquire);
    size_t at = read;
    for (; at != end; ++at)
        to.push_back (ring[at & (ringSize - 1)]);
    read.store (at, std::memory_order_release);
}

void Player::take (const float* in, int frames, const SongTime& song)
{
    float peak = 0.0f;
    for (int i = 0; i < 2 * frames; ++i)
        peak = std::max (peak, std::abs (in[i]));
    const float before = level * (float) std::pow (0.05, frames / rate);
    level = std::max (std::isfinite (peak) ? peak : 0.0f, before);

    if (state == Recording::waiting && song.playing)
    {
        firstBeat = song.beat;
        state = Recording::on;
    }
    else if (state == Recording::on && firstBeat >= 0.0 && ! song.playing)
        state = Recording::off;
    if (state != Recording::on)
        return;

    const size_t end = written.load (std::memory_order_relaxed), count = (size_t) frames * 2;
    if (end + count - read.load (std::memory_order_acquire) > ringSize)
    {
        state = Recording::full;                // nobody has read for seconds
        return;
    }
    for (size_t i = 0; i < count; ++i)
        ring[(end + i) & (ringSize - 1)] = in[i];
    written.store (end + count, std::memory_order_release);
}

void Player::process (const float* in, float* out, int frames, const SongTime& song)
{
    take (in, frames, song);
    const Recording recordingNow = state;
    const bool records = recordingNow == Recording::on || recordingNow == Recording::waiting;

    const Sound* const now = hold();
    const double takeRate = now != nullptr && now->clean != nullptr ? now->clean->sampleRate : 44100.0;
    const double speed = takeRate / rate;

    // Which moment of the take belongs to this block?
    const bool follows = now != nullptr && song.playing && withSong && ! records;
    double seconds = 0.0;
    if (follows)
    {
        const double line = (steady ? now->steady : now->played).line;
        const double there = line + (song.beat - startBeat) * 60.0 / std::max (1.0, song.bpm);
        const double moved = (song.beat - lastBeat) * 60.0 / std::max (1.0, lastBpm);       // since the last block, by the song
        const bool sameTempo = std::abs (song.bpm - lastBpm) < 1.0e-6;
        if (! wasFollowing || (sameTempo && std::abs (there - songSeconds) > jumpSeconds) || std::abs (moved) > 1.0)
            songSeconds = there;                // begins here, or was sent somewhere else
        else
            songSeconds += line - lastLine;
        lastLine = line;
        seconds = songSeconds;
        listening = false;
    }
    wasFollowing = follows;
    lastBeat = song.beat;
    lastBpm = song.bpm;

    bool listens = ! follows && listening && now != nullptr && ! records;
    Head& head = heads[current];
    if (listens)
    {
        if (const int requests = listenRequests; requests != listensDone)
        {
            listensDone = requests;
            seconds = listenFrom;
        }
        else
            seconds = head.sound != nullptr ? head.at / takeRate : (double) listenFrom;
        if (const AudioData* a = now->clean.get(); a == nullptr || seconds * takeRate >= a->frames || (listenTo > 0.0 && seconds >= listenTo))
        {
            listening = false;
            listens = false;
        }
    }

    // Another sound, version or place: the head that plays fades out and the other one fades in there.
    const Version wanted = version;
    const bool plays = follows || listens;
    const double at = seconds * takeRate;
    Head& other = heads[1 - current];
    const bool elsewhere = plays && (head.sound != now || head.version != wanted || std::abs (head.at - at) > 0.004 * takeRate);
    if (elsewhere && other.gain <= 0.0f)
    {
        current = 1 - current;
        heads[current] = { now, wanted, speed == 1.0 ? std::round (at) : at, 0.0f };
        held[current] = now;
    }

    const float step = (float) (1.0 / (fadeSeconds * rate));
    const Head& playing = heads[current];
    const AudioData* const sounding = audioOf (playing);
    const bool inside = plays && sounding != nullptr && playing.at + frames * speed > now->takeBegins * takeRate && playing.at < sounding->frames;

    // The input goes on wherever the take is not.
    const float heard = inside ? 0.0f : open;
    for (int i = 0; i < frames; ++i)
    {
        through = heard > through ? std::min (heard, through + step) : std::max (heard, through - step);
        out[2 * i] = through * in[2 * i];
        out[2 * i + 1] = through * in[2 * i + 1];
    }
    for (int h = 0; h < 2; ++h)
        if (heads[h].sound != nullptr)
        {
            add (heads[h], out, frames, speed, h == current && plays ? 1.0f : 0.0f, step);
            if (heads[h].gain <= 0.0f && ! (h == current && plays))
            {
                heads[h].sound = nullptr;
                held[h] = nullptr;
            }
        }
    if (listens && click)
        clicks (out, frames, steady ? now->steady : now->played, now->beatsInBar, seconds);
    else
        clickPhase = -1.0;

    songSeconds += frames / rate;
    shownPosition = plays ? seconds : -1.0;
    held[2] = nullptr;
}

} // namespace julienne::tahdistin
