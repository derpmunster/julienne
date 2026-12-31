#include "Keeper.h"

namespace julienne::tahdistin
{

namespace
{

constexpr const char* stateName = "Latest take.tahdistin";

juce::String nameOf (const juce::MemoryBlock& sound)
{
    return "Recording " + juce::String::toHexString (checksum (sound.getData(), sound.getSize())) + ".flac";
}

} // namespace

Keeper::Keeper (Session& s, const juce::File& f) : session (s), folder (f), kept (mark()) {}

Keeper::~Keeper()
{
    stopTimer();
    writer.removeAllJobs (false, -1);
    cancelPendingUpdate();
}

//==============================================================================
juce::String Keeper::open()
{
    const juce::File file = folder.getChildFile (stateName);
    if (! file.existsAsFile())
        return {};
    juce::MemoryBlock bytes, sound;
    file.loadFileAsData (bytes);
    const juce::ValueTree state = unseal (bytes.getData(), bytes.getSize());
    const juce::String name = state.getChildWithName ("Take")["sound"].toString();
    const bool whole = state.isValid() && (name.isEmpty() || (folder.getChildFile (name).loadFileAsData (sound) && nameOf (sound) == name));
    if (! whole || ! session.restore (state, std::move (sound)) || (name.isNotEmpty() && session.source() == nullptr))
    {
        // Out of the way of the next take: somebody may still want to save something from them.
        const juce::File aside = folder.getSiblingFile ("Damaged take").getNonexistentSibling();
        return "The latest take is damaged and can't be opened. Its files are in " + (folder.moveFileTo (aside) ? aside : folder).getFullPathName() + ".";
    }
    written = session.source();
    writtenName = name;
    kept = mark();
    return {};
}

Keeper::Mark Keeper::mark() const
{
    const auto o = session.outcome();
    return { session.edition(), o != nullptr ? o->order : -1, o != nullptr && o->preliminary, session.hasWav(), session.savedAs() };
}

void Keeper::look()
{
    if (! isTimerRunning() && ! (mark() == kept))
        startTimer (1000);
}

void Keeper::timerCallback()
{
    stopTimer();
    kept = mark();
    writer.addJob ([this, s = session.saved()] { write (s); });
}

juce::String Keeper::finish()
{
    if (isTimerRunning() || ! (mark() == kept) || problem().isNotEmpty())
        timerCallback();
    while (writer.getNumJobs() > 0)
        juce::Thread::sleep (2);
    return problem();
}

juce::String Keeper::problem() const
{
    const std::lock_guard<std::mutex> guard (lock);
    return trouble;
}

//==============================================================================
/** Whatever stops the computer in the middle of this, either the old file is there or the new one. */
bool Keeper::put (const juce::File& file, const juce::MemoryBlock& bytes)
{
    const juce::TemporaryFile next (file, juce::TemporaryFile::useHiddenFile);
    {
        juce::FileOutputStream stream (next.getFile());
        if (! stream.openedOk() || ! stream.write (bytes.getData(), bytes.getSize()))
            return false;
        stream.flush();
        if (stream.getStatus().failed())
            return false;
    }
    return next.overwriteTargetFileWithTemporary();
}

/** The name of the file with the recording, which is there after this, or nothing. */
juce::String Keeper::soundFile (const std::shared_ptr<const Source>& source)
{
    if (source != written)
    {
        const juce::String name = nameOf (source->packed);
        const juce::File file = folder.getChildFile (name);
        if (file.getSize() != (juce::int64) source->packed.getSize() && ! put (file, source->packed))
            return {};
        written = source;
        writtenName = name;
    }
    return writtenName;
}

/** On the writer's thread. */
void Keeper::write (const Saved& s)
{
    juce::String why;
    juce::String sound;
    if (! folder.createDirectory())
        why = "Tahdistin can't write to " + folder.getFullPathName() + ".";
    else if (s.source != nullptr && s.source->packed.isEmpty())
        why = "it is too large.";
    else if (s.source != nullptr && (sound = soundFile (s.source)).isEmpty())
        why = "the disk is full or can't be written to.";
    else
    {
        if (s.source != nullptr)
            s.state.getChildWithName ("Take").setProperty ("sound", sound, nullptr);
        if (! put (folder.getChildFile (stateName), seal (s.state)))
            why = "the disk is full or can't be written to.";
        else
            for (const juce::File& old : folder.findChildFiles (juce::File::findFiles, false, "*Recording *.flac;*Latest take*.tahdistin"))
                if (old.getFileName() != sound && old.getFileName() != stateName)
                    old.deleteFile();           // of a take before, or left half written by a crash
    }
    const std::lock_guard<std::mutex> guard (lock);
    if (std::exchange (trouble, why) != why)
        triggerAsyncUpdate();
}

} // namespace julienne::tahdistin
