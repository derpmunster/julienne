/*
  ==============================================================================
    Tahdistin - Session.h

    One instance of the plugin without its host and its window: the take, what
    was done to it, undoing that, and saving it in the project. Everything here
    belongs to the message thread, except for `player` and the settings, which
    the host may change from anywhere.
  ==============================================================================
*/
#pragma once

#include "Pcm.h"
#include "Workshop.h"

#include <juce_events/juce_events.h>

namespace julienne::tahdistin
{

constexpr double longestTake = 600.0;               // seconds

/** A recording as it came in. Never changes. */
struct Source
{
    juce::String name, path;
    std::shared_ptr<const AudioData> audio;
    juce::MemoryBlock packed;                       // FLAC, for the project
    float scale = 1.0f;
    double recordedAt = -1.0;                       // the song's beat where it began, below 0 = not recorded with the song
};

/** The numbers that the host automates, and saved projects remember by their place: only ever add at the end. */
enum Setting { settingOn, settingTiming, settingLoudness, settingExtreme, settingNoise, settingClicks, settingPeaks, settingWithSong, settingCount };

/** Where the mouse has selected something: frames of the take as it is after all cuts. */
struct Selection
{
    int from = 0, to = 0;
    bool any() const noexcept { return to > from; }
    bool operator== (const Selection&) const = default;
};

class Session final : private juce::AsyncUpdater,
                      private juce::Timer
{
public:
    Session();
    ~Session() override;

    Player player;

    //==============================================================================
    void load (const juce::File&);
    bool isLoading() const noexcept { return loading; }
    /** From the track, together with the song or right now. A second call with `now` doesn't wait for the song any longer. */
    void record (bool now);
    void stopRecording();
    bool isRecording() const noexcept { return recording; }
    double recordedSeconds() const noexcept { return (double) incoming.size() / 2.0 / juce::jmax (1.0, incomingRate); }

    const std::shared_ptr<const Source>& source() const noexcept { return now.source; }
    /** Why the last file didn't load, or the recording ended; empty when all is well. */
    juce::String problem() const { return error; }

    /** What the workshop made of the take. It may lag behind a change for a moment. nullptr without a take. */
    std::shared_ptr<const Outcome> outcome() const { return shown; }
    bool isWorking() const { return loading || workshop.busy(); }
    /** The outcome is about the take as it is after the last cut, so places in it can be trusted. */
    bool isShown() const { return shown != nullptr && now.source != nullptr && shown->cuts == now.cuts; }
    const Cuts& cuts() const noexcept { return now.cuts; }

    //==============================================================================
    // Cutting by hand
    void remove (Selection);
    void keepOnly (Selection);
    void silence (Selection);
    void fadeIn (Selection);
    void fadeOut (Selection);
    /** Cuts off what is empty before the first sound and after the last one has rung out. False if nothing is. */
    bool trimEnds();
    /** Only noise is to be heard there. An empty one: find it yourself again. */
    void learnNoise (Selection);
    bool knowsNoise() const noexcept { return now.silence.known(); }

    //==============================================================================
    // The beat
    void chooseReading (int);
    void setBpm (double);                           // looks for the beat again, at about this tempo. 0 = without a hint
    void setBeatsInBar (int);
    void moveBar (int beats);
    void useSongBpm();                              // the same count, but at the song's tempo
    /** The song's bar that the take's first bar falls on, from 1. */
    int startBar() const;
    void setStartBar (int);

    /** The song's, from the host. */
    void setSongBpm (double);
    double songBpm() const noexcept { return hostBpm; }        // 0 = unknown
    void setSongBeatsInBar (double);

    //==============================================================================
    // Settings, 0 to 1. Any thread, also the audio thread: from there they take effect with the next catchUp().
    void set (Setting, float);
    void catchUp() { if (settingsChanged) handleAsyncUpdate(); }
    float get (Setting s) const noexcept { return settings[s]; }
    static float standard (Setting) noexcept;
    bool isOn (Setting s) const noexcept { return settings[s] >= 0.5f; }

    //==============================================================================
    bool canUndo() const noexcept { return ! past.empty(); }
    bool canRedo() const noexcept { return ! future.empty(); }
    void undo() { travel (past, future); }
    void redo() { travel (future, past); }

    //==============================================================================
    /** The finished take as a WAV that begins on a bar. Empty if it can't be written. */
    juce::File writeWav (const juce::File& folder);
    static juce::File standardFolder();

    void save (juce::MemoryBlock&) const;
    bool restore (const void* data, size_t size);
    /** For rendering: the take has to be ready. */
    void waitUntilReady() { workshop.waitUntilDone(); }

    //==============================================================================
    /** Moments of what is heard to frames of the take after all cuts, and back. */
    int toTake (double seconds) const;
    double toHeard (int frame) const;
    /** The sound that is heard now, and its picture. */
    const AudioData* heard() const;
    const Peaks* picture() const;
    /** Listening to the take as it came in, to compare. */
    void setCompare (bool);
    bool compares() const noexcept { return compare; }
    /** The stretch of sound, or of silence, around a place: what a double-click selects. */
    Selection stretchAt (int frame) const;

    std::function<void()> onChange;                 // something the window shows
    std::function<void()> onEdit;                   // something the project has to save

private:
    /** All that undo has to bring back. The recording is shared, not copied. */
    struct Moment
    {
        std::shared_ptr<const Source> source;
        Cuts cuts;
        clean::Silence silence;
        double songBpm = 0.0, askedBpm = 0.0, fitBpm = 0.0;
        int reading = 0, beatsInBar = 0, barLater = 0;
        bool confirmed = false;
        double startBeat = 0.0;
        bool placedByHand = false;
        std::shared_ptr<const Analysis> known;      // only if it is about exactly these cuts
    };

    void handleAsyncUpdate() override;
    void timerCallback() override;
    void use (std::shared_ptr<const Source>);
    void arrive (std::shared_ptr<const Source>, const juce::String& problem, int ticket);
    Count count() const;
    void remember();
    void travel (std::vector<Moment>& from, std::vector<Moment>& to);
    template <typename Change> void cut (Selection, Change);
    clean::Silence noiseIn (Selection) const;
    void changed();
    void order();
    void place();
    void chooseVersion();
    bool warps() const { return isShown() && player.version == Version::paced && ! shown->strums.empty(); }

    Moment now;
    std::vector<Moment> past, future;
    juce::String error;

    std::atomic<float> settings[settingCount];
    std::atomic<bool> settingsChanged { false };
    std::atomic<double> hostBpm { 0.0 }, hostBeatsInBar { 4.0 };

    bool loading = false, recording = false, compare = false;
    std::vector<float> incoming;
    double incomingRate = 44100.0;
    int takes = 0;                                  // recorded in this instance, for their names

    std::mutex arrivalLock;                         // between the loader and the message thread only
    std::shared_ptr<const Source> arrived;
    juce::String arrivedProblem;
    bool hasArrived = false;
    std::atomic<int> wanted { 0 };

    std::shared_ptr<const Outcome> shown;
    Workshop workshop { player, [this] { triggerAsyncUpdate(); } };
    juce::ThreadPool loader { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Tahdistin loader") };
};

} // namespace julienne::tahdistin
