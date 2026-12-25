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
    ++wantedTurn;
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
    std::vector<std::shared_ptr<const Reversed>> parts;
    std::shared_ptr<const Sample> source;
    {
        const std::lock_guard<std::mutex> guard (arrivalLock);
        result = std::move (arrived);
        parts = std::move (arrivedTurned);
        arrivedTurned.clear();
        source = std::move (arrivedFor);
    }
    if (const auto l = loop(); l != nullptr && ! parts.empty() && source == file.sample)
    {
        turned.insert (turned.end(), parts.begin(), parts.end());
        rebuild (l->bpm);
        if (onChange)
            onChange();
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
    standard = {};                                          // another loop starts clean
    shapes.clear();
    use (std::move (*result), bpm);
    edited();
    if (onLoaded)
        onLoaded (first);
}

void Session::use (LoopFile&& next, double bpm)
{
    file = std::move (next);
    error.clear();
    turned.clear();
    rebuild (bpm, true);
}

void Session::rebuild (double bpm, bool wait)
{
    const auto next = makeLoop (file.sample, file.recorded, juce::jlimit (slowestBpm, fastestBpm, bpm), section);

    // Another BPM moves the cuts that are not on a hit. The slices stay the same ones.
    if (const auto now = loop(); now != nullptr && now->sample == next->sample && now->slices.size() == next->slices.size()
                                 && juce::exactlyEqual (now->section, next->section))
    {
        std::vector<std::pair<int, Shape>> moved;
        for (size_t i = 0; i < now->slices.size(); ++i)
            if (const auto s = shapes.find (now->slices[i].start); s != shapes.end() && now->slices[i].start != next->slices[i].start)
            {
                moved.push_back ({ next->slices[i].start, s->second });
                shapes.erase (s);
            }
        for (const auto& [at, s] : moved)
            shapes[at] = s;
    }

    std::vector<std::pair<int, int>> missing;
    for (Slice& slice : next->slices)
    {
        const auto own = shapes.find (slice.start);
        slice.shape = own != shapes.end() ? own->second : standard;
        if (! slice.shape.reverse)
            continue;

        auto ready = std::find_if (turned.begin(), turned.end(), [&] (const auto& t) { return t->from == slice.start && t->to == slice.end; });
        if (ready == turned.end() && wait)
            ready = turned.insert (turned.end(), reverse (*file.sample, slice.start, slice.end));
        if (ready == turned.end())
        {
            missing.push_back ({ slice.start, slice.end });
            continue;
        }
        slice.reversed = ready->get();
        next->reversed.push_back (*ready);
    }
    turned = next->reversed;                                // the rest is not needed any more

    instrument.setLoop (next);
    startTimer (250);
    reverseInBackground (std::move (missing));
}

void Session::reverseInBackground (std::vector<std::pair<int, int>> parts)
{
    const int ticket = ++wantedTurn;
    if (parts.empty())
        return;
    loader.addJob ([this, ticket, parts = std::move (parts), sample = file.sample]
    {
        std::vector<std::shared_ptr<const Reversed>> done;
        for (const auto& [from, to] : parts)
        {
            if (ticket != wantedTurn)
                return;
            done.push_back (reverse (*sample, from, to));
        }
        const std::lock_guard<std::mutex> guard (arrivalLock);
        if (ticket != wantedTurn)
            return;
        arrivedTurned = std::move (done);
        arrivedFor = sample;
        triggerAsyncUpdate();
    });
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
Shape Session::shapeOf (int slice) const
{
    const auto l = loop();
    return l != nullptr && slice >= 0 && slice < (int) l->slices.size() ? l->slices[(size_t) slice].shape : standard;
}

template <typename Change>
void Session::shape (int slice, Change change)
{
    const auto l = loop();
    if (l == nullptr || slice >= (int) l->slices.size())
        return;
    if (slice < 0)
    {
        change (standard);
        for (auto& [at, s] : shapes)
            change (s);
    }
    else
    {
        Shape s = shapeOf (slice);
        change (s);
        if (s == shapeOf (slice))
            return;
        shapes[l->slices[(size_t) slice].start] = s;
    }
    rebuild (l->bpm);
    edited();
}

void Session::setAttack (int slice, float seconds)
{
    shape (slice, [=] (Shape& s) { s.attack = juce::jlimit (0.0f, Shape::longestAttack, seconds); });
}

void Session::setDecay (int slice, float seconds)
{
    shape (slice, [=] (Shape& s) { s.decay = seconds > 0.0f ? juce::jlimit (Shape::shortestDecay, Shape::longestDecay, seconds) : 0.0f; });
}

void Session::setReverse (int slice, bool on)
{
    shape (slice, [=] (Shape& s) { s.reverse = on; });
}

void Session::setAttackCurve (int slice, float curve)
{
    shape (slice, [=] (Shape& s) { s.attackCurve = juce::jlimit (-1.0f, 1.0f, curve); });
}

void Session::setDecayCurve (int slice, float curve)
{
    shape (slice, [=] (Shape& s) { s.decayCurve = juce::jlimit (-1.0f, 1.0f, curve); });
}

//==============================================================================
namespace
{

juce::ValueTree toProject (const Shape& s, int at)
{
    juce::ValueTree t ("Shape");
    if (at >= 0)                                            // without a position: all the others
        t.setProperty ("at", at, nullptr);
    t.setProperty ("attack", s.attack, nullptr);
    t.setProperty ("decay", s.decay, nullptr);
    t.setProperty ("reverse", s.reverse, nullptr);
    t.setProperty ("attackCurve", s.attackCurve, nullptr);
    t.setProperty ("decayCurve", s.decayCurve, nullptr);
    return t;
}

Shape fromProject (const juce::ValueTree& t)
{
    const float attack = t["attack"], decay = t["decay"];
    Shape s;
    if (attack > 0.0f && attack <= Shape::longestAttack)
        s.attack = attack;
    if (decay >= Shape::shortestDecay && decay <= Shape::longestDecay)
        s.decay = decay;
    s.reverse = t["reverse"];
    auto curve = [&t] (const char* key, float& c)
    {
        if (const float x = t.getProperty (key, c); x >= -1.0f && x <= 1.0f)
            c = x;
    };
    curve ("attackCurve", s.attackCurve);
    curve ("decayCurve", s.decayCurve);
    return s;
}

} // namespace

void Session::save (juce::MemoryBlock& out) const
{
    juce::ValueTree t ("Julienne");
    t.setProperty ("punch", instrument.getPunch(), nullptr);
    t.setProperty ("section", section, nullptr);
    if (standard != Shape())
        t.appendChild (toProject (standard, -1), nullptr);
    for (const auto& [at, s] : shapes)
        t.appendChild (toProject (s, at), nullptr);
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

    auto amount = [&] (const char* key, float otherwise)
    {
        const float x = t.getProperty (key, otherwise);
        return x >= 0.0f && x <= 1.0f ? x : otherwise;   // also when it's no number at all
    };
    instrument.setPunch (amount ("punch", 1.0f));
    section = everyHit;                                 // the first test builds knew nothing else
    if (const double saved = t.getProperty ("section", everyHit); std::find (std::begin (sections), std::end (sections), saved) != std::end (sections))
        section = saved;

    standard = {};
    shapes.clear();
    for (const juce::ValueTree& child : t)
        if (child.hasType ("Shape"))
        {
            if (! child.hasProperty ("at"))
                standard = fromProject (child);
            else if (const int at = child["at"]; at >= 0)
                shapes[at] = fromProject (child);
        }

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
