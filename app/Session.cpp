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
    if (const auto l = loop(); l != nullptr && ! parts.empty() && source == file->sample)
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
    if (first)
        past.clear();                                       // there is nothing worth going back to
    else
        remember ({});
    cuts.clear();
    standard = {};                                          // another loop starts clean
    shapes.clear();
    instrument.setPitch (0);
    use (std::make_shared<const LoopFile> (std::move (*result)), bpm);
    edited();
    if (onLoaded)
        onLoaded (first);
}

void Session::use (std::shared_ptr<const LoopFile> next, double bpm)
{
    file = std::move (next);
    error.clear();
    turned.clear();
    rebuild (bpm, true);
}

void Session::rebuild (double bpm, bool wait, bool carry)
{
    const auto next = makeLoop (file->sample, file->recorded, juce::jlimit (slowestBpm, fastestBpm, bpm), count, cuts);

    // Another BPM moves the cuts that are not on a hit. The slices stay the same ones.
    if (const auto now = loop(); carry && cuts.empty() && now != nullptr && now->sample == next->sample && now->slices.size() == next->slices.size())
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
            ready = turned.insert (turned.end(), reverse (*file->sample, slice.start, slice.end));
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
    loader.addJob ([this, ticket, parts = std::move (parts), sample = file->sample]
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
        remember ("bpm");
        rebuild (bpm, false, true);
        edited();
    }
}

void Session::setSlices (int number)
{
    number = juce::jlimit (fewestSlices, mostAskedFor, number);
    if (number == count && cuts.empty())
        return;
    remember ("slices");
    count = number;
    cuts.clear();
    if (const auto l = loop())
        rebuild (l->bpm);
    edited();
}

void Session::setPunch (float amount)
{
    if (juce::exactlyEqual (amount, instrument.getPunch()))
        return;
    remember ("punch");
    instrument.setPunch (amount);
    edited();
}

void Session::setTails (float amount)
{
    if (juce::exactlyEqual (amount, instrument.getTails()))
        return;
    remember ("tails");
    instrument.setTails (amount);
    edited();
}

void Session::setPitch (int semitones)
{
    if (semitones == instrument.getPitch())
        return;
    remember ("pitch");
    instrument.setPitch (semitones);
    edited();
}

//==============================================================================
std::vector<int> Session::cutsNow() const
{
    std::vector<int> out;
    if (const auto l = loop())
        for (const Slice& s : l->slices)
            out.push_back (s.start);
    return out;
}

int Session::snapped (int frame, int reach) const
{
    int best = frame, off = reach + 1;
    for (const Hit& h : file->sample->hits)
        if (std::abs (h.position - frame) < off)
        {
            best = h.position;
            off = std::abs (h.position - frame);
        }
    return best;
}

void Session::moveCut (int slice, int frame, int reach)
{
    const auto l = loop();
    if (l == nullptr || slice < 1 || slice >= (int) l->slices.size())
        return;
    const int apart = (int) std::ceil (closestCuts * l->sample->audio.sampleRate);
    const int first = l->slices[(size_t) slice - 1].start + apart, last = l->slices[(size_t) slice].end - apart;
    const int from = l->slices[(size_t) slice].start;
    if (first > last)
        return;
    int to = snapped (frame, reach);
    if (to < first || to > last)
        to = juce::jlimit (first, last, frame);
    if (to == from)
        return;

    remember ("move " + juce::String (slice));
    cuts = cutsNow();
    cuts[(size_t) slice] = to;
    shapes.erase (to);                                      // left from another section length
    if (const auto s = shapes.find (from); s != shapes.end())
    {
        shapes[to] = s->second;
        shapes.erase (s);
    }
    rebuild (l->bpm);
    edited();
}

int Session::addCut (int frame, int reach)
{
    const auto l = loop();
    if (l == nullptr || (int) l->slices.size() >= mostSlices)
        return -1;
    const int apart = (int) std::ceil (closestCuts * l->sample->audio.sampleRate);
    auto fits = [&] (int at)
    {
        return at >= 0 && at <= l->length - apart
            && std::none_of (l->slices.begin(), l->slices.end(), [&] (const Slice& s) { return std::abs (s.start - at) < apart; });
    };
    int at = snapped (frame, reach);
    if (! fits (at))
        at = frame;
    if (! fits (at))
        return -1;

    remember ({});
    auto next = cutsNow();
    const auto place = next.insert (std::upper_bound (next.begin(), next.end(), at), at);
    const int slice = (int) std::distance (next.begin(), place);
    shapes[at] = shapeOf (slice - 1);                       // both halves sound as the whole did
    cuts = std::move (next);
    rebuild (l->bpm);
    edited();
    return slice;
}

void Session::removeCut (int slice)
{
    const auto l = loop();
    if (l == nullptr || slice < 1 || slice >= (int) l->slices.size())
        return;
    remember ({});
    cuts = cutsNow();
    shapes.erase (cuts[(size_t) slice]);
    cuts.erase (cuts.begin() + slice);
    rebuild (l->bpm);
    edited();
}

//==============================================================================
Session::Moment Session::now() const
{
    const auto l = loop();
    return { file, l != nullptr ? l->bpm : 0.0, count, cuts, standard, shapes, instrument.getPunch(), instrument.getTails(), instrument.getPitch() };
}

void Session::hold (bool on)
{
    held = on;
    lastChange.clear();
}

void Session::remember (const juce::String& what)
{
    const juce::uint32 time = juce::Time::getMillisecondCounter();
    const bool same = what.isNotEmpty() && what == lastChange && (held || time - lastChangeAt < 700);
    lastChange = what;
    lastChangeAt = time;
    if (same)
        return;

    future.clear();
    past.push_back (now());
    if (past.size() > 200)
        past.erase (past.begin());

    // One loop back is a mistake put right. More of them would only fill the memory.
    std::shared_ptr<const LoopFile> before;
    for (size_t i = past.size(); i-- > 0;)
        if (past[i].file != file)
        {
            if (before == nullptr)
                before = past[i].file;
            if (past[i].file != before)
            {
                past.erase (past.begin(), past.begin() + (std::ptrdiff_t) i + 1);
                break;
            }
        }
}

void Session::travel (std::vector<Moment>& from, std::vector<Moment>& to)
{
    if (from.empty())
        return;
    to.push_back (now());
    const Moment there = std::move (from.back());
    from.pop_back();
    lastChange.clear();

    count = there.count;
    cuts = there.cuts;
    standard = there.standard;
    shapes = there.shapes;
    instrument.setPunch (there.punch);
    instrument.setTails (there.tails);
    instrument.setPitch (there.pitch);
    if (there.file->sample == nullptr)
    {
        file = there.file;
        instrument.setLoop (nullptr);
        startTimer (250);
    }
    else
    {
        if (there.file != file)
            turned.clear();
        file = there.file;
        error.clear();
        rebuild (there.bpm);
    }
    edited();
}

//==============================================================================
Shape Session::shapeOf (int slice) const
{
    const auto l = loop();
    return l != nullptr && slice >= 0 && slice < (int) l->slices.size() ? l->slices[(size_t) slice].shape : standard;
}

template <typename Change>
void Session::shape (const char* what, const Slices& slices, Change change)
{
    const auto l = loop();
    if (l == nullptr)
        return;

    auto nextStandard = standard;
    auto next = shapes;
    juce::String name (what);
    for (const int slice : slices.list)
    {
        name << ' ' << slice;
        if (slice >= (int) l->slices.size())
            continue;
        if (slice < 0)
        {
            change (nextStandard);
            for (auto& [at, s] : next)
                change (s);
        }
        else if (Shape s = shapeOf (slice); change (s), s != shapeOf (slice))
            next[l->slices[(size_t) slice].start] = s;
    }
    if (nextStandard == standard && next == shapes)
        return;

    remember (name);
    standard = nextStandard;
    shapes = std::move (next);
    rebuild (l->bpm);
    edited();
}

void Session::setAttack (const Slices& slices, float seconds)
{
    shape ("Attack", slices, [=] (Shape& s) { s.attack = juce::jlimit (0.0f, Shape::longestAttack, seconds); });
}

void Session::setDecay (const Slices& slices, float seconds)
{
    shape ("Decay", slices, [=] (Shape& s) { s.decay = seconds > 0.0f ? juce::jlimit (Shape::shortestDecay, Shape::longestDecay, seconds) : 0.0f; });
}

void Session::setReverse (const Slices& slices, bool on)
{
    lastChange.clear();                                     // on and off again are two steps, however quick
    shape ("Reverse", slices, [=] (Shape& s) { s.reverse = on; });
}

void Session::setAttackCurve (const Slices& slices, float curve)
{
    shape ("AttackCurve", slices, [=] (Shape& s) { s.attackCurve = juce::jlimit (-1.0f, 1.0f, curve); });
}

void Session::setDecayCurve (const Slices& slices, float curve)
{
    shape ("DecayCurve", slices, [=] (Shape& s) { s.decayCurve = juce::jlimit (-1.0f, 1.0f, curve); });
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
    t.setProperty ("tailAmount", instrument.getTails(), nullptr);
    t.setProperty ("pitch", instrument.getPitch(), nullptr);
    t.setProperty ("slices", count, nullptr);
    auto listed = [] (const std::vector<int>& places)
    {
        juce::StringArray list;
        for (int c : places)
            list.add (juce::String (c));
        return list.joinIntoString (" ");
    };
    if (! cuts.empty())
        t.setProperty ("cuts", listed (cuts), nullptr);
    else if (loop() != nullptr)                          // a later version may find others, and the notes need these
        t.setProperty ("found", listed (cutsNow()), nullptr);
    if (standard != Shape())
        t.appendChild (toProject (standard, -1), nullptr);
    for (const auto& [at, s] : shapes)
        t.appendChild (toProject (s, at), nullptr);
    if (const auto l = loop())
    {
        t.setProperty ("bpm", l->bpm, nullptr);
        t.appendChild (file->toProject(), nullptr);
    }
    else if (file->path.isNotEmpty())                    // it was missing when the project was opened: keep looking for it next time
    {
        t.setProperty ("bpm", file->tempo.bpm, nullptr);
        t.appendChild (file->toProject(), nullptr);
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
    const int tails = t.getProperty ("tails", 0);        // before 0.0.10: soft, medium or strong
    instrument.setTails (amount ("tailAmount", tails == 1 ? Tails::medium : tails == 2 ? Tails::strong : Tails::soft));
    const int pitch = t.getProperty ("pitch", 0);
    instrument.setPitch (std::abs (pitch) <= Instrument::furthestPitch ? pitch : 0);
    const int slices = t.getProperty ("slices", standardSlices);
    count = slices >= fewestSlices && slices <= mostAskedFor ? slices : standardSlices;

    past.clear();                                       // another project, or the host's own undo
    future.clear();
    lastChange.clear();
    standard = {};
    shapes.clear();
    cuts.clear();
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
    {
        const int apart = (int) (closestCuts * next.sample->audio.sampleRate);
        auto read = [&] (const char* key)
        {
            std::vector<int> places;
            for (const juce::String& c : juce::StringArray::fromTokens (t[key].toString(), " ", {}))
                places.push_back (c.getIntValue());
            bool usable = places.size() <= (size_t) mostSlices && (places.empty() || (places.front() == 0 && places.back() < next.sample->audio.frames));
            for (size_t i = 1; i < places.size(); ++i)
                usable = usable && places[i] - places[i - 1] >= apart;
            return usable ? places : std::vector<int>();
        };
        cuts = read ("cuts");
        if (cuts.empty() && ! t.hasProperty ("slices"))     // from before 0.0.8: the notes in the project need those cuts
        {
            const double saved = t.getProperty ("section", 0.0);
            const bool known = std::find (std::begin (oldSections), std::end (oldSections), saved) != std::end (oldSections);
            cuts = oldCuts (*next.sample, next.recorded, bpm, known ? saved : 0.0);
        }
        std::vector<int> found;
        if (cuts.empty())
            found = t.hasProperty ("found") ? read ("found") : firstCuts (*next.sample, next.recorded, bpm, count);
        use (std::make_shared<const LoopFile> (std::move (next)), bpm);
        if (! found.empty() && found != cutsNow())       // this version would cut elsewhere
        {
            cuts = std::move (found);
            rebuild (bpm, true);
        }
    }
    else
    {
        error = next.error;
        next.tempo.bpm = bpm;
        file = std::make_shared<const LoopFile> (std::move (next));
        instrument.setLoop (nullptr);
        startTimer (250);
    }

    if (onChange)
        onChange();
    return true;
}

} // namespace julienne
