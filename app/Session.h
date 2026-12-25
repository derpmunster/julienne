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
    juce::String name() const { return file.name; }
    int recordedFrames() const noexcept { return file.recorded; }

    /** Why the last file didn't load; empty when it did. */
    juce::String problem() const { return error; }

    //==============================================================================
    void setBpm (double);
    void setSection (double beats);                 // one of julienne::sections
    double getSection() const noexcept { return section; }
    void setPunch (float);

    /** What the producer does to one slice, or to all of them at once. Belongs to the place of the cut, so it is
        still there after a look at other section lengths. */
    static constexpr int allSlices = -1;
    Shape shapeOf (int slice) const;
    void setAttack (int slice, float seconds);
    void setDecay (int slice, float seconds);       // 0 = none
    void setReverse (int slice, bool);
    void setAttackCurve (int slice, float);         // -1..1, see Shape
    void setDecayCurve (int slice, float);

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
    void use (LoopFile&&, double bpm);
    /** wait: for reversed slices that are not ready yet. Without it they follow as soon as they are. */
    void rebuild (double bpm, bool wait = false);
    void reverseInBackground (std::vector<std::pair<int, int>> parts);
    template <typename Change> void shape (int slice, Change);
    void edited();

    LoopFile file;
    juce::String error;
    double section = standardSection;
    bool loading = false;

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
