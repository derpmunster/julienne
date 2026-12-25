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
    void rebuild (double bpm);
    void edited();

    LoopFile file;
    juce::String error;
    double section = standardSection;
    bool loading = false;

    std::mutex arrivalLock;                         // between the loader and the message thread only
    std::unique_ptr<LoopFile> arrived;
    std::atomic<int> wanted { 0 };
    juce::ThreadPool loader { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Julienne loader") };
};

} // namespace julienne
