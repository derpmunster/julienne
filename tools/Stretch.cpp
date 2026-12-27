/*
  ==============================================================================
    Julienne - Stretch.cpp

    Plays a loop through the engine the way a host would, and writes what comes
    out. For listening tests:

      julienne_stretch loop.wav out.wav --bpm 133 --to 90
      julienne_stretch loop.wav out.wav --bpm 133 --to "0:133 8:133 24:66 24:180" --beats 48 --click

    --bpm     the loop's own tempo
    --to      the song's tempo, or a list of beat:tempo. Between two points the tempo
              glides; two points on the same beat make a jump
    --beats   length of the result (default: the loop once)
    --pitch   semitones
    --punch   how much of their own length kicks, drums and plucks keep, 0 to 100 (default: 100)
    --tails   what becomes of the ringing in a slower song: 0 it stays, 100 it is nearly gone before the next hit (default: 0)
    --click   adds a metronome, computed from the tempo alone, to hear what is on time
    --rate    output sample rate (default: the loop's)
  ==============================================================================
*/
#include "../engine/SliceVoice.h"
#include "Wav.h"

#include <cstdlib>
#include <sstream>

using namespace julienne;

namespace
{

struct Point { double beat, tempo; };

std::vector<Point> readTempo (const std::string& text)
{
    std::vector<Point> out;
    std::istringstream in (text);
    for (std::string item; in >> item;)
    {
        const size_t colon = item.find (':');
        out.push_back (colon == std::string::npos ? Point { 0.0, std::atof (item.c_str()) }
                                                  : Point { std::atof (item.c_str()), std::atof (item.c_str() + colon + 1) });
        if (out.back().tempo < 1.0)
            throw std::runtime_error ("cannot read the tempo " + item);
    }
    if (out.empty())
        throw std::runtime_error ("--to needs a tempo");
    return out;
}

double tempoAt (const std::vector<Point>& points, double beat)
{
    size_t i = 0;
    while (i + 1 < points.size() && beat >= points[i + 1].beat)
        ++i;
    if (i + 1 == points.size())
        return points[i].tempo;
    const Point a = points[i], b = points[i + 1];
    return a.tempo + (b.tempo - a.tempo) * std::max (0.0, beat - a.beat) / (b.beat - a.beat);
}

/** A short ping, higher on the first beat of a bar. */
void addClick (std::vector<float>& left, std::vector<float>& right, double at, bool first, double rate)
{
    for (size_t i = (size_t) std::ceil (at); i < left.size() && (double) i < at + 0.03 * rate; ++i)
    {
        const double t = ((double) i - at) / rate;
        const float x = (float) (0.35 * std::sin (6.283185307 * (first ? 3000.0 : 2000.0) * t) * std::exp (-t * 180.0));
        left[i] += x;
        right[i] += x;
    }
}

int run (int count, char** arguments)
{
    if (count < 3)
    {
        std::puts ("julienne_stretch in.wav out.wav --bpm <own tempo> --to <tempo | \"beat:tempo beat:tempo ...\">\n"
                   "                 [--beats n] [--pitch semitones] [--punch percent] [--tails percent] [--click] [--rate hz]");
        return 1;
    }

    double own = 0.0, beats = 0.0, semitones = 0.0, punch = 100.0, rate = 0.0;
    bool click = false;
    double tails = 0.0;
    std::vector<Point> tempo;

    for (int i = 3; i < count; ++i)
    {
        const std::string name = arguments[i];
        if (name == "--click")
        {
            click = true;
            continue;
        }
        if (++i >= count)
            throw std::runtime_error (name + " needs a value");
        if      (name == "--bpm")    own = std::atof (arguments[i]);
        else if (name == "--to")     tempo = readTempo (arguments[i]);
        else if (name == "--beats")  beats = std::atof (arguments[i]);
        else if (name == "--pitch")  semitones = std::atof (arguments[i]);
        else if (name == "--punch")  punch = std::atof (arguments[i]);
        else if (name == "--tails")  tails = std::atof (arguments[i]) / 100.0;
        else if (name == "--rate")   rate = std::atof (arguments[i]);
        else throw std::runtime_error ("unknown option " + name);
    }
    if (own < 1.0)
        throw std::runtime_error ("--bpm is missing");
    if (tempo.empty())
        tempo = { { 0.0, own } };

    const Sample sample (tools::readWav (arguments[1]));
    if (rate < 1.0)
        rate = sample.audio.sampleRate;

    // A loop is a whole number of beats long, and its length tells the tempo more exactly than a rounded figure.
    const double seconds = sample.audio.frames / sample.audio.sampleRate, whole = std::max (1.0, std::round (seconds * own / 60.0));
    if (std::abs (whole * 60.0 / seconds / own - 1.0) < 0.01)
        own = whole * 60.0 / seconds;
    if (beats <= 0.0)
        beats = whole;

    SliceVoice voice;
    TonalWorkspace space;
    voice.prepare (rate);
    voice.setPunch ((float) punch / 100.0f);
    voice.setTails ((float) tails);
    voice.start (sample, 0, sample.audio.frames, true);

    constexpr int block = 64;
    std::vector<float> left, right;
    std::vector<std::pair<double, bool>> clicks;
    int nextClick = 0;

    for (double beat = 0.0; beat < beats;)
    {
        const double now = tempoAt (tempo, beat), step = now / 60.0 / rate;      // beats per sample
        const size_t at = left.size();
        for (; nextClick < beat + block * step; ++nextClick)
            clicks.push_back ({ (double) at + (nextClick - beat) / step, nextClick % 4 == 0 });

        left.resize (at + block);
        right.resize (at + block);
        voice.add (left.data() + at, right.data() + at, block, now / own, std::exp2 (semitones / 12.0), space);
        beat += block * step;
    }

    if (click)
        for (const auto& c : clicks)
            addClick (left, right, c.first, c.second, rate);

    // Only turned down if it would clip, and then as a whole.
    float peak = 0.0f;
    for (size_t i = 0; i < left.size(); ++i)
        peak = std::max ({ peak, std::abs (left[i]), std::abs (right[i]) });
    if (peak > 0.99f)
        for (size_t i = 0; i < left.size(); ++i)
        {
            left[i] *= 0.99f / peak;
            right[i] *= 0.99f / peak;
        }

    tools::writeWav (arguments[2], left, right, (int) rate);
    int found[4] = {};
    for (const Anchor& a : sample.layers.anchors)
        ++found[(int) a.sound];
    std::printf ("%s: %.1f s, %d hits (%d kicks, %d plucks, %d other drums, %d held), %.1f MB in memory\n", arguments[2], (double) left.size() / rate, (int) sample.hits.size(),
                 found[(int) Sound::kick], found[(int) Sound::pluck], found[(int) Sound::drum], found[(int) Sound::held], (double) sample.bytes() / 1.0e6);
    return 0;
}

} // namespace

int main (int count, char** arguments)
{
    try
    {
        return run (count, arguments);
    }
    catch (const std::exception& e)
    {
        std::fprintf (stderr, "%s\n", e.what());
        return 1;
    }
}
