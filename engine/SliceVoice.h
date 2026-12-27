/*
  ==============================================================================
    Julienne - SliceVoice.h

    Plays one slice, or the whole loop, in time with the song.

    The voice keeps musical time and hands every hit over at its exact moment:
    the crossfade out of the old tail is finished when the attack begins, on the
    output sample where the beat says so, whatever the tempo did on the way.
    Between the hits the three layers fill the time, each in its own way.

    No latency: the loop is in memory, so looking ahead is just reading further.
    No allocation, lock or file access after prepare().
  ==============================================================================
*/
#pragma once

#include "BedPlayer.h"
#include "NoisePlayer.h"
#include "TailDecay.h"
#include "TonalPlayer.h"
#include "WashPlayer.h"

namespace julienne
{

/** Everything the loader thread prepares for one file. Never changes afterwards. */
struct Sample
{
    AudioData audio;
    std::vector<Hit> hits;
    Layers layers;

    explicit Sample (AudioData&& loaded)
        : audio (std::move (loaded)), hits (findHits (audio)), layers (splitLayers (audio, hits))
    {
    }

    /** For who knows better where the sound has to be exact. */
    Sample (AudioData&& loaded, std::vector<Hit> known)
        : audio (std::move (loaded)), hits (std::move (known)), layers (splitLayers (audio, hits))
    {
    }

    size_t bytes() const noexcept { return audio.bytes() + layers.bytes() + hits.size() * sizeof (Hit); }
};

class SliceVoice
{
public:
    void prepare (double outputRate);

    /** from / to in source samples. A repeating voice returns to `from` in time, forever. */
    void start (const Sample&, int from, int to, bool repeats) noexcept;
    /** Lets go of the note. It rings out within some milliseconds; `handedOver`: faster, because another voice goes on with it. */
    void stop (bool handedOver = false) noexcept
    {
        if (! stopping)
            stopLeft = stopLength = handedOver ? handover : ringOut;
        stopping = true;
    }

    /** 0..1. At 1 a kick, a snare or a pluck keeps its recorded length in a slower song and only the
        gap after it grows; at 0 it is stretched like everything else. Counts from the next hit. */
    void setPunch (float amount) noexcept { punch = std::clamp (amount, 0.0f, 1.0f); }

    /** What becomes of the ringing between the hits in a slower song, 0..1. At 0 it stays, at 1 it is nearly gone before the next hit. */
    void setTails (float amount) noexcept { tails = std::clamp (amount, 0.0f, 1.0f); }

    /** Right after start(), when this slice comes straight after another one that has just been played: a wash then
        goes on as one sound, as if both were one slice. */
    bool follow (const SliceVoice& before, TonalWorkspace&) noexcept;

    bool isActive() const noexcept { return sample != nullptr; }

    /** Adds n samples. tempo = song tempo / loop tempo, pitch = 1 at the recorded pitch;
        both may change with every call. */
    void add (float* left, float* right, int n, double tempo, double pitch, TonalWorkspace&) noexcept;

    /** Where the song is in the loop, in source samples (for the playhead). */
    double position() const noexcept { return musical; }

private:
    static constexpr int longestFade = 256;
    static constexpr int block = 32;
    static constexpr double ringTime = 0.015;       // seconds: a bass that stops within 3 ms clicks
    static constexpr int longestRing = 1440;        // all of it up to 96 kHz
    static constexpr double longestWait = 0.045;    // seconds between two slices that sound as one
    static constexpr int handover = 128;        // output samples in which one voice fades out while another goes on with the same sound

    /** A fade-in that knows how much of it is left. */
    struct Ramp
    {
        int left = 0, length = 0;
        float gain() const noexcept { return left > 0 ? 1.0f - (float) left / (float) length : 1.0f; }
        float slope() const noexcept { return left > 0 ? 1.0f / (float) length : 0.0f; }
        void advance (int n) noexcept { left = std::max (0, left - n); }
    };

    int following() const noexcept;
    int nextPosition() const noexcept;
    double nextTime (const Clock&) const noexcept;
    int firstAnchor() const noexcept;
    void cross (Clock, TonalWorkspace&) noexcept;
    void playBed (float* left, float* right, int n, const Clock&, float gain, float slope, TonalWorkspace&) noexcept;
    double nextStroke (const Clock&) const noexcept;
    void restartLayers (double position, double attack, double stretch, int ramp, bool all) noexcept;
    void begin (double position, double attack, double stretch, int ramp, bool all) noexcept;
    void renderBlock (float* left, float* right, int n, const Clock&, TonalWorkspace&) noexcept;
    void fadeOut (float* left, float* right, const float* l, const float* r, int n) noexcept;
    void playRecording (float* left, float* right, int n, double step, float gain, float slope) noexcept;

    const Sample* sample = nullptr;
    double outputRate = 48000.0, sourceStep = 1.0;
    int fade = 128;                           // output samples from one hit to the next: 2.7 ms
    int first = 0, last = 0;                  // the slice, in source samples
    bool repeating = false, fresh = false;
    float punch = 1.0f;
    float tails = 0.0f;
    TailDecay decay;
    double struck = 0.0;                      // when the latest hit began, in musical time

    int anchor = 0;                           // the hit being played
    double musical = 0.0;                     // where the song is in the loop
    double recording = 0.0;                   // read position while everything is as recorded
    bool whole = true;                        // the layers started together and none has left yet

    TonalPlayer bass, body;
    NoisePlayer noise;
    WashPlayer wash;                          // instead of the three
    BedPlayer bed;                            // or this one
    bool washes = false, flows = false;       // which of them plays
    Ramp bassIn, bodyIn, noiseIn;

    float tailLeft[longestFade] = {}, tailRight[longestFade] = {};      // the old sound under the start of a hit
    int tailAt = 0, tailEnd = 0;
    float startLeft = 0.0f, startRight = 0.0f;          // the level a slice starts from
    int startAt = 0, startLength = 0;
    bool gentle = false;                                // it starts in the middle of a sound

    bool ending = false, stopping = false;
    int endLeft = 0, endLength = 1;
    int stopLeft = 0, stopLength = 1;

    // After the end of a slice comes the next hit, so there is nothing to fade out over. The sound of the last moment,
    // turned around, goes on from it without a bend.
    int ringOut = 662;                        // output samples
    std::vector<float> pastLeft, pastRight;   // what has been played, before any fade-out
    int pastAt = 0;
    bool ringing = false;
    float ringLeft = 0.0f, ringRight = 0.0f;            // where it left off
};

} // namespace julienne
