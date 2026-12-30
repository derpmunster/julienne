/*
  ==============================================================================
    Julienne - MadeUp.h

    Guitar takes made from scratch, in 3/4, 6/8 and 4/4: GuitarSet has only 4/4.
    A string is a short noise that goes round in a loop and loses its highs
    (Karplus and Strong, 1983). The hand is a little uneven, the tempo wanders
    by some percent, and a take can start with a pickup, after some silence.

    They tell whether a method works at all. They are cleaner than any real
    recording, so passing them says little about real players.
  ==============================================================================
*/
#pragma once

#include "Take.h"

namespace julienne::tests
{

/** One thing the hand does in a bar. */
struct Move
{
    double place;           // in the bar, counted in eighths
    char kind;              // d down, u up, b the bass string alone, 1 to 4 a single string, 1 the highest
    double level;
};

struct Pattern
{
    const char* name;
    int beatsInBar;
    double eighthsInBeat;           // 2, and 3 in 6/8
    double slow, fast;              // BPM, it is played at both
    double pickup;                  // eighths played before the first full bar
    std::vector<Move> bar;
};

inline std::vector<Pattern> patterns (bool judging)
{
    if (judging)
        return {
            Pattern { "3-4 pushed",    3, 2.0, 104.0, 158.0, 1.0, { { 0, 'd', 1.0 }, { 2, 'd', 0.6 }, { 3, 'u', 0.6 }, { 5, 'u', 0.7 } } },
            Pattern { "3-4 country",   3, 2.0, 92.0, 134.0,  0.0, { { 0, 'b', 1.0 }, { 2, 'd', 0.6 }, { 3, 'u', 0.4 }, { 4, 'd', 0.6 }, { 5, 'u', 0.4 } } },
            Pattern { "3-4 picked",    3, 2.0, 78.0, 112.0,  2.0, { { 0, 'b', 1.0 }, { 2, '2', 0.6 }, { 3, '3', 0.5 }, { 4, '1', 0.7 }, { 5, '3', 0.5 } } },
            Pattern { "6-8 rolling",   2, 3.0, 62.0, 84.0,   1.0, { { 0, 'd', 1.0 }, { 2, 'u', 0.5 }, { 3, 'd', 0.8 }, { 4, 'd', 0.5 }, { 5, 'u', 0.5 } } },
            Pattern { "6-8 all six",   2, 3.0, 58.0, 72.0,   0.0, { { 0, 'd', 1.0 }, { 1, 'u', 0.4 }, { 2, 'd', 0.5 }, { 3, 'd', 0.8 }, { 4, 'u', 0.4 }, { 5, 'd', 0.5 } } },
            Pattern { "6-8 picked",    2, 3.0, 56.0, 78.0,   3.0, { { 0, 'b', 1.0 }, { 1, '2', 0.5 }, { 2, '3', 0.5 }, { 3, '1', 0.8 }, { 4, '3', 0.5 }, { 5, '2', 0.5 } } },
            Pattern { "4-4 eighths",   4, 2.0, 96.0, 128.0,  0.0, { { 0, 'd', 1.0 }, { 1, 'd', 0.5 }, { 2, 'd', 0.8 }, { 3, 'd', 0.5 }, { 4, 'd', 0.9 }, { 5, 'd', 0.5 }, { 6, 'd', 0.8 }, { 7, 'd', 0.5 } } },
            Pattern { "4-4 sixteenths", 4, 2.0, 84.0, 102.0, 1.0, { { 0, 'd', 1.0 }, { 2, 'd', 0.6 }, { 3, 'd', 0.6 }, { 3.5, 'u', 0.5 }, { 4.5, 'u', 0.6 }, { 5, 'd', 0.6 }, { 6, 'd', 0.7 }, { 7, 'd', 0.5 }, { 7.5, 'u', 0.5 } } },
            Pattern { "4-4 picked",    4, 2.0, 88.0, 118.0,  2.0, { { 0, 'b', 1.0 }, { 2, '3', 0.6 }, { 3, '2', 0.6 }, { 4, 'b', 0.8 }, { 5, '1', 0.6 }, { 6, '3', 0.6 }, { 7, '2', 0.5 } } } };
    return {
        Pattern { "3-4 waltz",     3, 2.0, 96.0, 150.0,  0.0, { { 0, 'b', 1.0 }, { 2, 'd', 0.6 }, { 4, 'd', 0.6 } } },
        Pattern { "3-4 strummed",  3, 2.0, 88.0, 126.0,  2.0, { { 0, 'd', 1.0 }, { 2, 'd', 0.7 }, { 3, 'u', 0.5 }, { 4, 'd', 0.7 }, { 5, 'u', 0.5 } } },
        Pattern { "3-4 picked",    3, 2.0, 74.0, 108.0,  0.0, { { 0, 'b', 1.0 }, { 1, '3', 0.5 }, { 2, '2', 0.7 }, { 3, '1', 0.5 }, { 4, '2', 0.7 }, { 5, '3', 0.5 } } },
        Pattern { "6-8 ballad",    2, 3.0, 58.0, 80.0,   1.0, { { 0, 'd', 1.0 }, { 3, 'd', 0.7 }, { 4, 'd', 0.5 }, { 5, 'u', 0.5 } } },
        Pattern { "6-8 bass",      2, 3.0, 64.0, 88.0,   0.0, { { 0, 'b', 1.0 }, { 2, 'd', 0.6 }, { 3, 'b', 0.8 }, { 5, 'd', 0.6 } } },
        Pattern { "6-8 picked",    2, 3.0, 57.0, 74.0,   0.0, { { 0, 'b', 1.0 }, { 1, '3', 0.5 }, { 2, '2', 0.5 }, { 3, '1', 0.8 }, { 4, '2', 0.5 }, { 5, '3', 0.5 } } },
        Pattern { "4-4 campfire",  4, 2.0, 92.0, 124.0,  0.0, { { 0, 'd', 1.0 }, { 2, 'd', 0.7 }, { 3, 'u', 0.5 }, { 5, 'u', 0.6 }, { 6, 'd', 0.7 }, { 7, 'u', 0.5 } } },
        Pattern { "4-4 bass",      4, 2.0, 100.0, 140.0, 2.0, { { 0, 'b', 1.0 }, { 2, 'd', 0.6 }, { 4, 'b', 0.8 }, { 6, 'd', 0.6 } } },
        Pattern { "4-4 picked",    4, 2.0, 82.0, 110.0,  0.0, { { 0, 'b', 1.0 }, { 1, '3', 0.5 }, { 2, '2', 0.6 }, { 3, '1', 0.5 }, { 4, 'b', 0.8 }, { 5, '3', 0.5 }, { 6, '2', 0.6 }, { 7, '1', 0.5 } } } };
}

/** A string that can be struck again and again. */
class PluckedString
{
public:
    PluckedString (double hertz, double sampleRate)
        : round (sampleRate / hertz - 0.5), line ((size_t) round + 2, 0.0f), loss (std::pow (0.001, 1.0 / (hertz * 4.0)))     // 4 s to fall by 60 dB
    {
    }

    void strike (double level, Gauss& noise)
    {
        // The finger stops the string for a moment, and a soft stroke is a dull one.
        const double dull = 0.75 - 0.5 * level;
        double smooth = 0.0;
        for (float& x : line)
        {
            smooth += (1.0 - dull) * ((2.0 * noise.uniform() - 1.0) - smooth);
            x = (float) (level * smooth);
        }
        damped = 1.0;
    }

    void stop() noexcept { damped = 0.995; }

    float next() noexcept
    {
        // Read a whole round ago, between two samples, and lose some highs.
        const double at = (double) write - round + (double) line.size();
        const size_t i = (size_t) at;
        const double part = at - (double) i;
        const double x = (1.0 - part) * line[i % line.size()] + part * line[(i + 1) % line.size()];
        const double y = loss * damped * 0.5 * (x + last);
        last = x;
        line[write] = (float) y;
        write = (write + 1) % line.size();
        return (float) y;
    }

private:
    double round;
    std::vector<float> line;
    double loss, damped = 1.0, last = 0.0;
    size_t write = 0;
};

/** which: one of the four songs, or any of them. wrongBar: there the hand grips another chord. */
inline Take makeUp (const Pattern& pattern, double bpm, unsigned seed, double seconds = 24.0, int which = -1, int wrongBar = -1)
{
    constexpr double sampleRate = 44100.0;
    // Frets of open chords from the lowest string up, -1 = not played.
    constexpr int chords[][6] = { { 3, 2, 0, 0, 0, 3 }, { 0, 2, 2, 0, 0, 0 }, { -1, 3, 2, 0, 1, 0 }, { -1, -1, 0, 2, 3, 2 }, { -1, 0, 2, 2, 1, 0 } };
    constexpr int songs[][4] = { { 0, 1, 2, 3 }, { 4, 2, 0, 3 }, { 0, 3, 4, 2 }, { 1, 2, 0, 3 } };
    constexpr int open[] = { 40, 45, 50, 55, 59, 64 };
    Gauss random (seed);

    Take take;
    take.name = std::string (pattern.name) + " " + std::to_string ((int) bpm);
    take.beatsInBar = pattern.beatsInBar;
    const double pickup = pattern.pickup / pattern.eighthsInBeat;       // beats
    const int early = (int) std::ceil (pickup);
    const int bars = std::max (8, (int) std::lround (seconds * bpm / 60.0 / pattern.beatsInBar));
    take.firstBar = early % pattern.beatsInBar;

    // The beats, with a tempo that wanders by up to 2 percent.
    const double phase = 6.2832 * random.uniform();
    double now = 0.2 + 0.6 * random.uniform() - (early - pickup) * 60.0 / bpm;
    for (int i = 0; i <= early + bars * pattern.beatsInBar; ++i)
    {
        take.beats.push_back (now);
        now += 60.0 / bpm / (1.0 + 0.02 * std::sin (now * 6.2832 / 14.0 + phase));
    }

    struct Stroke { int at, string, fret; double level; };
    std::vector<Stroke> strokes;
    const int any = (int) (random.uniform() * 4.0);
    const int* song = songs[which < 0 ? any : which];
    auto play = [&] (double beat, const Move& move, int bar)
    {
        const int* chord = chords[bar == wrongBar && bar >= 0 ? (song[(size_t) ((bar + 4) % 4)] + 2) % 5 : song[(size_t) ((bar + 4) % 4)]];
        const double level = std::clamp (move.level * (1.0 + 0.12 * random()), 0.15, 1.2);
        const double seconds = take.timeOf (beat) + 0.007 * std::clamp (random(), -2.5, 2.5);
        take.strums.push_back ({ seconds, beat });

        std::vector<int> strings;
        for (int s = 0; s < 6; ++s)
            if (chord[s] >= 0)
                strings.push_back (s);
        if (move.kind == 'b')
            strings.resize (1);
        else if (move.kind >= '1' && move.kind <= '4')
            strings = { 6 - (move.kind - '0') };
        else if (move.kind == 'u')
        {
            std::reverse (strings.begin(), strings.end());
            strings.resize (std::min<size_t> (strings.size(), 4));
        }
        const double apart = 0.003 + 0.004 * random.uniform();
        for (size_t i = 0; i < strings.size(); ++i)
            strokes.push_back ({ (int) std::lround ((seconds + (double) i * apart) * sampleRate), strings[i], chord[strings[i]],
                                 strings.size() == 1 ? 1.4 * level : level });
    };

    const double eighths = pattern.beatsInBar * pattern.eighthsInBeat;
    for (int bar = -1; bar < bars; ++bar)
        for (const Move& move : pattern.bar)
            if (bar >= 0 || move.place >= eighths - pattern.pickup)
                play (early + bar * pattern.beatsInBar + move.place / pattern.eighthsInBeat, move, bar);
    play (early + bars * pattern.beatsInBar, { 0, 'd', 1.0 }, 0);       // the last chord

    take.audio.sampleRate = sampleRate;
    take.audio.frames = (int) ((take.beats.back() + 1.5) * sampleRate);
    std::vector<double> sum ((size_t) take.audio.frames, 0.0);
    std::sort (strokes.begin(), strokes.end(), [] (const Stroke& a, const Stroke& b) { return a.at < b.at; });
    for (int s = 0; s < 6; ++s)
    {
        std::vector<Stroke> mine;
        std::copy_if (strokes.begin(), strokes.end(), std::back_inserter (mine), [s] (const Stroke& x) { return x.string == s; });
        for (size_t i = 0; i < mine.size(); ++i)
        {
            PluckedString string (440.0 * std::pow (2.0, (open[s] + mine[i].fret - 69) / 12.0), sampleRate);
            string.strike (mine[i].level, random);
            const int end = i + 1 < mine.size() ? mine[i + 1].at : take.audio.frames;
            const int stopped = end - (int) (0.004 * sampleRate);       // the next stroke touches it first
            for (int n = std::max (0, mine[i].at); n < std::min (end, take.audio.frames); ++n)
            {
                if (n == stopped)
                    string.stop();
                sum[(size_t) n] += string.next();
            }
        }
    }

    double loudest = 1.0e-9;
    for (const double x : sum)
        loudest = std::max (loudest, std::abs (x));
    for (const double x : sum)
        take.audio.pcmFloat.push_back ((float) (0.8 * x / loudest + 0.0005 * (2.0 * random.uniform() - 1.0)));
    return take;
}

inline std::vector<Take> madeUpTakes (bool judging)
{
    std::vector<Take> out;
    unsigned seed = judging ? 500 : 100;
    for (const Pattern& p : patterns (judging))
        for (const double bpm : { p.slow, p.fast })
            out.push_back (makeUp (p, bpm, ++seed));
    return out;
}

} // namespace julienne::tests
