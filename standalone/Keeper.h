/*
  ==============================================================================
    Tahdistin - Keeper.h

    What an FL Studio project is for the plugin: keeps the latest take, so that
    the app opens with it. It writes a second after a change, on a thread of its
    own. The recording is a file by itself and written only once; what was done
    to it is small and written each time. Every file is complete before it takes
    the place of the old one, so a crash costs no more than the last second.
  ==============================================================================
*/
#pragma once

#include "../tahdistin/Session.h"

namespace julienne::tahdistin
{

class Keeper final : private juce::Timer,
                     private juce::AsyncUpdater
{
public:
    Keeper (Session&, const juce::File& folder);
    ~Keeper() override;

    /** Opens the latest take. Returns what went wrong, or nothing, also when there is none yet. */
    juce::String open();

    /** Call it whenever something may have changed; it finds out what. */
    void look();
    /** Everything is on the disk after this. Returns why it isn't, or nothing. */
    juce::String finish();

    /** Why the take can't be kept right now, or nothing. */
    juce::String problem() const;
    std::function<void()> onProblem;                // it began, or it is over

private:
    /** Which state of the session the files have, to notice that they are out of date. */
    struct Mark
    {
        int edition = 0, order = -1;
        bool preliminary = false, hasWav = false;
        juce::File savedAs;
        bool operator== (const Mark&) const = default;
    };
    Mark mark() const;
    void timerCallback() override;
    void handleAsyncUpdate() override { if (onProblem) onProblem(); }
    void write (const Saved&);
    juce::String soundFile (const std::shared_ptr<const Source>&);
    static bool put (const juce::File&, const juce::MemoryBlock&);

    Session& session;
    const juce::File folder;
    Mark kept;

    // Only the writer's thread uses these.
    std::shared_ptr<const Source> written;          // is on the disk already
    juce::String writtenName;

    mutable std::mutex lock;
    juce::String trouble;
    juce::ThreadPool writer { juce::ThreadPoolOptions().withNumberOfThreads (1).withThreadName ("Tahdistin keeper") };
};

} // namespace julienne::tahdistin
