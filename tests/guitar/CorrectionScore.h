/*
  ==============================================================================
    Julienne - CorrectionScore.h

    How well a take is corrected, in time and in loudness.

    The goal is the player's own pattern. Where that is comes from the truth of
    the recording as it was played, and not from what the correction believes:
    for each place in a beat, how late the player usually is there.
  ==============================================================================
*/
#pragma once

#include "Score.h"

#include "../../guitar/Corrected.h"

#include <map>

namespace julienne::tests
{

inline double partOf (std::vector<double> values, double part)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    return values[(size_t) (part * (double) (values.size() - 1))];
}

/** Seconds later than written, for each place in a beat (in 48ths). Fewer than three strums are no habit. */
inline std::map<int, double> habitsOf (const Take& played)
{
    std::map<int, std::vector<double>> off;
    for (const TrueStrum& s : played.strums)
        off[(int) std::lround (48.0 * (s.beat - std::floor (s.beat))) % 48].push_back (s.seconds - played.timeOf (s.beat));
    std::map<int, double> out;
    std::vector<double> all;
    for (const auto& [place, values] : off)
        all.insert (all.end(), values.begin(), values.end());
    for (const auto& [place, values] : off)
        out[place] = median (values.size() < 3 ? all : values);
    return out;
}

/** Some strums get louder or softer by 3 to 6 dB, as if the hand had slipped. Returns the dB of each true strum. */
inline std::vector<double> unsettle (Take& take, unsigned seed)
{
    Gauss random (seed);
    std::vector<double> out;
    const double rate = take.audio.sampleRate;
    std::vector<float> sound ((size_t) take.audio.frames);
    for (size_t i = 0; i < take.strums.size(); ++i)
    {
        const double slips = random.uniform(), size = 3.0 + 3.0 * random.uniform();
        out.push_back (slips < 0.1 ? size : slips < 0.2 ? -size : 0.0);
    }
    size_t next = 0;
    double gain = 1.0;
    for (int i = 0; i < take.audio.frames; ++i)
    {
        while (next < take.strums.size() && take.strums[next].seconds - 0.012 <= i / rate)
            ++next;
        const double wanted = next == 0 ? 1.0 : std::pow (10.0, out[next - 1] / 20.0);
        gain += (wanted - gain) / (0.002 * rate);
        sound[(size_t) i] = (float) (gain * take.audio.at (0, i));
    }
    take.audio.pcm16.clear();
    take.audio.channels = 1;
    take.audio.pcmFloat = std::move (sound);
    return out;
}

struct CorrectionScore
{
    std::string name;
    bool beatRight = false, understood = false, loudness = false;
    std::vector<double> before, after;          // ms, how far each true strum is from the pattern
    int clear = 0, strums = 0;                  // of the found ones
    std::vector<double> slipsBefore, slipsAfter;    // dB, of the strums that slipped
    std::vector<double> touched;                    // dB, what was done to the others
};

/** played = the take before it was loosened, take = what was corrected. */
inline CorrectionScore scoreCorrection (const Take& played, const Take& take, const guitar::Reading& reading, const guitar::Correction& correction,
                                        const std::vector<double>& slips)
{
    CorrectionScore out;
    out.name = take.name;
    out.beatRight = judge (reading.beats, take.beats) == Beats::right;
    out.understood = ! correction.moves.empty();
    out.loudness = correction.loudness;
    out.strums = (int) correction.moves.size();
    for (const guitar::Move& m : correction.moves)
        out.clear += m.place >= 0;

    const std::map<int, double> habits = habitsOf (played);
    const double length = correction.bpm > 0.0 ? 60.0 / correction.bpm : take.beatLength();
    std::vector<double> before, after;
    for (size_t i = 0; i < take.strums.size(); ++i)
    {
        const TrueStrum& s = take.strums[i];
        // The sound goes with the strum that was found there, or else with the one before.
        const guitar::Move* with = nullptr;
        for (const guitar::Move& m : correction.moves)
            if (with == nullptr || (m.from <= s.seconds && std::abs (with->from - s.seconds) > 0.05) || std::abs (m.from - s.seconds) < std::min (0.05, std::abs (with->from - s.seconds)))
                with = &m;
        const auto habit = habits.find ((int) std::lround (48.0 * (s.beat - std::floor (s.beat))) % 48);
        const double late = habit == habits.end() ? 0.0 : habit->second;
        before.push_back (s.seconds - take.beatLength() * s.beat - late);
        after.push_back (s.seconds + (with == nullptr ? 0.0 : with->to - with->from) - length * s.beat - late);

        if (i < slips.size() && with != nullptr && std::abs (with->from - s.seconds) <= 0.05)
        {
            if (slips[i] == 0.0)
                out.touched.push_back (std::abs (with->gain));
            else
            {
                out.slipsBefore.push_back (std::abs (slips[i]));
                out.slipsAfter.push_back (std::abs (slips[i] + with->gain));
            }
        }
    }
    for (std::vector<double>* list : { &before, &after })
    {
        const double middle = median (*list);
        for (const double x : *list)
            (list == &before ? out.before : out.after).push_back (1000.0 * std::abs (x - middle));
    }
    return out;
}

} // namespace julienne::tests
