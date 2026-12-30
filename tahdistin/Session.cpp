#include "Session.h"
#include "Ends.h"
#include "PhoneFile.h"

#include "../app/LoopFile.h"

#include <juce_data_structures/juce_data_structures.h>

namespace julienne::tahdistin
{

namespace
{

constexpr int stateMark = 0x54484154;               // "TAHT"
constexpr int stateVersion = 1;
constexpr size_t mostPackedBytes = 200u << 20;
constexpr size_t mostMoments = 60, mostSources = 3;  // undo holds that many recordings

/** Most guitars are recorded in mono, whatever the file says. */
void foldToMono (Pcm& pcm)
{
    if (pcm.channels != 2)
        return;
    for (size_t i = 0; i < pcm.data.size(); i += 2)
        if (pcm.data[i] != pcm.data[i + 1])
            return;
    for (size_t i = 0; i < pcm.data.size() / 2; ++i)
        pcm.data[i] = pcm.data[2 * i];
    pcm.data.resize (pcm.data.size() / 2);
    pcm.data.shrink_to_fit();
    pcm.channels = 1;
}

/** Drops the side that has nothing but its own noise, if the other one has more. */
void keepPlayingSide (Pcm& pcm)
{
    const int piece = std::max (1, (int) (0.05 * pcm.sampleRate)), pieces = pcm.frames / piece;
    if (pcm.channels != 2 || pieces < 4)
        return;
    double loud[2], usual[2];
    for (int c = 0; c < 2; ++c)
    {
        std::vector<double> levels;
        for (int p = 0; p < pieces; ++p)
        {
            double sum = 0.0;
            for (int i = p * piece; i < (p + 1) * piece; ++i)
                sum += juce::square ((double) pcm.data[(size_t) (2 * i + c)]);
            levels.push_back (std::sqrt (sum / piece));
        }
        std::sort (levels.begin(), levels.end());
        loud[c] = levels[levels.size() * 19 / 20];
        usual[c] = levels[levels.size() / 4];
    }
    const int quiet = loud[0] < loud[1] ? 0 : 1, playing = 1 - quiet;
    const bool faint = loud[quiet] < 0.03 * loud[playing];                                          // 30 dB below: at most a leak from the other one
    const bool steady = loud[quiet] < 0.25 * loud[playing] && loud[quiet] < 2.0 * usual[quiet];     // 12 dB below, and never louder: hum or hiss
    if (! faint && ! steady)
        return;
    for (size_t i = 0; i < pcm.data.size() / 2; ++i)
        pcm.data[i] = pcm.data[2 * i + (size_t) playing];
    pcm.data.resize (pcm.data.size() / 2);
    pcm.data.shrink_to_fit();
    pcm.channels = 1;
}

bool isListed (const juce::File& file, const juce::String& extensions)
{
    return juce::WildcardFileFilter (extensions, {}, {}).isFileSuitable (file);
}

std::shared_ptr<Source> made (Pcm pcm)
{
    foldToMono (pcm);
    auto s = std::make_shared<Source>();
    s->audio = std::make_shared<const AudioData> (toAudio (pcm));
    s->packed = pack (pcm, mostPackedBytes);
    s->scale = pcm.scale;
    return s;
}

/** Numbers as they are in memory: a project has to open to the last bit. */
juce::MemoryBlock blockOf (const std::vector<double>& numbers) { return { numbers.data(), numbers.size() * sizeof (double) }; }

std::vector<double> numbersIn (const juce::var& v)
{
    std::vector<double> out;
    if (const juce::MemoryBlock* const b = v.getBinaryData())
    {
        out.resize (b->getSize() / sizeof (double));
        std::memcpy (out.data(), b->getData(), out.size() * sizeof (double));
        for (double& x : out)
            if (! std::isfinite (x))
                x = 0.0;
    }
    return out;
}

} // namespace

//==============================================================================
/** FNV-1a: a damaged project must not keep JUCE's reader busy for minutes. */
juce::int64 checksum (const void* data, size_t size)
{
    juce::uint64 sum = 14695981039346656037u;
    for (const auto* p = static_cast<const juce::uint8*> (data), *end = p + size; p != end; ++p)
        sum = (sum ^ *p) * 1099511628211u;
    return (juce::int64) sum;
}

juce::MemoryBlock seal (const juce::ValueTree& t)
{
    juce::MemoryOutputStream data;
    t.writeToStream (data);
    juce::MemoryBlock out;
    juce::MemoryOutputStream stream (out, false);
    stream.writeInt (stateMark);
    stream.writeInt64 (checksum (data.getData(), data.getDataSize()));
    stream.write (data.getData(), data.getDataSize());
    stream.flush();
    return out;
}

juce::ValueTree unseal (const void* data, size_t size)
{
    juce::MemoryInputStream stream (data, size, false);
    if (size < 12 || stream.readInt() != stateMark || stream.readInt64() != checksum (static_cast<const char*> (data) + 12, size - 12))
        return {};
    return juce::ValueTree::readFromStream (stream);
}

//==============================================================================
float Session::standard (Setting s) noexcept
{
    return s == settingTiming || s == settingLoudness || s == settingWithSong ? 1.0f : 0.0f;
}

Session::Session()
{
    for (int s = 0; s < settingCount; ++s)
        settings[s] = standard ((Setting) s);
}

Session::~Session()
{
    ++wanted;
    loader.removeAllJobs (true, -1);
    stopTimer();
    cancelPendingUpdate();
}

//==============================================================================
juce::String Session::extensions() { return LoopFile::extensions() + phoneExtensions(); }

juce::String Session::unreadable (const juce::String& fileName)
{
    return fileName + " can't be read. WAV, AIFF, MP3, " + (phoneExtensions().isEmpty() ? "" : "M4A, ") + "FLAC and OGG work.";
}

void Session::load (const juce::File& file)
{
    const int ticket = ++wanted;
    loading = true;
    error.clear();
    loader.addJob ([this, file, ticket]
    {
        if (ticket != wanted)
            return;
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        juce::String why;
        if (reader == nullptr && isListed (file, phoneExtensions()))
            reader = readPhoneFile (file, longestTake, why);
        if (reader == nullptr || reader->sampleRate < 8000.0 || reader->sampleRate > 400000.0 || reader->lengthInSamples <= 0)
            return arrive (nullptr, why.isNotEmpty() ? why : unreadable (file.getFileName()), ticket);
        if ((double) reader->lengthInSamples > longestTake * reader->sampleRate)
            return arrive (nullptr, file.getFileName() + " is longer than ten minutes.", ticket);
        auto s = made (decode (*reader));
        s->name = file.getFileNameWithoutExtension();
        s->path = file.getFullPathName();
        arrive (s, {}, ticket);
    });
    if (onChange)
        onChange();
}

/** On the loader's thread. */
void Session::arrive (std::shared_ptr<const Source> s, const juce::String& problem, int ticket)
{
    const std::lock_guard<std::mutex> guard (arrivalLock);
    if (ticket != wanted)
        return;
    arrived = std::move (s);
    arrivedProblem = problem;
    hasArrived = true;
    triggerAsyncUpdate();
}

void Session::record (bool immediately)
{
    if (! recording)
    {
        incoming.clear();
        incomingRate = player.sampleRate();
        recording = true;
        error.clear();
        player.stop();
        player.record (! immediately);
        startTimer (40);
    }
    else if (immediately && player.recording() == Player::Recording::waiting)
        player.record (false);
    if (onChange)
        onChange();
}

void Session::stopRecording()
{
    if (! recording)
        return;
    player.endRecording();
    player.readRecorded (incoming);
    recording = false;
    std::vector<float> all = std::move (incoming);
    incoming = {};
    if (all.size() / 2 < (size_t) incomingRate / 2)         // half a second is a slip of the finger
    {
        if (onChange)
            onChange();
        return;
    }

    const int ticket = ++wanted;
    loading = true;
    loader.addJob ([this, ticket, all = std::move (all), rate = incomingRate, from = player.recordedFrom(), name = "Recording " + juce::String (++takes), inputs = eachSideAnInput]
    {
        Pcm pcm;
        pcm.sampleRate = rate;
        pcm.channels = 2;
        pcm.bits = 24;
        pcm.frames = (int) (all.size() / 2);
        float peak = 1.0f;
        for (const float x : all)
            if (std::isfinite (x))
                peak = std::max (peak, std::abs (x));
        pcm.scale = peak;
        pcm.data.reserve (all.size());
        for (const float x : all)
            pcm.data.push_back (std::isfinite (x) ? (int) std::lround (std::clamp (x / peak * 8388608.0, -8388608.0, 8388607.0)) : 0);
        if (inputs)
            keepPlayingSide (pcm);
        auto s = made (std::move (pcm));
        s->name = name;
        s->recordedAt = from;
        arrive (s, {}, ticket);
    });
    if (onChange)
        onChange();
}

void Session::timerCallback()
{
    if (recording)
    {
        player.readRecorded (incoming);
        const auto state = player.recording();
        const bool full = state == Player::Recording::full, tooLong = recordedSeconds() > longestTake - 1.0;
        if (state == Player::Recording::off || full || tooLong)
        {
            stopRecording();
            if (full || tooLong)
                complain (full ? "Recording stopped, because the computer was too busy." : "Recording stopped after ten minutes, the longest take.");
        }
        if (onChange)
            onChange();
        return;
    }
    player.tidy();
    stopTimer();
}

//==============================================================================
void Session::handleAsyncUpdate()
{
    std::shared_ptr<const Source> s;
    bool has;
    juce::String problem;
    {
        const std::lock_guard<std::mutex> guard (arrivalLock);
        s = std::move (arrived);
        problem = arrivedProblem;
        has = std::exchange (hasArrived, false);
    }
    if (has)
    {
        loading = false;
        if (problem.isNotEmpty())
            error = problem;
        if (s != nullptr)
            use (s);                                        // or the take that is there stays
    }
    if (settingsChanged.exchange (false))
    {
        place();
        order();
    }

    if (const auto latest = workshop.outcome(); latest != shown)
    {
        shown = latest;
        place();
        if (! recording)
            startTimer (300);                               // by then the old sound has faded out
    }
    if (onChange)
        onChange();
}

void Session::complain (const juce::String& what)
{
    error = what;
    if (onChange)
        onChange();
}

void Session::waitUntilLoaded()
{
    while (loader.getNumJobs() > 0)
        juce::Thread::sleep (2);
    handleUpdateNowIfNeeded();
}

void Session::use (std::shared_ptr<const Source> s)
{
    if (now.source != nullptr)
        remember();
    now = {};
    compare = false;
    now.cuts = Cuts (s->audio->frames);
    now.source = std::move (s);
    now.songBpm = hostBpm;
    for (const Setting x : { settingOn, settingNoise, settingClicks, settingPeaks })        // it stays as it came in
        settings[x] = 0.0f;
    changed();
}

/** What is known about the take as it is now, or nothing while the workshop is still listening to it. */
Count Session::count() const
{
    if (now.source == nullptr)
        return {};
    if (shown != nullptr && ! workshop.busy())
        return { shown->analysis, shown->reading, shown->beatsInBar, shown->firstBar, shown->sure };
    if (now.known == nullptr || now.known->readings.empty())
        return {};
    const int reading = juce::jlimit (0, (int) now.known->readings.size() - 1, now.reading);
    const guitar::Reading& r = now.known->readings[(size_t) reading];
    const int inBar = now.beatsInBar > 0 ? now.beatsInBar : r.beatsInBar;
    return { now.known, reading, inBar, ((r.firstBar + now.barLater) % inBar + inBar) % inBar, r.sure || now.confirmed };
}

/** The moment that is about to pass, as undo needs it. */
void Session::note()
{
    ++edits;
    now.known = count().analysis;
    now.on = settings[settingOn];
    for (int i = 0; i < 3; ++i)
        now.amounts[i] = settings[settingNoise + i];
}

/** For undo. What is known about the take goes there, and is no longer taken for granted here. */
void Session::remember()
{
    note();
    past.push_back (now);
    now.known.reset();
    future.clear();
    int sources = 1;
    for (size_t i = past.size(); --i > 0;)
        if (past[i].source != past[i - 1].source && ++sources > (int) mostSources)
        {
            past.erase (past.begin(), past.begin() + (long) i);
            break;
        }
    if (past.size() > mostMoments)
        past.erase (past.begin());
}

void Session::travel (std::vector<Moment>& from, std::vector<Moment>& to)
{
    if (from.empty())
        return;
    note();
    to.push_back (now);
    now = from.back();
    from.pop_back();
    settings[settingOn] = now.on;
    if (now.source != to.back().source)                     // the knobs belong to the take, but no step of undo turns them
        for (int i = 0; i < 3; ++i)
            settings[settingNoise + i] = now.amounts[i];
    changed();
}

void Session::changed()
{
    order();
    if (onEdit)
        onEdit();
    if (onChange)
        onChange();
}

void Session::order()
{
    ++changes;
    chooseVersion();
    player.withSong = isOn (settingWithSong);
    if (now.source == nullptr)
    {
        workshop.clear();
        shown = nullptr;
        return;
    }
    Order o;
    o.recording = now.source->audio;
    o.cuts = now.cuts;
    o.silence = now.silence;
    o.amounts = { settings[settingNoise], settings[settingClicks], settings[settingPeaks] };
    o.listen = now.listens;
    o.songBpm = now.songBpm;
    o.withSong = now.source->recordedAt >= 0.0;
    o.askedBpm = now.askedBpm;
    o.reading = now.reading;
    o.confirmed = now.confirmed;
    o.beatsInBar = now.beatsInBar;
    o.barLater = now.barLater;
    o.asBefore = now.countedBefore;
    o.fitBpm = now.fitBpm;
    o.timing = settings[settingTiming];
    o.loudness = settings[settingLoudness];
    o.extreme = isOn (settingExtreme);
    o.known = now.known;
    workshop.order (std::move (o));
}

/** A take that was recorded with the song stays where it was played. */
void Session::place()
{
    if (! isShown() || shown->preliminary)
        return;
    const double at = now.source->recordedAt;
    if (at >= 0.0 && ! now.placedByHand && shown->sound != nullptr)
    {
        const AudioData& a = *now.source->audio;
        const int line = (int) std::lround ((pulse().line - leadSeconds) * a.sampleRate);
        const double beat = at + (now.cuts.inRecording (std::max (0, line)) + std::min (0, line)) / a.sampleRate * now.songBpm / 60.0;
        now.startBeat = steady() && shown->sure ? std::round (beat) : beat;
    }
    player.startBeat = now.startBeat;
}

//==============================================================================
template <typename Change>
void Session::cut (Selection s, Change change)
{
    if (now.source == nullptr || ! s.any())
        return;
    const Count before = count();
    remember();
    const Cuts old = now.cuts;
    change (now.cuts, s);

    if (now.cuts.length() < 1)
    {
        now = {};
        changed();
        return;
    }

    if (const auto known = carried (before, old, now.cuts, now.source->audio->sampleRate))
    {
        now.known = known;
        now.reading = before.reading;
        now.beatsInBar = now.barLater = 0;
    }
    else
    {
        now.reading = now.barLater = 0;
        now.confirmed = false;
        settings[settingOn] = 0.0f;
    }
    changed();
}

void Session::remove (Selection s) { cut (s, [] (Cuts& c, Selection x) { c.remove (x.from, x.to); }); }
void Session::keepOnly (Selection s) { cut (s, [] (Cuts& c, Selection x) { c.keepOnly (x.from, x.to); }); }
void Session::silence (Selection s) { cut (s, [] (Cuts& c, Selection x) { c.silence (x.from, x.to); }); }
void Session::fadeIn (Selection s) { cut (s, [] (Cuts& c, Selection x) { c.fadeIn (x.from, x.to); }); }
void Session::fadeOut (Selection s) { cut (s, [] (Cuts& c, Selection x) { c.fadeOut (x.from, x.to); }); }

/** The longest piece of it as it is in the recording. */
clean::Silence Session::noiseIn (Selection s) const
{
    clean::Silence out;
    int at = 0;
    for (const Piece& p : now.cuts.all())
    {
        const int from = std::max (s.from, at), to = std::min (s.to, at + p.length());
        if (juce::approximatelyEqual (p.in, 1.0f) && juce::approximatelyEqual (p.out, 1.0f) && to - from > out.to - out.from)
            out = { p.from + from - at, p.from + to - at };
        at += p.length();
    }
    return out;
}

bool Session::trimEnds()
{
    if (now.source == nullptr)
        return false;
    AudioData noiseAlone;
    if (now.silence.known())
        noiseAlone = Cuts (std::vector<Piece> { { now.silence.from, now.silence.to } }).render (*now.source->audio, 0);
    const Ends e = findEnds (now.cuts.render (*now.source->audio, 0), now.silence.known() ? &noiseAlone : nullptr);
    unclearEnds = e.unclear;
    if (e.from <= 0 && e.fade <= 0)
        return false;
    // Noise finds out best from the silence around the playing what the noise is, so that has to be noted before it goes.
    const clean::Silence noise = now.silence.known() ? now.silence : noiseIn ({ e.noiseFrom, e.noiseTo });
    cut ({ 0, now.cuts.length() }, [this, &e, &noise] (Cuts& c, Selection)
    {
        if (e.fade > 0)
            c.fadeOut (e.to - e.fade, e.to);
        c.keepOnly (e.from, e.to);
        now.silence = noise;
    });
    return true;
}

void Session::learnNoise (Selection s)
{
    if (now.source == nullptr)
        return;
    clean::Silence there;
    if (s.any())
    {
        there.from = now.cuts.inRecording (s.from);
        there.to = std::min (now.cuts.inRecording (s.to - 1) + 1, there.from + s.to - s.from);
    }
    if (there == now.silence)
        return;
    remember();
    now.silence = there;
    now.known = past.back().known;
    if (there.known() && settings[settingNoise] <= 0.0f)
        settings[settingNoise] = 0.7f;
    changed();
}

//==============================================================================
/** Another count: it is looked at and listened to before anything moves. */
void Session::askAgain()
{
    now.evenBars = now.countedBefore = false;
    settings[settingOn] = 0.0f;
}

void Session::detect()
{
    if (now.source == nullptr)
        return;
    remember();
    now.listens = true;
    if (now.source->recordedAt < 0.0)
        now.songBpm = hostBpm;                              // it may have been typed since the take came in
    now.askedBpm = now.fitBpm = 0.0;
    now.reading = now.barLater = 0;
    now.confirmed = false;
    askAgain();
    changed();
}

void Session::quantize (bool on)
{
    if (now.source == nullptr || on == isQuantized() || (on && ! canQuantize()))
        return;
    remember();
    now.known = past.back().known;
    now.confirmed = now.confirmed || on;
    now.evenBars = false;
    settings[settingOn] = on ? 1.0f : 0.0f;
    place();
    changed();
}

void Session::chooseReading (int which)
{
    if (now.source == nullptr || shown == nullptr || shown->preliminary || which < 0 || which >= (int) shown->analysis->readings.size())
        return;
    remember();
    now.known = past.back().known;
    now.reading = which;
    now.barLater = 0;
    now.beatsInBar = 0;
    now.confirmed = true;
    askAgain();
    changed();
}

void Session::setBpm (double bpm)
{
    if (now.source == nullptr || (bpm > 0.0 && (bpm < 30.0 || bpm > 300.0)))
        return;
    remember();
    now.listens = true;
    now.askedBpm = now.fitBpm = juce::jmax (0.0, bpm);              // exactly, also beside a song that is close to it
    now.reading = 0;
    now.barLater = 0;
    now.confirmed = bpm > 0.0;
    if (bpm <= 0.0 || now.source->recordedAt < 0.0)
        now.songBpm = hostBpm;
    askAgain();
    changed();
}

void Session::setBeatsInBar (int n)
{
    if (now.source == nullptr || shown == nullptr || n < 2 || n > 7)
        return;
    const bool counted = isShown() && shown->correction.bpm > 0.0;          // before that it is only noted
    if (n == (counted ? juce::roundToInt (shown->correction.beatsInBar) : now.beatsInBar))
        return;
    remember();
    now.known = past.back().known;
    now.beatsInBar = n;
    now.confirmed = now.confirmed || counted;
    askAgain();
    changed();
}

void Session::moveBar (int beats)
{
    if (now.source == nullptr || shown == nullptr)
        return;
    remember();
    now.known = past.back().known;
    now.barLater += beats;
    now.confirmed = true;
    askAgain();
    changed();
}

void Session::useSongBpm()
{
    if (now.source == nullptr || hostBpm <= 0.0)
        return;
    remember();
    now.known = past.back().known;
    now.fitBpm = hostBpm;
    changed();
}

int Session::startBar() const
{
    return (int) std::floor ((now.startBeat + 0.25) / hostBeatsInBar) + 1;         // nobody plays right on the line
}

void Session::setStartBar (int bar)
{
    if (now.source == nullptr || bar < 1 || bar > 9999)
        return;
    remember();
    now.known = past.back().known;
    now.placedByHand = true;
    now.startBeat = (bar - 1) * hostBeatsInBar;
    player.startBeat = now.startBeat;
    if (onEdit)
        onEdit();
    if (onChange)
        onChange();
}

void Session::setSongBpm (double bpm)
{
    if (bpm >= 0.0)
        hostBpm = bpm;
}

void Session::setSongBeatsInBar (double n)
{
    if (n > 0.0)
        hostBeatsInBar = n;
}

void Session::set (Setting s, float value)
{
    value = std::isfinite (value) ? std::clamp (value, 0.0f, 1.0f) : 0.0f;
    if (juce::exactlyEqual (settings[s].exchange (value), value))
        return;
    if (s == settingOn)
        chooseVersion();
    else if (s == settingWithSong)
        player.withSong = value >= 0.5f;
    settingsChanged = true;
    if (juce::MessageManager::existsAndIsCurrentThread())
        triggerAsyncUpdate();
}

//==============================================================================
const AudioData* Session::heard() const
{
    if (shown == nullptr || shown->sound == nullptr)
        return nullptr;
    const Version v = player.version;
    return (v == Version::recorded ? shown->sound->recorded : v == Version::clean ? shown->sound->clean : shown->sound->paced).get();
}

const Peaks* Session::picture() const
{
    if (shown == nullptr)
        return nullptr;
    const Version v = player.version;
    return (v == Version::recorded ? shown->recordedPeaks : v == Version::clean ? shown->cleanPeaks : shown->pacedPeaks).get();
}

void Session::chooseVersion()
{
    player.steady = steady();
    player.version = compare ? Version::recorded : isOn (settingOn) ? Version::paced : Version::clean;
}

void Session::setCompare (bool on)
{
    compare = on;
    chooseVersion();
    if (onChange)
        onChange();
}

int Session::toTake (double seconds) const
{
    if (now.source == nullptr)
        return 0;
    if (warps())
    {
        const auto& to = shown->strums;
        const auto& from = shown->correction.moves;
        const size_t i = (size_t) (std::upper_bound (to.begin(), to.end(), seconds) - to.begin());
        if (i == 0)
            seconds = std::min (seconds, from.front().from);
        else if (i == to.size())
            seconds += from.back().from - to.back();
        else
            seconds = from[i - 1].from + (seconds - to[i - 1]) / std::max (1.0e-6, to[i] - to[i - 1]) * (from[i].from - from[i - 1].from);
    }
    return juce::jlimit (0, now.cuts.length(), juce::roundToInt ((seconds - leadSeconds) * now.source->audio->sampleRate));
}

double Session::toHeard (int frame) const
{
    if (now.source == nullptr)
        return 0.0;
    double seconds = frame / now.source->audio->sampleRate + leadSeconds;
    if (warps())
    {
        const auto& to = shown->strums;
        const auto& from = shown->correction.moves;
        const size_t i = (size_t) (std::upper_bound (from.begin(), from.end(), seconds, [] (double s, const guitar::Move& m) { return s < m.from; }) - from.begin());
        if (i == 0)
            seconds = std::min (seconds, to.front());
        else if (i == to.size())
            seconds += to.back() - from.back().from;
        else
            seconds = to[i - 1] + (seconds - from[i - 1].from) / std::max (1.0e-6, from[i].from - from[i - 1].from) * (to[i] - to[i - 1]);
    }
    return seconds;
}

Selection Session::stretchAt (int frame) const
{
    if (! isShown())
        return {};
    // In steps of 20 ms, loud or not. What counts is how the take is without its noise.
    const AudioData& a = *shown->sound->clean;
    const int step = juce::jmax (1, (int) (0.02 * a.sampleRate)), lead = (int) (leadSeconds * a.sampleRate), count = (a.frames - lead) / step;
    if (count < 2)
        return {};
    std::vector<float> peak ((size_t) count, 0.0f);
    for (int i = 0; i < count; ++i)
        for (int n = 0; n < step; n += 2)
            for (int c = 0; c < a.channels; ++c)
                peak[(size_t) i] = std::max (peak[(size_t) i], std::abs (a.at (c, lead + i * step + n)));
    std::vector<float> sorted = peak;
    std::sort (sorted.begin(), sorted.end());
    const float loud = sorted[sorted.size() * 9 / 10], quiet = sorted[sorted.size() / 50];
    const float limit = std::max (loud * 0.02f, std::min (quiet * 2.5f, loud * 0.1f));
    std::vector<char> plays ((size_t) count, 0);
    int last = -1000;
    for (int i = 0; i < count; ++i)                         // a gap is only one after a third of a second
        if (peak[(size_t) i] > limit)
        {
            if (i - last <= 17)
                std::fill (plays.begin() + std::max (0, last), plays.begin() + i, (char) 1);
            plays[(size_t) i] = 1;
            last = i;
        }
    const int at = juce::jlimit (0, count - 1, frame / step);
    int from = at, to = at;
    while (from > 0 && plays[(size_t) from - 1] == plays[(size_t) at])
        --from;
    while (to + 1 < count && plays[(size_t) to + 1] == plays[(size_t) at])
        ++to;
    return { from * step, to + 1 >= count ? now.cuts.length() : (to + 1) * step };
}

//==============================================================================
juce::File Session::standardFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Tahdistin");
}

juce::File Session::writeWav (const juce::File& folder)
{
    workshop.waitUntilDone();                               // a knob may just have been turned
    shown = workshop.outcome();
    compare = false;                                        // as recorded is not what the song needs
    chooseVersion();
    const AudioData* const a = heard();
    if (a == nullptr || now.source == nullptr || ! folder.createDirectory())
        return {};

    // From the beginning of its first bar, so that it can be dropped on any bar of the song.
    const int from = (int) std::lround (pulse().line * a->sampleRate);
    int end = a->frames;
    while (end > from + 1 && std::abs (a->at (0, end - 1)) + std::abs (a->at (1, end - 1)) < 1.0e-6f)
        --end;
    juce::AudioBuffer<float> buffer (a->channels, juce::jmax (1, end - from));
    for (int c = 0; c < a->channels; ++c)
        for (int n = 0; n < buffer.getNumSamples(); ++n)
            buffer.setSample (c, n, a->at (c, from + n));
    if (from > (int) (leadSeconds * a->sampleRate) - (int) (0.02 * a->sampleRate))
        buffer.applyGainRamp (0, juce::jmin (buffer.getNumSamples(), (int) (0.001 * a->sampleRate)), 0.0f, 1.0f);

    // Plain letters only: not every host reads others in a file's name.
    juce::String name;
    for (const juce::juce_wchar c : now.source->name)
        name << (c == 0xe4 || c == 0xe5 ? 'a' : c == 0xf6 ? 'o' : c == 0xc4 || c == 0xc5 ? 'A' : c == 0xd6 ? 'O' : c > 126 ? '_' : (char) c);
    name = juce::File::createLegalFileName (name).substring (0, 80);
    const juce::File file = folder.getNonexistentChildFile (name + (isQuantized() ? " quantized" : " edited"), ".wav", false);

    const bool loud = buffer.getMagnitude (0, buffer.getNumSamples()) > 1.0f;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr)
        return {};
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                      .withSampleRate (a->sampleRate)
                                                                      .withNumChannels (a->channels)
                                                                      .withBitsPerSample (loud ? 32 : 24)
                                                                      .withSampleFormat (loud ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint : juce::AudioFormatWriterOptions::SampleFormat::integral));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
        return {};
    writer.reset();
    editsInWav = edits;
    return file;
}

bool Session::isWorkedOn() const
{
    return now.source != nullptr && (! (now.cuts == Cuts (now.source->audio->frames)) || now.silence.known() || now.askedBpm > 0.0 || now.fitBpm > 0.0
                                     || now.confirmed || now.reading != 0 || now.beatsInBar != 0 || now.barLater != 0 || now.placedByHand);
}

//==============================================================================
Saved Session::saved() const
{
    juce::ValueTree t ("Tahdistin");
    t.setProperty ("version", stateVersion, nullptr);
    static constexpr const char* names[] { "on", "timing", "loudness", "extreme", "noise", "clicks", "peaks", "withSong" };
    for (int s = 0; s < settingCount; ++s)
        t.setProperty (names[s], get ((Setting) s), nullptr);

    if (now.source != nullptr)
    {
        juce::ValueTree take ("Take");
        take.setProperty ("name", now.source->name, nullptr);
        take.setProperty ("path", now.source->path, nullptr);
        take.setProperty ("rate", now.source->audio->sampleRate, nullptr);
        take.setProperty ("scale", now.source->scale, nullptr);
        take.setProperty ("recordedAt", now.source->recordedAt, nullptr);
        take.setProperty ("hasWav", hasWav(), nullptr);

        std::vector<double> pieces;
        for (const Piece& p : now.cuts.all())
            pieces.insert (pieces.end(), { (double) p.from, (double) p.to, p.in, p.out });
        take.setProperty ("cuts", blockOf (pieces), nullptr);
        take.setProperty ("noiseFrom", now.silence.from, nullptr);
        take.setProperty ("noiseTo", now.silence.to, nullptr);
        take.setProperty ("songBpm", now.songBpm, nullptr);
        take.setProperty ("askedBpm", now.askedBpm, nullptr);
        take.setProperty ("fitBpm", now.fitBpm, nullptr);
        take.setProperty ("reading", now.reading, nullptr);
        take.setProperty ("beatsInBar", now.beatsInBar, nullptr);
        take.setProperty ("barLater", now.barLater, nullptr);
        take.setProperty ("confirmed", now.confirmed, nullptr);
        take.setProperty ("listens", now.listens, nullptr);
        take.setProperty ("evenBars", now.evenBars, nullptr);
        take.setProperty ("countedBefore", now.countedBefore, nullptr);
        take.setProperty ("startBeat", now.startBeat, nullptr);
        take.setProperty ("placedByHand", now.placedByHand, nullptr);

        // So that a later version with better ears doesn't change a finished song.
        if (const auto known = count().analysis)
        {
            std::vector<double> strums;
            for (const guitar::Strum& s : known->strums)
                strums.insert (strums.end(), { s.seconds, s.strength, s.bass });
            take.setProperty ("strums", blockOf (strums), nullptr);
            take.setProperty ("fitsSong", known->fitsSong, nullptr);
            for (const guitar::Reading& r : known->readings)
            {
                juce::ValueTree reading ("Reading");
                reading.setProperty ("beats", blockOf (r.beats), nullptr);
                reading.setProperty ("inBar", r.beatsInBar, nullptr);
                reading.setProperty ("first", r.firstBar, nullptr);
                reading.setProperty ("sure", r.sure, nullptr);
                reading.setProperty ("short", r.isShort, nullptr);
                take.appendChild (reading, nullptr);
            }
        }
        t.appendChild (take, nullptr);
    }
    return { t, now.source };
}

void Session::save (juce::MemoryBlock& out) const
{
    const Saved s = saved();
    if (s.source != nullptr && ! s.source->packed.isEmpty())
        s.state.getChildWithName ("Take").setProperty ("flac", s.source->packed, nullptr);
    out = seal (s.state);
}

bool Session::restore (const void* data, size_t size)
{
    const juce::ValueTree t = unseal (data, size);
    const juce::MemoryBlock* const flac = t.getChildWithName ("Take")["flac"].getBinaryData();
    return restore (t, flac != nullptr ? *flac : juce::MemoryBlock());
}

bool Session::restore (const juce::ValueTree& t, juce::MemoryBlock sound)
{
    if (! t.hasType ("Tahdistin"))
        return false;

    ++wanted;                                               // whatever is still loading is not wanted any more
    {
        const std::lock_guard<std::mutex> guard (arrivalLock);
        hasArrived = false;
        arrived.reset();
    }
    loading = false;
    player.endRecording();
    recording = false;
    static constexpr const char* names[] { "on", "timing", "loudness", "extreme", "noise", "clicks", "peaks", "withSong" };
    for (int s = 0; s < settingCount; ++s)
        settings[s] = juce::jlimit (0.0f, 1.0f, (float) t.getProperty (names[s], standard ((Setting) s)));

    past.clear();
    future.clear();
    now = {};
    ++edits;
    editsInWav = (bool) t.getChildWithName ("Take")["hasWav"] ? edits : -1;
    error.clear();
    shown = nullptr;
    workshop.clear();

    if (const juce::ValueTree take = t.getChildWithName ("Take"); take.isValid())
    {
        const double rate = take["rate"];
        const float scale = take["scale"];
        std::shared_ptr<Source> s;
        if (! sound.isEmpty() && rate >= 8000.0 && rate <= 400000.0 && scale >= 1.0f && scale < 1.0e6f)
        {
            const Pcm pcm = unpack (sound, rate, scale, (juce::int64) (longestTake * rate) + 1);
            if (pcm.frames > 0)
            {
                s = std::make_shared<Source>();
                s->audio = std::make_shared<const AudioData> (toAudio (pcm));
                s->packed = std::move (sound);
                s->scale = scale;
            }
        }
        if (s == nullptr)
            error = "The take in this project is damaged.";
        else
        {
            s->name = take["name"].toString();
            s->path = take["path"].toString();
            s->recordedAt = take["recordedAt"];
            now.source = s;
            if (s->name.startsWith ("Recording "))
                takes = juce::jmax (takes, s->name.getTrailingIntValue());      // the next one gets a number of its own

            std::vector<Piece> pieces;
            const std::vector<double> n = numbersIn (take["cuts"]);
            const double most = s->audio->frames;
            for (size_t i = 0; i + 3 < n.size(); i += 4)
                if (n[i] >= 0.0 && n[i + 1] > n[i] && n[i + 1] <= most)
                    pieces.push_back ({ (int) n[i], (int) n[i + 1], (float) juce::jlimit (0.0, 1.0, n[i + 2]), (float) juce::jlimit (0.0, 1.0, n[i + 3]) });
            now.cuts = pieces.empty() ? Cuts (s->audio->frames) : Cuts (std::move (pieces));
            now.silence = { juce::jlimit (0, s->audio->frames, (int) take["noiseFrom"]), juce::jlimit (0, s->audio->frames, (int) take["noiseTo"]) };
            now.songBpm = take["songBpm"];
            now.askedBpm = take["askedBpm"];
            now.fitBpm = take["fitBpm"];
            now.reading = take["reading"];
            now.beatsInBar = juce::jlimit (0, 7, (int) take["beatsInBar"]);
            now.barLater = juce::jlimit (-1000, 1000, (int) take["barLater"]);
            now.confirmed = take["confirmed"];
            now.listens = take.getProperty ("listens", true);       // up to 0.2.0 every take was listened to
            now.evenBars = take.getProperty ("evenBars", ! take.hasProperty ("listens") && ! isOn (settingOn));
            now.countedBefore = take.getProperty ("countedBefore", true);
            now.startBeat = take["startBeat"];
            now.placedByHand = take["placedByHand"];

            if (take.hasProperty ("strums"))
            {
                auto known = std::make_shared<Analysis>();
                const std::vector<double> strums = numbersIn (take["strums"]);
                for (size_t i = 0; i + 2 < strums.size(); i += 3)
                    known->strums.push_back ({ strums[i], strums[i + 1], strums[i + 2] });
                known->fitsSong = take["fitsSong"];
                for (const auto& r : take)
                    known->readings.push_back ({ numbersIn (r["beats"]), juce::jlimit (1, 12, (int) r["inBar"]), juce::jmax (0, (int) r["first"]), (bool) r["sure"], (bool) r["short"] });
                if (! known->readings.empty() && std::is_sorted (known->strums.begin(), known->strums.end(), [] (const auto& a, const auto& b) { return a.seconds < b.seconds; }))
                    now.known = known;
            }
        }
    }
    order();
    player.startBeat = now.startBeat;
    if (onChange)
        onChange();
    return true;
}

} // namespace julienne::tahdistin
