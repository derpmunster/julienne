/*
  ==============================================================================
    Julienne - TonalPlayer.h

    Stretches a layer of ringing tones (bass or body) without a grain.

    A phase vocoder: the output is a chain of overlapping windows, four deep,
    each showing the sound at its source position with its phases turned so that
    every tone continues exactly where the previous window left it. Nothing is
    repeated, so nothing can stutter.

    What keeps it from sounding like one:
      - The attack is not processed. Windows only take over once the source
        position leaves the stream, and the first one starts from the true
        phases, so there is no seam.
      - Tones are turned as a whole: neighbouring bins vote with their energy
        (phase locking), and left and right always turn together, so chords
        stay solid and the stereo image stays put.
      - The phase step is measured between two windows exactly one output hop
        apart in the recording, which needs no phase unwrapping and is right for
        any tempo at any moment.
      - A string that fades goes on fading at its own speed. Where the source
        falls behind the stream, each band is turned down by what the string
        would have lost in that time. Bands that a held note keeps up stay.
  ==============================================================================
*/
#pragma once

#include "Clock.h"
#include "Kernel.h"
#include "Layers.h"

namespace julienne
{

/** Room for the transforms; one per audio thread, shared by all voices. */
struct TonalWorkspace
{
    TonalWorkspace();
    std::vector<float> now, before, turn, scratch;
};

class TonalPlayer
{
public:
    void prepare (int largestFft);

    /** Plays as recorded from `position`, at least until `attackEnd`, never beyond `loopEnd` (source samples).
        punch 0..1: how much of their own length short sounds keep. */
    void restart (const TonalLayer&, int piece, double position, double attackEnd, int loopEnd, float punch) noexcept;

    /** The shortest attack after which the first window still begins behind the hit itself. */
    static double shortestAttack (const TonalLayer& l, const TonalLayer::Segment& s) noexcept
    {
        return (double) (s.fftSize / 4 + Kernel::points) * l.step;
    }

    /** Computes what the next n output samples need. True while they are still as recorded. */
    bool plan (int n, const Clock&, TonalWorkspace&) noexcept;

    /** Adds the planned samples, scaled by a gain ramp. */
    void render (float* left, float* right, int n, const Clock&, float gain, float gainStep) noexcept;

    /** Playing a sound that goes on, not one that rings and fades. */
    bool holds() const noexcept { return layer->pieces[(size_t) piece].length == 0; }

    /** Moves on without a sound: the voice is playing the recording itself. */
    void skip (int n, const Clock& c) noexcept { stream += n * c.step / layer->step; }

private:
    struct Tools;
    static const Tools& toolsFor (int size);

    void enter (int piece, double least) noexcept;
    void depart (TonalWorkspace&) noexcept;
    void fade (float* gains) const noexcept;
    void addWindow (int centre, int source, TonalWorkspace&) noexcept;
    void readAcross (double source, const Kernel&, float& left, float& right) const noexcept;
    void transform (int centre, float* re, float* im, TonalWorkspace&) const noexcept;

    const TonalLayer* layer = nullptr;
    const TonalLayer::Segment* segment = nullptr;
    const Tools* tools = nullptr;

    double stream = 0.0;            // on the layer's grid
    int lastCentre = 0;             // the latest window: where it sits in the stream...
    double lastSource = 0.0;        // ...and what it shows, in source samples
    bool verbatim = true;

    int piece = 0;                  // the sound being played...
    int pieceEnd = 0, endBeat = 0;  // ...where the next one takes over, and the beat it goes with...
    double lasting = 0.0;           // ...and up to where this one keeps its recorded speed
    int loopEnd = 0;
    float punch = 1.0f;
    double late = 0.0;              // how far the source has fallen behind in it
    float faded[Piece::bands] = {}; // what each band has lost by falling behind, natural log
    float leaving[Piece::bands] = {};   // how fast the sound before the last join fades, natural log per source sample

    int mask = 0;
    std::vector<float> ringLeft, ringRight;      // finished sound around the stream position
    std::vector<float> phaseRe, phaseIm;         // spectrum of the latest window as it was played
};

} // namespace julienne
