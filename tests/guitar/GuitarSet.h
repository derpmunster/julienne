/*
  ==============================================================================
    Julienne - GuitarSet.h

    Reads takes of GuitarSet (Xi et al., 2018, zenodo.org/records/3371780,
    CC BY 4.0): real guitarists, recorded together with every note and beat.
    The recordings are too big to come with the tests, and are never committed.
  ==============================================================================
*/
#pragma once

#include "Take.h"

#include "../../tools/Wav.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>

namespace julienne::tests
{

/** The takes for judging. Never look at them while adjusting: only then do the numbers say something about a recording
    that nobody has heard yet. All others are for adjusting. */
inline const std::vector<std::string> judgingRhythm {
    "00_BN2-166-Ab_comp",  "00_Funk2-119-G_comp",  "00_Jazz3-150-C_comp",   "00_Rock3-148-C_comp",  "00_SS2-88-F_comp",
    "01_BN2-131-B_comp",   "01_Funk2-119-G_comp",  "01_Jazz2-187-F#_comp",  "01_Rock1-130-A_comp",  "01_Rock3-148-C_comp",
    "01_SS3-98-C_comp",    "02_Funk3-112-C#_comp", "02_Jazz1-200-B_comp",   "02_Rock3-117-Bb_comp", "02_SS3-84-Bb_comp",
    "03_BN1-147-Gb_comp",  "03_BN2-166-Ab_comp",   "03_Jazz1-130-D_comp",   "03_Jazz2-110-Bb_comp", "03_Rock2-142-D_comp",
    "03_SS2-107-Ab_comp",  "03_SS3-98-C_comp",     "04_BN1-147-Gb_comp",    "04_Funk2-108-Eb_comp", "04_Jazz2-110-Bb_comp",
    "04_Rock1-130-A_comp", "04_SS1-100-C#_comp",   "04_SS2-88-F_comp",      "05_Funk1-114-Ab_comp", "05_Funk2-119-G_comp",
    "05_Jazz3-137-Eb_comp", "05_Rock1-130-A_comp", "05_Rock3-117-Bb_comp",  "05_SS1-68-E_comp" };

inline const std::vector<std::string> judgingSolos {
    "00_BN3-119-G_solo",   "00_Funk2-108-Eb_solo", "00_Jazz1-200-B_solo",   "00_Rock1-90-C#_solo",  "00_Rock2-85-F_solo",
    "01_BN2-166-Ab_solo",  "01_BN3-154-E_solo",    "01_Jazz1-130-D_solo",   "01_Rock3-117-Bb_solo", "01_SS2-107-Ab_solo",
    "02_BN1-129-Eb_solo",  "02_BN2-166-Ab_solo",   "02_BN3-154-E_solo",     "02_Funk2-119-G_solo",  "02_Jazz2-110-Bb_solo",
    "02_Jazz3-150-C_solo", "02_Rock3-148-C_solo",  "02_SS1-68-E_solo",      "02_SS3-98-C_solo",     "03_Funk1-97-C_solo",
    "03_Jazz3-137-Eb_solo", "03_Rock2-85-F_solo",  "03_SS2-88-F_solo",      "04_Funk1-114-Ab_solo", "04_Funk3-112-C#_solo",
    "04_Jazz1-200-B_solo", "04_Rock1-90-C#_solo",  "04_Rock2-85-F_solo",    "04_SS1-68-E_solo",     "05_BN1-129-Eb_solo",
    "05_BN2-166-Ab_solo",  "05_BN3-154-E_solo",    "05_Funk3-98-A_solo",    "05_Jazz2-110-Bb_solo", "05_Rock2-142-D_solo" };

/** Walks through a JSON text without keeping any of it. */
class Json
{
public:
    explicit Json (const std::string& all) : text (all) {}

    void members (const std::function<void (const std::string&)>& each)
    {
        list ('{', '}', [&]
        {
            const std::string name = string();
            expect (':');
            const size_t before = at;
            each (name);
            if (at == before)           // nobody wanted it
                skip();
        });
    }

    void items (const std::function<void()>& each) { list ('[', ']', each); }

    std::string string()
    {
        expect ('"');
        std::string out;
        for (; at < text.size() && text[at] != '"'; ++at)
        {
            if (text[at] == '\\')
                ++at;
            out += text[at];
        }
        expect ('"');
        return out;
    }

    double number()
    {
        next();
        char* end = nullptr;
        const double value = std::strtod (text.c_str() + at, &end);
        if (end == text.c_str() + at)
            throw std::runtime_error ("a number is missing");
        at = (size_t) (end - text.c_str());
        return value;
    }

    void skip()
    {
        const char c = next();
        if (c == '{')
            members ([] (const std::string&) {});
        else if (c == '[')
            items ([this] { skip(); });
        else if (c == '"')
            string();
        else
            while (at < text.size() && text[at] != ',' && text[at] != '}' && text[at] != ']')
                ++at;
    }

    size_t place() const noexcept { return at; }
    void goTo (size_t place) noexcept { at = place; }

private:
    char next()
    {
        while (at < text.size() && std::isspace ((unsigned char) text[at]))
            ++at;
        if (at >= text.size())
            throw std::runtime_error ("the text ends too early");
        return text[at];
    }

    void expect (char c)
    {
        if (next() != c)
            throw std::runtime_error (std::string ("expected ") + c);
        ++at;
    }

    void list (char open, char close, const std::function<void()>& each)
    {
        expect (open);
        if (next() == close)
        {
            ++at;
            return;
        }
        for (;;)
        {
            each();
            if (next() == close)
                break;
            expect (',');
        }
        expect (close);
    }

    const std::string& text;
    size_t at = 0;
};

/** The truth about a take, from its .jams file. */
inline void readJams (const std::string& path, Take& take)
{
    std::ifstream file (path, std::ios::binary);
    const std::string text ((std::istreambuf_iterator<char> (file)), std::istreambuf_iterator<char>());
    Json json (text);

    std::vector<double> notes;
    auto readBeat = [&]
    {
        double seconds = 0.0;
        int position = 0;
        json.members ([&] (const std::string& name)
        {
            if (name == "time")
                seconds = json.number();
            else if (name == "value")
                json.members ([&] (const std::string& part)
                {
                    if (part == "position")
                        position = (int) std::lround (json.number());
                    else if (part == "num_beats")
                        take.beatsInBar = (int) std::lround (json.number());
                });
        });
        if (position == 1 && take.firstBar < 0)
            take.firstBar = (int) take.beats.size();
        take.beats.push_back (seconds);
    };
    auto readNote = [&]
    {
        json.members ([&] (const std::string& name)
        {
            if (name == "time")
                notes.push_back (json.number());
        });
    };

    take.firstBar = -1;
    json.members ([&] (const std::string& name)
    {
        if (name == "annotations")
            json.items ([&]
            {
                std::string kind;
                size_t data = 0;
                json.members ([&] (const std::string& part)
                {
                    if (part == "namespace")
                        kind = json.string();
                    else if (part == "data")
                        data = json.place();
                });

                // What the data is can stand after it, so it is read last.
                const size_t end = json.place();
                json.goTo (data);
                if (kind == "beat_position")
                    json.items (readBeat);
                else if (kind == "note_midi")
                    json.items (readNote);
                json.goTo (end);
            });
    });

    if (take.beats.size() < 2 || take.firstBar < 0 || notes.empty())
        throw std::runtime_error (path + ": no beats or no notes");

    // The strings of a chord are one strum.
    std::sort (notes.begin(), notes.end());
    double last = -1.0;
    for (const double seconds : notes)
    {
        if (take.strums.empty() || seconds - last > 0.05 || seconds - take.strums.back().seconds > 0.09)
            take.strums.push_back ({ seconds, 0.0 });
        last = seconds;
    }

    // Nobody wrote down which place in the bar a strum was meant for: the nearest sixteenth or triplet of the click.
    const double beat = (take.beats.back() - take.beats.front()) / (double) (take.beats.size() - 1);
    for (TrueStrum& s : take.strums)
    {
        const double at = (s.seconds - take.beats.front()) / beat;
        const double sixteenth = std::round (4.0 * at) / 4.0, triplet = std::round (3.0 * at) / 3.0;
        s.beat = std::abs (at - sixteenth) <= std::abs (at - triplet) + 0.03 ? sixteenth : triplet;
    }
}

/** Every take in the folder that has both its files, by name. */
struct GuitarSet
{
    struct Files { std::string audio, truth; };
    std::map<std::string, Files> takes;

    explicit GuitarSet (const std::string& folder)
    {
        const std::string audioEnd = "_mic.wav", truthEnd = ".jams";
        auto endsWith = [] (const std::string& text, const std::string& end)
        {
            return text.size() > end.size() && text.compare (text.size() - end.size(), end.size(), end) == 0;
        };
        for (const auto& entry : std::filesystem::recursive_directory_iterator (folder))
        {
            const std::string name = entry.path().filename().string();
            if (endsWith (name, audioEnd))
                takes[name.substr (0, name.size() - audioEnd.size())].audio = entry.path().string();
            else if (endsWith (name, truthEnd))
                takes[name.substr (0, name.size() - truthEnd.size())].truth = entry.path().string();
        }
        std::erase_if (takes, [] (const auto& t) { return t.second.audio.empty() || t.second.truth.empty(); });
    }

    Take read (const std::string& name) const
    {
        const auto found = takes.find (name);
        if (found == takes.end())
            throw std::runtime_error (name + " is missing: it needs its _mic.wav and its .jams file");
        Take take;
        take.name = name;
        readJams (found->second.truth, take);
        take.audio = tools::readWav (found->second.audio);
        return take;
    }

    std::vector<std::string> names (bool judging, bool solos) const
    {
        const std::vector<std::string>& judged = solos ? judgingSolos : judgingRhythm;
        if (judging)
            return judged;
        std::vector<std::string> out;
        const std::string end = solos ? "_solo" : "_comp";
        for (const auto& [name, files] : takes)
            if (name.size() > 5 && name.substr (name.size() - 5) == end && std::find (judged.begin(), judged.end(), name) == judged.end())
                out.push_back (name);
        return out;
    }
};

} // namespace julienne::tests
