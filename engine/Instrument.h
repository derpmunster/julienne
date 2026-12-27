/*
  ==============================================================================
    Julienne - Instrument.h

    The slicer as an instrument: notes in, sound out. Every format's wrapper
    sits on top of this one class.

    Who may call what:
      message thread   setLoop, loop, tidy
      audio thread     render, finished
      any thread       everything else

    The audio thread never waits, allocates or frees. Notes come in through
    atomic flags on their slots, a new loop through one atomic pointer, and only
    the audio thread touches what plays. A loop that has been replaced is kept
    until nothing plays it any more, and freed by tidy() on the message thread.
  ==============================================================================
*/
#pragma once

#include "Loop.h"

#include <array>
#include <atomic>

namespace julienne
{

/** How loud a note is on each side, and how far it is from its own pitch. */
struct Levels
{
    float left = 1.0f, right = 1.0f, cents = 0.0f;
};

class Instrument
{
public:
    static constexpr int polyphony = 32;
    static constexpr int slots = 64;            // more than voices: a voice that was cut short still fades out
    static constexpr int none = -1;

    Instrument();

    //==============================================================================
    void setLoop (std::shared_ptr<const Loop>);
    std::shared_ptr<const Loop> loop() const { return kept.empty() ? nullptr : kept.back(); }

    /** Frees replaced loops that nothing plays any more. Returns how many are still waiting. */
    int tidy();

    //==============================================================================
    void setSampleRate (double wanted) noexcept { wantedRate = wanted; }
    void setTempo (double bpm) noexcept { if (bpm > 1.0 && bpm < 10000.0) songBpm = bpm; }
    double tempo() const noexcept { return songBpm; }
    void setPunch (float amount) noexcept { punch = std::clamp (amount, 0.0f, 1.0f); }
    float getPunch() const noexcept { return punch; }
    void setTails (float amount) noexcept { tails = std::clamp (amount, 0.0f, 1.0f); }
    float getTails() const noexcept { return tails; }

    /** Semitones for everything that plays, at once and without a change in time. */
    static constexpr int furthestPitch = 12;
    void setPitch (int semitones) noexcept { pitch = std::clamp (semitones, -furthestPitch, furthestPitch); }
    int getPitch() const noexcept { return pitch; }

    /** Returns a handle, or `none` when every slot is taken.
        A host that keeps its own list of voices sets `hostEnds`: the slot then stays taken after the sound
        has ended, until the host calls kill(). */
    int noteOn (int key, Levels, bool hostEnds) noexcept;
    void noteOff (int handle) noexcept;
    void kill (int handle) noexcept;            // the host has forgotten this note
    void setLevels (int handle, Levels) noexcept;
    void silence() noexcept { flush = true; }   // ends everything that plays

    //==============================================================================
    /** Adds n samples. */
    void render (float* left, float* right, int n) noexcept;

    /** The sound has ended, by itself or because its voice was needed, but the host still holds the note. */
    bool finished (int handle) const noexcept;

    //==============================================================================
    struct Playing
    {
        int key = none;
        float position = 0.0f;                  // in source samples
    };

    /** For the window: what plays in a slot. key = none if nothing does. */
    Playing playing (int slot) const noexcept;

private:
    static constexpr int chunk = 128;

    /** Free: nobody's. Filling: noteOn is writing it. Ready: waits for the audio thread.
        Sounding: the audio thread's. Done: silent, but the host still holds it. */
    enum class Phase { Free, Filling, Ready, Sounding, Done };

    struct Slot
    {
        std::atomic<Phase> phase { Phase::Free };
        std::atomic<int> round { 0 };           // tells an old handle from a new one
        std::atomic<bool> released { false }, killed { false };
        std::atomic<float> left { 0.0f }, right { 0.0f }, cents { 0.0f };
        std::atomic<const Loop*> plays { nullptr };
        std::atomic<float> position { 0.0f };
        std::atomic<int> key { 0 };
        std::atomic<uint32_t> order { 0 };

        // Only for the audio thread.
        SliceVoice voice;
        float lastLeft = 0.0f, lastRight = 0.0f;
        bool ending = false;
        Shape shape;
        const Reversed* reversed = nullptr;
        double due = 0.0;                       // reversed slices: where the song is, while the voice may be elsewhere
        int64_t played = 0;                     // output samples
    };

    Slot* slotFor (int handle) noexcept;
    const Slot* slotFor (int handle) const noexcept { return const_cast<Instrument*> (this)->slotFor (handle); }
    const Loop* holdLoop() noexcept;
    void begin (Slot&, const Loop*) noexcept;
    void end (Slot&) noexcept;
    void stealVoices() noexcept;
    void carryOn (Slot&, const Loop&, const Slice&) noexcept;
    void renderReversed (Slot&, float* left, float* right, int n, double tempo, double pitch) noexcept;
    void shapeSound (Slot&, float* left, float* right, int n) noexcept;
    void renderSlot (Slot&, const Loop*, float* left, float* right, int n) noexcept;

    std::array<Slot, slots> all;
    TonalWorkspace workspace;
    double rate = 0.0;

    std::atomic<double> wantedRate { 44100.0 }, songBpm { 120.0 };
    std::atomic<float> punch { 1.0f };
    std::atomic<float> tails { 0.0f };
    std::atomic<int> pitch { 0 };
    std::atomic<bool> flush { false };
    std::atomic<uint32_t> noteCount { 0 };

    std::vector<std::shared_ptr<const Loop>> kept;          // the last one is current
    std::atomic<const Loop*> current { nullptr }, held { nullptr };
};

} // namespace julienne
