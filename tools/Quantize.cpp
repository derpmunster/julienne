/*
  ==============================================================================
    Julienne - Quantize.cpp

    Corrects recorded guitars from the command line, for listening tests:

      julienne_quantize [--bpm N] [--suggestion N] <folder for the results> <take.wav> ...

    Every take is written three times, as played, at 50% and at 100% of both
    timing and loudness, and all three have the same steady click under them.
    A fourth file is at 100% with the extreme setting, and the last two are both
    at 100% without the click, to hear the guitar alone.
    --bpm is the song's tempo. Without it the take keeps its own.
    --suggestion takes another reading of the beat, as a click in the window
    would: 0 is the likeliest one, 1 the next.
  ==============================================================================
*/
#include "Wav.h"

#include "../guitar/Corrected.h"

#include <filesystem>

using namespace julienne;

namespace
{

void addClick (std::vector<float>& sound, double rate, double first, double beat, double level)
{
    for (double at = first - std::floor (first / beat) * beat; at * rate < (double) sound.size(); at += beat)
        for (int k = 0; k < (int) (0.04 * rate); ++k)
            if (const size_t i = (size_t) std::lround (at * rate) + (size_t) k; i < sound.size())
                sound[i] += (float) (level * std::sin (6.2832 * 2500.0 * k / rate) * std::exp (-k / (0.007 * rate)));
}

} // namespace

int main (int count, char** arguments)
{
    std::string folder;
    double bpm = 0.0;
    size_t suggestion = 0;
    int takes = 0;
    try
    {
        for (int i = 1; i < count; ++i)
        {
            const std::string argument = arguments[i];
            if (argument == "--bpm" && i + 1 < count)
            {
                bpm = std::stod (arguments[++i]);
                continue;
            }
            if (argument == "--suggestion" && i + 1 < count)
            {
                suggestion = std::stoul (arguments[++i]);
                continue;
            }
            if (folder.empty())
            {
                folder = argument;
                std::filesystem::create_directories (folder);
                continue;
            }

            ++takes;
            const AudioData audio = tools::readWav (argument);
            const std::vector<guitar::Strum> strums = guitar::findStrums (audio);
            const std::vector<guitar::Reading> readings = guitar::findBeats (audio, strums, bpm);
            const guitar::Reading& reading = readings[std::min (suggestion, readings.size() - 1)];
            const guitar::Correction correction = guitar::findCorrection (audio, strums, reading, bpm);
            const std::string name = std::filesystem::path (argument).stem().string();
            if (correction.moves.empty())
            {
                std::printf ("%s: not understood, so it stays as it is\n", name.c_str());
                continue;
            }

            std::vector<double> off;
            int leveled = 0;
            for (const guitar::Move& m : correction.moves)
            {
                if (m.place >= 0)
                    off.push_back (1000.0 * std::abs (m.to - m.from));
                leveled += m.gain != 0.0;
            }
            std::sort (off.begin(), off.end());
            std::printf ("%s: %.2f BPM, %d beats in a bar%s. %d strums, %d of them have a place. These move by %.0f ms in the middle, 90%% by less than %.0f, at most %.0f. %d are leveled%s\n",
                         name.c_str(), correction.bpm, (int) correction.beatsInBar, reading.sure ? "" : " (not sure)", (int) strums.size(), (int) off.size(),
                         off[off.size() / 2], off[off.size() * 9 / 10], off.back(), leveled, correction.loudness ? "" : ": the bars differ too much");

            const double beat = 60.0 / correction.bpm;
            // The guitar is quiet enough for the click to be heard, and equally loud in all of them.
            double power = 1.0e-12;
            for (int n = 0; n < audio.frames; ++n)
                power += 0.5 * (audio.at (0, n) * audio.at (0, n) + audio.at (1, n) * audio.at (1, n)) / audio.frames;
            const float quieter = (float) std::min (1.0, std::pow (10.0, -22.0 / 20.0) / std::sqrt (power));
            const guitar::Splicer splicer (audio, correction);
            const guitar::Stretcher stretcher (audio, correction);
            struct Version { double part; bool extreme, click; const char* ending; };
            for (const auto& [part, extreme, click, ending] : { Version { 0.0, false, true, "-1-before.wav" }, { 0.5, false, true, "-2-half.wav" }, { 1.0, false, true, "-3-full.wav" }, { 1.0, true, true, "-4-extreme.wav" },
                                                              { 1.0, false, false, "-5-full-without-click.wav" }, { 1.0, true, false, "-6-extreme-without-click.wav" } })
            {
                const AudioData result = part <= 0.0 ? audio : extreme ? stretcher.render (part, part) : guitar::render (audio, splicer.plan (part, part));
                std::vector<float> sides[2];
                for (int c = 0; c < 2; ++c)
                {
                    for (int n = 0; n < result.frames; ++n)
                        sides[c].push_back (quieter * result.at (c, n));
                    if (click)
                        addClick (sides[c], result.sampleRate, correction.firstBar, beat, 0.55);
                }
                tools::writeWav ((std::filesystem::path (folder) / (name + ending)).string(), sides[0], sides[1], (int) result.sampleRate);
            }
        }
    }
    catch (const std::exception& e)
    {
        std::fprintf (stderr, "%s\n", e.what());
        return 1;
    }
    if (takes == 0)
        std::puts ("julienne_quantize [--bpm N] [--suggestion N] <folder for the results> <take.wav> ...");
    return takes == 0 ? 1 : 0;
}
