/*
  ==============================================================================
    Julienne - Session.h

    One instance of the plugin without its host and its window: the instrument,
    the loaded loop, the producer's settings, and saving them. Everything here
    belongs to the message thread, except for the instrument (see there).
  ==============================================================================
*/
#pragma once

#include "Instrument.h"
#include "LoopFile.h"

#include <juce_events/juce_events.h>

#include <map>
#include <mutex>

namespace julienne
{

class Session final : private juce::AsyncUpdater,
                      private juce::Timer
{
public:
    Session() = default;
    ~Session() override;

    Instrument instrument;

    //==============================================================================
    /** Reads the file in the background. If another one comes before it's done, only the last one counts. */
    void load (const juce::File&);
    bool isLoading() const noexcept { return loading; }

    /** nullptr until something is loaded. */
    std::shared_ptr<const Loop> loop() const { return instrument.loop(); }
    juce::String name() const { return file->name; }
    int recordedFrames() const noexcept { return file->recorded; }

    /** Why the last file didn't load; empty when it did. */
    juce::String problem() const { return error; }

    //==============================================================================
    void setBpm (double);
    void setSlices (int count);                     // fewestSlices to mostAskedFor
    double detectedBpm() const noexcept { return file->tempo.bpm; }
    int getSlices() const noexcept { return count; }

    /** The producer's own cuts stay until another number of slices is chosen. All three snap to a
        hit within `reach` frames, and keep `closestCuts` seconds to their neighbours. */
    static constexpr double closestCuts = 0.02;
    bool hasOwnCuts() const noexcept { return ! cuts.empty(); }
    void moveCut (int slice, int frame, int reach);     // the cut a slice starts with; the first one stays
    int addCut (int frame, int reach);                  // returns the new slice, or -1 if there is no room
    void removeCut (int slice);
    void setPunch (float);
    void setTails (float);
    void setPitch (int semitones);                  // belongs to the loop: another one starts at 0

    /** Which slices a change is for. */
    struct Slices
    {
        Slices (int one) : list { one } {}
        Slices (std::vector<int> several) : list (std::move (several)) {}
        std::vector<int> list;
    };

    /** What the producer does to one slice, to several, or to all of them at once. Belongs to the place of the cut, so it is
        still there after a look at more or fewer slices. */
    static constexpr int allSlices = -1;
    Shape shapeOf (int slice) const;
    void setAttack (const Slices&, float seconds);
    void setDecay (const Slices&, float seconds);   // 0 = none
    void setReverse (const Slices&, bool);
    void setAttackCurve (const Slices&, float);     // -1..1, see Shape
    void setDecayCurve (const Slices&, float);

    //==============================================================================
    /** Everything above can be undone, loading too. What happens between hold (true) and hold (false) is one step:
        a drag, however long it takes. */
    void hold (bool);
    bool canUndo() const noexcept { return ! past.empty(); }
    bool canRedo() const noexcept { return ! future.empty(); }
    void undo() { travel (past, future); }
    void redo() { travel (future, past); }

    //==============================================================================
    void save (juce::MemoryBlock&) const;
    /** Waits until the sound is there: a host may start to render right after this. */
    bool restore (const void* data, size_t size);

    //==============================================================================
    std::function<void()> onChange;                 // something the window shows
    std::function<void()> onEdit;                   // something the project has to save
    std::function<void (bool first)> onLoaded;      // by the producer, not from a project. first: into an empty instance

private:
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void use (std::shared_ptr<const LoopFile>, double bpm);
    /** wait: for reversed slices that are not ready yet. Without it they follow as soon as they are.
        carry: shapes along with cuts that move because the BPM does. */
    void rebuild (double bpm, bool wait = false, bool carry = false);
    void reverseInBackground (std::vector<std::pair<int, int>> parts);
    template <typename Change> void shape (const char* what, const Slices&, Change);
    int snapped (int frame, int reach) const;
    std::vector<int> cutsNow() const;

    /** All that undo has to bring back. The sound is shared, not copied. */
    struct Moment
    {
        std::shared_ptr<const LoopFile> file;
        double bpm = 0.0;
        int count = standardSlices;
        std::vector<int> cuts;
        Shape standard;
        std::map<int, Shape> shapes;
        float punch = 1.0f;
        float tails = 0.0f;
        int pitch = 0;
    };
    Moment now() const;
    /** Call before a change. The same change to the same slices again, in one drag or right after, is one step. */
    void remember (const juce::String& what);
    void travel (std::vector<Moment>& from, std::vector<Moment>& to);
    void edited();

    std::shared_ptr<const LoopFile> file = std::make_shared<const LoopFile>();
    juce::String error;
    int count = standardSlices;                     // what was asked for; a loop with few hits has fewer
    std::vector<int> cuts;                          // empty = found by makeLoop
    bool loading = false;

    std::vector<Moment> past, future;
    juce::String lastChange;
    juce::uint32 lastChangeAt = 0;
    bool held = false;

    Shape standard;                                 // of slices that were never touched themselves
    std::map<int, Shape> shapes;                    // by the position of the cut
    std::vector<std::shared_ptr<const Reversed>> turned;        // what the current loop needs
    std::atomic<int> wantedTurn { 0 };

    std::mutex arrivalLock;                         // between the loader and the message thread only
    std::unique_ptr<LoopFile> arrived;
    std::vector<std::shared_ptr<const Reversed>> arrivedTurned;
    std::shared_ptr<const Sample> arrivedFor;
    std::atomic<int> wanted { 0 };
    juce::ThreadPool loader { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Julienne loader") };
};

} // namespace julienne
