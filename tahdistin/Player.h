/*
  ==============================================================================
    Tahdistin - Player.h

    The audio thread's side: takes the place of the track's input while the take
    plays, in step with the song, and records what comes in.

    process() allocates nothing, waits for nothing and reads no files. New
    sounds are handed over with publish(); old ones are only let go once
    process() has left them.
  ==============================================================================
*/
#pragma once

#include "../engine/AudioData.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace julienne::tahdistin
{

/** The beats of a take. Beat 0 begins the bar that the take begins in, and there is one before and after every other. */
struct Pulse
{
    double line = 0.0;                              // seconds, where beat 0 is
    double beat = 0.0;                              // seconds from one to the next. 0 = no beat was found
    std::vector<double> played;                     // where they are if they aren't steady: the first of them is beat `first`
    int first = 0;

    double timeOf (double n) const noexcept;
    double beatAt (double seconds) const noexcept;
};

/** What there is to play. All three have the same length of silence before the take. */
struct Sound
{
    std::shared_ptr<const AudioData> recorded;      // with the cuts, and nothing else done to it
    std::shared_ptr<const AudioData> clean;         // cleaned, but played as it was played
    std::shared_ptr<const AudioData> paced;         // and with its timing and loudness corrected
    Pulse steady;                                   // of the paced version
    Pulse played;                                   // of the others, as the player kept it
    double beatsInBar = 4.0;
    double takeBegins = 0.0;                        // seconds
};

enum class Version { recorded, clean, paced };

/** Where the host is at the first sample of a block. */
struct SongTime
{
    bool playing = false;
    double beat = 0.0;
    double bpm = 120.0;
};

class Player
{
public:
    Player();

    //==============================================================================
    // From any one thread at a time
    void publish (std::shared_ptr<const Sound>);
    /** Lets go of sounds that are no longer heard. */
    void tidy();

    //==============================================================================
    // From the window
    std::atomic<Version> version { Version::paced };
    std::atomic<bool> steady { true };              // which of the two pulses counts; compared with the paced version, the recording has its beats
    std::atomic<bool> withSong { true };
    std::atomic<double> startBeat { 0.0 };          // of the song, where the line of the pulse is played
    std::atomic<bool> click { false };              // only while listening here, never in the song

    /** Listening without the song, up to the end or to another moment. */
    void listen (double fromSeconds, double toSeconds = 0.0);
    void stop() { listening = false; }
    bool isListening() const noexcept { return listening; }
    /** Seconds in the version that is heard, below 0 when nothing plays. */
    double position() const noexcept { return shownPosition; }

    //==============================================================================
    enum class Recording { off, waiting, on, full };
    /** waiting: begins when the song does. */
    void record (bool withTheSong);
    /** Ends it; what was recorded can still be read. */
    void endRecording();
    Recording recording() const noexcept { return state; }
    /** Moves what has come in since the last call behind `to`, two channels interleaved. Call it all the time while recording. */
    void readRecorded (std::vector<float>& to);
    /** The song's beat at the first recorded sample, below 0 if the song stood still. */
    double recordedFrom() const noexcept { return firstBeat; }
    /** How loud the input is, 0 to 1 and above. Falls by itself. */
    float inputLevel() const noexcept { return level; }

    //==============================================================================
    // Audio thread
    void setSampleRate (double);
    double sampleRate() const noexcept { return rate; }
    /** Interleaved stereo; in and out may be the same. */
    void process (const float* in, float* out, int frames, const SongTime&);

    //==============================================================================
    // For the app, which opens and closes a sound card. While nobody calls process()
    /** From now on what comes in is recorded but never heard: a microphone would howl through the speakers. */
    void keepInputSilent();
    /** Nothing plays any more, and nobody will call process() for a while. */
    void rest();

private:
    struct Head
    {
        const Sound* sound = nullptr;
        Version version = Version::paced;
        double at = 0.0;                            // frames of the take
        float gain = 0.0f;
    };

    static const AudioData* audioOf (const Head&);
    static void add (Head&, float* out, int frames, double speed, float target, float step);
    void take (const float* in, int frames, const SongTime&);
    void clicks (float* out, int frames, const Pulse&, double beatsInBar, double seconds);
    const Sound* hold();

    std::mutex lock;                                // never taken by process()
    std::vector<std::shared_ptr<const Sound>> alive;
    std::atomic<const Sound*> newest { nullptr };
    std::atomic<const Sound*> held[3] { nullptr, nullptr, nullptr };    // the two heads', and the one just being looked at

    std::atomic<double> rate { 44100.0 };
    Head heads[2];
    int current = 0;
    float open = 1.0f, through = 1.0f;              // how much of the input may be heard, and how much is
    bool wasFollowing = false;
    double songSeconds = 0.0, lastBeat = 0.0, lastBpm = 0.0, lastLine = 0.0;     // where in the take the song is

    std::atomic<bool> listening { false };
    std::atomic<double> listenFrom { 0.0 }, listenTo { 0.0 };      // to: 0 = the end
    std::atomic<int> listenRequests { 0 };
    int listensDone = 0;
    std::atomic<double> shownPosition { -1.0 };
    double clickPhase = -1.0, clickPitch = 2500.0;

    static constexpr size_t ringSize = 1u << 20;    // five seconds at 96 kHz
    std::vector<float> ring;
    std::atomic<size_t> written { 0 }, read { 0 };
    std::atomic<Recording> state { Recording::off };
    std::atomic<double> firstBeat { -1.0 };
    std::atomic<float> level { 0.0f };
};

} // namespace julienne::tahdistin
