/*
  ==============================================================================
    Julienne - Midi.h

    Reads the notes of a MIDI file, for the test with real drummers only.
  ==============================================================================
*/
#pragma once

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace julienne::tests
{

struct Note
{
    double seconds;
    int key, velocity;
};

inline std::vector<Note> readMidi (const std::string& path)
{
    std::FILE* f = std::fopen (path.c_str(), "rb");
    if (f == nullptr)
        throw std::runtime_error ("cannot open " + path);
    std::vector<unsigned char> d;
    for (int c; (c = std::fgetc (f)) != EOF;)
        d.push_back ((unsigned char) c);
    std::fclose (f);

    size_t at = 0;
    auto byte = [&]
    {
        if (at >= d.size())
            throw std::runtime_error (path + " ends too early");
        return (unsigned) d[at++];
    };
    auto number = [&] (int bytes) { unsigned v = 0; while (bytes-- > 0) v = v << 8 | byte(); return v; };
    auto length = [&] { unsigned v = 0, b; do { b = byte(); v = v << 7 | (b & 127); } while (b > 127); return v; };

    struct Event { unsigned ticks, key, velocity, tempo; };             // tempo in microseconds per beat, 0 for notes
    std::vector<Event> events;

    if (number (4) != 0x4d546864)                                       // MThd
        throw std::runtime_error (path + " is not a MIDI file");
    const size_t header = number (4);
    number (2);
    const unsigned tracks = number (2), ticksPerBeat = number (2);
    at = 8 + header;

    for (unsigned t = 0; t < tracks; ++t)
    {
        number (4);
        const size_t size = number (4), end = at + size;
        for (unsigned ticks = 0, status = 0; at < end;)
        {
            ticks += length();
            if ((d[at] & 128) != 0)
                status = byte();

            if (status == 0xff)
            {
                const unsigned type = byte(), n = length();
                const size_t next = at + n;
                if (type == 0x51)
                    events.push_back ({ ticks, 0, 0, number (3) });
                at = next;
            }
            else if (status == 0xf0 || status == 0xf7)
                at += length();
            else if ((status & 0xe0) == 0xc0)                           // program and channel pressure: one byte
                byte();
            else
            {
                const unsigned key = byte(), velocity = byte();
                if ((status & 0xf0) == 0x90 && velocity > 0)
                    events.push_back ({ ticks, key, velocity, 0 });
            }
        }
        at = end;
    }

    std::sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.ticks != b.ticks ? a.ticks < b.ticks : a.tempo > b.tempo; });
    std::vector<Note> notes;
    double seconds = 0.0, perTick = 0.5 / ticksPerBeat;                 // 120 BPM until it says otherwise
    unsigned last = 0;
    for (const Event& e : events)
    {
        seconds += (e.ticks - last) * perTick;
        last = e.ticks;
        if (e.tempo > 0)
            perTick = e.tempo * 1.0e-6 / ticksPerBeat;
        else
            notes.push_back ({ seconds, (int) e.key, (int) e.velocity });
    }
    return notes;
}

} // namespace julienne::tests
