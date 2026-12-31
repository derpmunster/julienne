/*
  ==============================================================================
    Tahdistin - Session.h

    One instance of the plugin or the app without its host and its window: the
    take, what was done to it, undoing that, and saving it in the project.
    Everything here belongs to the message thread, except for `player` and the
    settings, which the host may change from anywhere.
  ==============================================================================
*/
#pragma once

#include "Pcm.h"
#include "Workshop.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace julienne::tahdistin
{

constexpr double longestTake = 1800.0;              // seconds: twenty takes of a minute, with all the waiting between them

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
enum Setting { settingOn, settingTiming, settingLoudness, settingExtreme, settingNoise, settingClicks, settingPeaks, settingWithSong, settingClean, settingCount };

/** What was done to the last take, to do it to the next one as well. How strongly is in the settings, which stay. */
struct Habit
{
    bool cleaned = false, trimmed = false, quantized = false;
    int beatsInBar = 0;                             // chosen by hand, 0 = as found
    bool any() const noexcept { return cleaned || trimmed || quantized; }
};

/** Everything that is saved, in a form that any thread can write to the disk. */
struct Saved
{
    juce::ValueTree state;                          // without the sound
    std::shared_ptr<const Source> source;           // which has it, or nullptr without a take
};

/** A tree as bytes that can be checked for damage. */
juce::MemoryBlock seal (const juce::ValueTree&);
/** Not valid if there is any. */
juce::ValueTree unseal (const void* data, size_t size);
juce::int64 checksum (const void* data, size_t size);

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
    /** What load can read: "*.wav;*.mp3" and so on. */
    static juce::String extensions();
    static juce::String unreadable (const juce::String& fileName);
    bool isLoading() const noexcept { return loading; }
    /** From the track, together with the song or right now. A second call with `now` doesn't wait for the song any longer. */
    void record (bool now);
    void stopRecording();
    bool isRecording() const noexcept { return recording; }
    double recordedSeconds() const noexcept { return (double) incoming.size() / 2.0 / juce::jmax (1.0, incomingRate); }
    /** The recording comes straight from a sound card, where a guitar is plugged into one of two inputs. If the other
        one has nothing but its own noise, the guitar becomes a mono take instead of one that is heard on one side. */
    bool eachSideAnInput = false;

    const std::shared_ptr<const Source>& source() const noexcept { return now.source; }
    /** Why the last file didn't load, or the recording ended; empty when all is well. */
    juce::String problem() const { return error; }
    /** Something else that went wrong around the take. It is shown until the next take is asked for. */
    void complain (const juce::String&);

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
    /** When it was false: there may be something, but its noise is too loud to be told from the playing. */
    bool endsAreUnclear() const noexcept { return unclearEnds; }
    //==============================================================================
    // Several takes in one recording. Looking for them changes nothing.
    /** Looks through the take as it is. If one of its takes was kept, through everything there was before that. */
    void lookForTakes();
    bool looksForTakes() const noexcept { return ! now.takesIn.all().empty(); }
    /** nullptr = not asked for, or still looking. */
    const FoundTakes* takes() const { return looksForTakes() && shown != nullptr && shown->takes != nullptr && shown->takes->in == now.takesIn && juce::exactlyEqual (shown->takes->pause, now.pause) ? shown->takes.get() : nullptr; }
    /** Seconds without a strum that end a take. 0 = found out from the recording. */
    void setPause (double);
    double pause() const noexcept { return now.pause; }
    /** Removes everything but this one. Then another one takes its place. */
    void keepTake (int);
    /** Brings the whole recording back. */
    void keepAllTakes();
    /** Which one is kept. -1 = none, or it was cut since. */
    int keptTake() const noexcept { return now.kept >= 0 && now.cuts == now.keptAs ? now.kept : -1; }
    /** What was cut, silenced, faded or left as played, for the paper. */
    std::vector<Change> changesMade() const;
    /** Where one of them is, as long as all are there. */
    Selection placeOfTake (int) const;

    //==============================================================================
    /** Takes noise, crackle and spikes away, and the empty ends if they are to go. Or gives all of it back. */
    void clean (bool);
    /** Something is taken away now. */
    bool isCleaned() const noexcept { return now.source != nullptr && cleans(); }
    /** By that button, and not only because an amount was turned. */
    bool isCleanPressed() const noexcept { return isCleaned() && now.cleanPressed; }
    /** Whether clean() cuts the empty ends as well. After it, this cuts them or puts them back at once. */
    void setCutsEnds (bool);
    bool cutsEnds() const noexcept { return now.cutsEnds; }
    /** Seconds that the last change cut from the start and from the end. */
    std::pair<double, double> endsCut() const noexcept { return lastEnds; }
    /** Seconds by which the end of the last cut was moved, so that the bars on both sides of it meet. */
    double cutMoved() const noexcept { return lastMoved; }
    /** Only noise is to be heard there. An empty one: find it yourself again. */
    void learnNoise (Selection);
    bool knowsNoise() const noexcept { return now.silence.known(); }
    /** It was shown by hand, and not found while the ends were cut. */
    bool isNoiseChosen() const noexcept { return now.noiseByHand; }

    //==============================================================================
    // The beat. A take stays as it came in until somebody asks for more.
    /** Looks for the tempo and the bars. Nothing is moved by that. */
    void detect();
    bool isDetected() const noexcept { return now.listens; }
    /** Moves the strums, or lets them be where they were played. The count is taken as it is, sure or not; when it is
        changed afterwards, the strums go back until this is asked for again. */
    /** exactly: at the song's tempo and not at its own, if they are close to each other. */
    void quantize (bool, bool exactly = false);
    bool isQuantized() const { return isOn (settingOn) && now.source != nullptr && (! isShown() || shown->sure); }
    bool canQuantize() const { return isShown() && ! shown->preliminary && ! shown->correction.moves.empty(); }
    /** The beats of what is heard. */
    const Pulse& pulse() const { return steady() ? shown->sound->steady : shown->sound->played; }
    /** 0 = whatever is found. */
    int beatsInBar() const noexcept { return now.beatsInBar; }
    void chooseReading (int);
    void setBpm (double, bool roughly = false);     // looks for the beat again, at about this tempo. 0 = without a hint
                                                    // roughly: tapped, so the take keeps the tempo that it really has
    void setBeatsInBar (int);
    void moveBar (int beats);
    void useSongBpm (bool = true);                  // the same count, but at the song's tempo, or at its own again
    bool canUseSongBpm() const { return isShown() && hostBpm > 0.0 && shown->correction.bpm > 0.0 && std::abs (shown->correction.bpm / hostBpm - 1.0) < 0.08; }
    /** Which strict places a beat has: 2, 3 or 4, and 0 for whatever is played. */
    void setGrid (int);
    int grid() const noexcept { return now.grid; }
    /** The strums there stay as they were played. A second time they don't. False if that is what it did. */
    bool leaveAsPlayed (Selection);
    std::vector<Selection> leftAsPlayed() const;
    /** What was done to the take before this one, all at once. */
    void sameAsLast();
    const Habit& habit() const noexcept { return last; }
    /** The song's bar that the take's first bar falls on, from 1. */
    int startBar() const;
    void setStartBar (int);

    /** The song's, from the host or typed in the app. 0 = unknown. */
    void setSongBpm (double);
    double songBpm() const noexcept { return hostBpm; }        // 0 = unknown
    void setSongBeatsInBar (double);

    //==============================================================================
    // Settings, 0 to 1. Any thread, also the audio thread: from there they take effect with the next catchUp().
    void set (Setting, float);
    /** By hand, from the window: that can be undone. begins = another step, and not more of the same turn. */
    void adjust (Setting, float, bool begins);
    /** Several of them at once, under one name. */
    void adjust (const std::vector<std::pair<Setting, float>>&, const juce::String& name);
    /** The take went to the song as a clip, so it doesn't play there as well. The next take does again. */
    void stopPlayingWithSong();
    void catchUp() { if (settingsChanged) handleAsyncUpdate(); }
    float get (Setting s) const noexcept { return settings[s]; }
    static float standard (Setting) noexcept;
    bool isOn (Setting s) const noexcept { return settings[s] >= 0.5f; }

    //==============================================================================
    bool canUndo() const noexcept { return ! past.empty(); }
    bool canRedo() const noexcept { return ! future.empty(); }
    void undo() { travel (past, future); }
    void redo() { travel (future, past); }
    /** What they take back or do again. */
    juce::String undoName() const { return past.empty() ? juce::String() : past.back().what; }
    juce::String redoName() const { return future.empty() ? juce::String() : future.back().what; }

    //==============================================================================
    /** The finished take as a WAV that begins on a bar. Empty if it can't be written. */
    juce::File writeWav (const juce::File& folder);
    /** The same, over whatever has that name. What was there stays if it can't be written. */
    bool writeWavAs (const juce::File&);
    /** A name in that folder that nothing has yet. */
    juce::File freeName (const juce::File& folder, const juce::String& ending) const;
    /** The file that Save keeps up to date, if this take has one. Never the recording that was loaded. */
    juce::File savedAs() const { return savedFor != nullptr && savedFor == now.source ? savedFile : juce::File(); }
    void setSavedAs (const juce::File& f) { savedFile = f; savedFor = now.source; if (onEdit) onEdit(); }
    static juce::File standardFolder();
    /** Cut, counted or cleaned by hand since it came in. The settings don't count: the next take gets them too. */
    bool isWorkedOn() const;
    /** A WAV was written since the last of that. */
    bool hasWav() const noexcept { return edits == editsInWav; }

    void save (juce::MemoryBlock&) const;
    bool restore (const void* data, size_t size);
    Saved saved() const;
    /** Another number after every change to the take or the settings. */
    int edition() const noexcept { return changes; }
    /** The sound is what Source::packed was. */
    bool restore (const juce::ValueTree& state, juce::MemoryBlock sound);
    /** For rendering: the take has to be ready. */
    void waitUntilReady() { workshop.waitUntilDone(); }
    /** A recording that has just ended, or a file, is there as the take after this. */
    void waitUntilLoaded();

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

    /** The name of what the takes are for, chosen in the window. It stays for the next ones and is saved. */
    juce::String purpose;

    std::function<void()> onChange;                 // something the window shows
    std::function<void()> onEdit;                   // something the project has to save

private:
    /** All that undo has to bring back. The recording is shared, not copied. */
    struct Moment
    {
        std::shared_ptr<const Source> source;
        Cuts cuts;
        clean::Silence silence;
        bool noiseByHand = false;
        double songBpm = 0.0, askedBpm = 0.0, fitBpm = 0.0;     // fit: 0 = as it comes, below 0 = its own
        bool tapped = false;
        int reading = 0, beatsInBar = 0, barLater = 0;
        bool listens = false, confirmed = false;
        bool evenBars = false;                      // up to 0.2.0 a take that wasn't paced lay on even bars all the same
        bool countedBefore = false;                 // up to 0.3.1 a count that the strums don't keep to moved nothing
        bool stretchedBefore = false;               // up to 0.6.0 loose sixteenths could come out uneven, and Julienne stretched them
        double startBeat = 0.0;
        bool placedByHand = false;
        std::shared_ptr<const Analysis> known;      // only if it is about exactly these cuts
        bool cleanPressed = false, cutsEnds = true;
        Cuts withEnds, withoutEnds;                 // before and after they were cut off, as long as nothing else was cut since
        int grid = 0;
        std::vector<clean::Silence> asPlayed;       // in the recording
        Cuts takesIn, keptAs;                       // what was looked through for takes, and what is left with one of them
        int kept = -1;
        double pause = 0.0;
        Heard heard;                                // from all takes, to count the one that is kept
        float values[settingCount] {};              // the settings as they were
        juce::String what;                          // what was done to it then
    };

    void handleAsyncUpdate() override;
    void timerCallback() override;
    void use (std::shared_ptr<const Source>);
    void arrive (std::shared_ptr<const Source>, const juce::String& problem, int ticket);
    Count count() const;
    bool steady() const { return isOn (settingOn) || now.evenBars; }
    void note();
    void askAgain();
    void remember (const juce::String& what);
    bool cleans() const noexcept { return isOn (settingClean) && (get (settingNoise) > 0.0f || get (settingClicks) > 0.0f || get (settingPeaks) > 0.0f); }
    void restoreEnds();
    Habit done() const;
    void travel (std::vector<Moment>& from, std::vector<Moment>& to);
    template <typename Change> void cut (const juce::String& what, Selection, Change);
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

    bool loading = false, recording = false, compare = false, unclearEnds = false;
    bool joined = false;                            // what is done now belongs to the step before
    bool stoppedBySending = false;                  // Play with song
    Habit last;
    std::pair<double, double> lastEnds;
    double lastMoved = 0.0;
    std::vector<float> incoming;
    double incomingRate = 44100.0;
    int recordings = 0;                             // recorded in this instance, for their names

    std::mutex arrivalLock;                         // between the loader and the message thread only
    std::shared_ptr<const Source> arrived;
    juce::String arrivedProblem;
    bool hasArrived = false;
    std::atomic<int> wanted { 0 };

    int changes = 0;
    juce::File savedFile;
    std::shared_ptr<const Source> savedFor;
    int edits = 0, editsInWav = -1;                 // of the take alone, to know which of them a WAV has

    std::shared_ptr<const Outcome> shown;
    Workshop workshop { player, [this] { triggerAsyncUpdate(); } };
    juce::ThreadPool loader { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Tahdistin loader") };
};

} // namespace julienne::tahdistin
