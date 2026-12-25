#include "Session.h"

namespace julienne
{

namespace
{
constexpr int stateMark = 0x4e4c554a;       // "JULN"
constexpr int stateVersion = 1;

/** FNV-1a. Projects do get damaged, and JUCE's reader can take minutes over a tree of nonsense. */
juce::int64 checksum (const void* data, size_t size)
{
    juce::uint64 sum = 14695981039346656037u;
    for (const auto* p = static_cast<const juce::uint8*> (data), *end = p + size; p != end; ++p)
        sum = (sum ^ *p) * 1099511628211u;
    return (juce::int64) sum;
}
}

Session::~Session()
{
    ++wanted;                               // what is still loading is for nobody
    loader.removeAllJobs (true, -1);
    cancelPendingUpdate();
}

//==============================================================================
void Session::load (const juce::File& source)
{
    const int ticket = ++wanted;
    loading = true;
    loader.addJob ([this, source, ticket, bpm = instrument.tempo()]
    {
        if (ticket != wanted)
            return;
        auto result = std::make_unique<LoopFile> (LoopFile::fromDisk (source, bpm));
        const std::lock_guard<std::mutex> guard (arrivalLock);
        if (ticket != wanted)
            return;
        arrived = std::move (result);
        triggerAsyncUpdate();
    });
    if (onChange)
        onChange();
}

void Session::handleAsyncUpdate()
{
    std::unique_ptr<LoopFile> result;
    {
        const std::lock_guard<std::mutex> guard (arrivalLock);
        result = std::move (arrived);
    }
    if (result == nullptr)
        return;

    loading = false;
    if (result->sample == nullptr)
    {
        error = result->name + ": " + result->error;       // the loop that is there stays
        if (onChange)
            onChange();
        return;
    }

    const bool first = loop() == nullptr;
    const double bpm = result->tempo.bpm;
    use (std::move (*result), bpm);
    edited();
    if (onLoaded)
        onLoaded (first);
}

void Session::use (LoopFile&& next, double bpm)
{
    file = std::move (next);
    error.clear();
    rebuild (bpm);
}

void Session::rebuild (double bpm)
{
    instrument.setLoop (makeLoop (file.sample, file.recorded, juce::jlimit (slowestBpm, fastestBpm, bpm), section));
    startTimer (250);
}

/** Frees a replaced loop once its last note has faded, then sleeps again. */
void Session::timerCallback()
{
    if (instrument.tidy() == 0)
        stopTimer();
}

//==============================================================================
void Session::edited()
{
    if (onEdit)
        onEdit();
    if (onChange)
        onChange();
}

void Session::setBpm (double bpm)
{
    if (const auto l = loop(); l != nullptr && bpm >= slowestBpm && bpm <= fastestBpm && ! juce::exactlyEqual (bpm, l->bpm))
    {
        rebuild (bpm);
        edited();
    }
}

void Session::setSection (double beats)
{
    if (juce::exactlyEqual (beats, section))
        return;
    section = beats;
    if (const auto l = loop())
        rebuild (l->bpm);
    edited();
}

void Session::setPunch (float amount)
{
    if (juce::exactlyEqual (amount, instrument.getPunch()))
        return;
    instrument.setPunch (amount);
    edited();
}

//==============================================================================
void Session::save (juce::MemoryBlock& out) const
{
    juce::ValueTree t ("Julienne");
    t.setProperty ("punch", instrument.getPunch(), nullptr);
    t.setProperty ("section", section, nullptr);
    if (const auto l = loop())
    {
        t.setProperty ("bpm", l->bpm, nullptr);
        t.appendChild (file.toProject(), nullptr);
    }
    else if (file.path.isNotEmpty())                    // it was missing when the project was opened: keep looking for it next time
    {
        t.setProperty ("bpm", file.tempo.bpm, nullptr);
        t.appendChild (file.toProject(), nullptr);
    }

    juce::MemoryOutputStream content;
    t.writeToStream (content);

    juce::MemoryOutputStream stream (out, false);
    stream.writeInt (stateMark);
    stream.writeInt (stateVersion);
    stream.writeInt64 (checksum (content.getData(), content.getDataSize()));
    stream.write (content.getData(), content.getDataSize());
}

bool Session::restore (const void* data, size_t size)
{
    constexpr size_t header = 16;
    juce::MemoryInputStream stream (data, size, false);
    if (size <= header || stream.readInt() != stateMark || stream.readInt() < 1
        || stream.readInt64() != checksum (static_cast<const char*> (data) + header, size - header))
    {
        error = "This project's Julienne data is damaged, so its loop is missing.";
        if (onChange)
            onChange();
        return false;
    }
    const juce::ValueTree t = juce::ValueTree::readFromStream (stream);
    if (! t.hasType ("Julienne"))
        return false;

    ++wanted;                                           // a file still on its way belongs to what was there before
    {
        const std::lock_guard<std::mutex> guard (arrivalLock);
        arrived.reset();
    }
    loading = false;
    error.clear();

    auto amount = [&] (const char* key, float standard)
    {
        const float x = t.getProperty (key, standard);
        return x >= 0.0f && x <= 1.0f ? x : standard;   // also when it's no number at all
    };
    instrument.setPunch (amount ("punch", 1.0f));
    section = everyHit;                                 // the first test builds knew nothing else
    if (const double saved = t.getProperty ("section", everyHit); std::find (std::begin (sections), std::end (sections), saved) != std::end (sections))
        section = saved;

    double bpm = t.getProperty ("bpm", 120.0);
    if (! (bpm >= slowestBpm && bpm <= fastestBpm))
        bpm = 120.0;

    const juce::ValueTree sound = t.getChildWithName ("Sound");
    LoopFile next = sound.isValid() ? LoopFile::fromProject (sound) : LoopFile();
    if (next.sample != nullptr)
        use (std::move (next), bpm);
    else
    {
        error = next.error;
        file = std::move (next);
        file.tempo.bpm = bpm;
        instrument.setLoop (nullptr);
        startTimer (250);
    }

    if (onChange)
        onChange();
    return true;
}

} // namespace julienne
