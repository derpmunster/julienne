/*
  ==============================================================================
    Julienne - BedPlayer.h

    Plays loops that are one long wash: big drums in a big room, a hit on every
    sixteenth, and never a quiet moment in between. There, whatever starts anew
    at every hit is heard at every hit, as a flutter or as a pause. So nothing
    does: the loop is slowed down as one stream, from bar to bar.

      below 1.2 kHz   the drums and the ring of the room. A phase vocoder that
                      never lets go of a tone, with windows of 64 ms.
      above           sticks, skins and air. New noise that is as loud, as bright
                      and as wide as the recording at every moment. Its windows
                      are 8 ms long, so a hit stays a hit.

    Every place in the recording is played when musical time gets there, so the
    hits are on the beat, whatever the tempo does.
  ==============================================================================
*/
#pragma once

#include "AudioData.h"
#include "Clock.h"
#include "Kernel.h"

#include <cstdint>
#include <vector>

namespace julienne
{

struct TonalWorkspace;

/** The two halves of the recording. Added together they are the recording again. */
struct Bed
{
    int step = 1;                      // source samples per stored sample of the lows
    int channels = 1;
    int frames = 0, lowFrames = 0;     // stored samples of each
    int window = 384;                  // of the noise, in source samples
    std::vector<float> low, high;      // interleaved

    size_t bytes() const noexcept { return (low.size() + high.size()) * sizeof (float); }
};

class BedPlayer
{
public:
    void prepare();

    /** Some 8 ms, in source samples. */
    static int windowFor (double sampleRate) noexcept;

    /** The recording was playing up to `position` and goes over into the bed from here. from, length: what repeats. */
    void depart (const Bed&, double position, int from, int length, TonalWorkspace&) noexcept;

    /** Another player stops here and this one goes on from its sound, with the recording from `position`. The tones go
        on in their phase; above them the hit at `position` begins as recorded. False if there is too little to go on. */
    bool follow (const BedPlayer& before, double position, TonalWorkspace&) noexcept;

    /** Adds n samples, with a gain that runs in a straight line. end: nothing in the recording from there on may be heard. */
    void render (float* left, float* right, int n, const Clock&, double end, float gain, float gainStep, TonalWorkspace&) noexcept;

private:
    static constexpr int lowFft = 512, lowHop = lowFft / 16, longestWindow = 1024;
    static constexpr int lowRing = 2 * lowFft, highRing = 2 * longestWindow;
    static constexpr int kept = 112, memory = 20;       // the bins that aren't empty, and windows to look back
    static constexpr int joinLength = 128;

    static constexpr int64_t none = -1000000;

    struct Tools;
    static const Tools& toolsFor (int window);

    void transform (int64_t centre, float* re, float* im, TonalWorkspace&) const noexcept;
    void addTones (int64_t centre, int64_t source, TonalWorkspace&) noexcept;
    void startNoise (double position) noexcept;
    void addWindow (int64_t centre, float* re, float* im, TonalWorkspace&) noexcept;
    float* remembered (int64_t centre) noexcept;
    void measure (int64_t frame, float* logs, TonalWorkspace&) const noexcept;
    void addNoise (double source, TonalWorkspace&) noexcept;
    void clear (std::vector<float>& ring, int64_t& cleared, int64_t to) noexcept;
    float random() noexcept;

    const Bed* bed = nullptr;
    const Tools* tools = nullptr;
    int from = 0, length = 1;

    double stream = 0.0;                    // sound that has been played, in source samples
    int64_t lowCentre = 0, lowClear = 0;    // the latest window of the tones, on their grid, and how far their ring is in use
    int64_t noiseStart = 0, noiseClear = 0; // where the next window of noise begins
    std::vector<float> lows, highs;         // rings, left and right after each other
    std::vector<float> phaseRe, phaseIm;    // the latest window as it was played
    std::vector<float> history;             // and those before it
    int windows = 0;                        // how many there have been
    int joining = 0;                        // output samples until the tones are all there

    std::vector<float> white;               // the noise under the current window, both channels
    std::vector<float> logs[2];             // loudness of two neighbouring places in the recording...
    int64_t measured[2] = { none, none };   // ...and which
    uint32_t seed = 1;
};

/** Runs on the loader thread. */
Bed makeBed (const AudioData&);

} // namespace julienne
