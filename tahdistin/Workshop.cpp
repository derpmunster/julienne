#include "Workshop.h"
#include "Ends.h"

namespace julienne::tahdistin
{

namespace
{

/** The take without the silence that Cuts::render put before it. */
AudioData without (const AudioData& a, int lead)
{
    AudioData out;
    out.sampleRate = a.sampleRate;
    out.channels = a.channels;
    out.frames = a.frames - lead;
    const auto skip = (long) lead * a.channels;
    if (a.is16Bit())
        out.pcm16.assign (a.pcm16.begin() + skip, a.pcm16.end());
    else
        out.pcmFloat.assign (a.pcmFloat.begin() + skip, a.pcmFloat.end());
    return out;
}

/** The last beginning of a bar before anything is heard. A first strum that is a hair early still belongs to it. */
double lineOf (const guitar::Correction& c, double begins)
{
    if (c.bpm <= 0.0)
        return begins;
    const double bar = c.beatsInBar * 60.0 / c.bpm, hair = 0.012;
    return c.firstBar + std::floor ((begins + hair - c.firstBar) / bar) * bar;
}

/** The beats as they were played, from the bar that the take begins in. */
Pulse pulseOf (std::vector<double> beats, int firstBar, int beatsInBar, double begins)
{
    beats.erase (std::unique (beats.begin(), beats.end(), [] (double a, double b) { return b - a < 1.0e-3; }), beats.end());
    if (beats.size() < 3)
        return { begins, 0.0, {}, 0 };
    Pulse p;
    p.beat = (beats.back() - beats.front()) / (double) (beats.size() - 1);
    p.played = std::move (beats);
    p.first = -firstBar;
    const double hair = 0.012, bar = std::floor (p.beatAt (begins + hair) / beatsInBar) * beatsInBar;
    p.first -= (int) bar;
    p.line = p.timeOf (0.0);
    return p;
}

/** A part of the recording, and the take behind it. */
AudioData joined (const AudioData& recording, const clean::Silence& part, const AudioData& take)
{
    AudioData out;
    out.sampleRate = take.sampleRate;
    out.channels = take.channels;
    out.frames = part.to - part.from + take.frames;
    out.pcmFloat.reserve ((size_t) out.frames * (size_t) out.channels);
    for (int n = part.from; n < part.to; ++n)
        for (int c = 0; c < out.channels; ++c)
            out.pcmFloat.push_back (recording.at (c, n));
    for (int n = 0; n < take.frames; ++n)
        for (int c = 0; c < out.channels; ++c)
            out.pcmFloat.push_back (take.at (c, n));
    return out;
}

bool near (double a, double b, double by) { return b > 0.0 && std::abs (a / b - 1.0) < by; }

} // namespace

Analysis analyse (const AudioData& audio, double songBpm, bool withSong, double askedBpm, const Heard& heard)
{
    Analysis out;
    out.strums = guitar::findStrums (audio);
    if (askedBpm > 0.0)
    {
        out.readings = guitar::findBeatsOfAttempts (audio, out.strums, askedBpm);
        out.fitsSong = near (askedBpm, songBpm, 0.04);
        return out;
    }
    if (withSong && songBpm > 0.0)
    {
        out.readings = guitar::findBeatsOfAttempts (audio, out.strums, songBpm);
        out.fitsSong = true;
        return out;
    }
    out.readings = guitar::findBeatsOfAttempts (audio, out.strums, 0.0);
    if (heard.bpm > 0.0 && ! out.readings.front().isShort && ! near (out.readings.front().bpm(), heard.bpm, 0.04))
    {
        // One take can be misunderstood where the others weren't. What it sounds like by itself is still offered.
        std::vector<guitar::Reading> all = guitar::findBeatsOfAttempts (audio, out.strums, heard.bpm);
        if (all.front().beats.size() > 3 && near (all.front().bpm(), heard.bpm, 0.06))
        {
            all.resize (std::min<size_t> (all.size(), 3));
            all.front().beatsInBar = heard.beatsInBar;
            all.front().firstBar %= std::max (1, heard.beatsInBar);
            for (guitar::Reading& r : out.readings)
                if (all.size() < 6)
                {
                    all.push_back (std::move (r));
                    all.back().sure = false;
                }
            out.readings = std::move (all);
        }
    }
    const double own = out.readings.front().bpm();
    const bool same = near (own, songBpm, 0.04) || near (own, 2.0 * songBpm, 0.04) || near (own, 0.5 * songBpm, 0.04);
    for (const guitar::Reading& r : out.readings)
        out.fitsSong = out.fitsSong || same || near (r.bpm(), songBpm, 0.04);
    out.fitsSong = out.fitsSong || (out.readings.front().isShort && songBpm > 0.0);        // a lick says little about its own tempo
    if (out.fitsSong)
    {
        out.readings = guitar::findBeatsOfAttempts (audio, out.strums, songBpm);
        if (! same)
            out.readings.front().sure = false;      // it could be chance
    }
    return out;
}

Peaks::Peaks (const AudioData& a)
{
    all.reserve ((size_t) (a.frames / step + 1));
    for (int from = 0; from < a.frames; from += step)
    {
        float low = 1.0e9f, high = -1.0e9f;
        for (int n = from; n < std::min (a.frames, from + step); ++n)
            for (int c = 0; c < a.channels; ++c)
            {
                const float x = a.at (c, n);
                low = std::min (low, x);
                high = std::max (high, x);
            }
        all.emplace_back (low, high);
    }
}

std::shared_ptr<const Analysis> carried (const Count& count, const Cuts& before, const Cuts& after, double rate)
{
    if (count.analysis == nullptr || count.reading < 0 || count.reading >= (int) count.analysis->readings.size() || ! count.sure)
        return nullptr;
    auto moved = [&] (double seconds)               // below 0 = cut away
    {
        const int frame = (int) std::lround (seconds * rate);
        if (frame < 0 || frame >= before.length())
            return -1.0;
        const int there = after.inTake (before.inRecording (frame));
        return there < 0 ? -1.0 : there / rate;
    };

    auto out = std::make_shared<Analysis>();
    out->fitsSong = count.analysis->fitsSong;
    for (guitar::Strum s : count.analysis->strums)
        if ((s.seconds = moved (s.seconds)) >= 0.0)
            out->strums.push_back (s);

    for (size_t i = 0; i < count.analysis->readings.size(); ++i)
    {
        const guitar::Reading& old = count.analysis->readings[i];
        const bool used = (int) i == count.reading;
        guitar::Reading r;
        r.beatsInBar = used ? count.beatsInBar : old.beatsInBar;
        r.sure = used || old.sure;
        r.isShort = old.isShort;
        const int first = used ? count.firstBar : old.firstBar;
        const double beat = 60.0 / std::max (1.0, old.bpm());
        std::vector<int> now (old.beats.size(), -1);            // where each beat is afterwards
        std::vector<int> votes ((size_t) r.beatsInBar, 0);      // where the bar begins, if this beat keeps its place in it
        for (size_t b = 0; b < old.beats.size(); ++b)
        {
            const double at = moved (old.beats[b]);
            if (at < 0.0)
                continue;
            // At a join the beat stumbles, by up to half a beat. The count goes on evenly, so the correction brings what
            // comes after the join back onto the beat.
            const double since = r.beats.empty() ? beat : at - r.beats.back();
            if (since < 0.5 * beat)
                continue;
            if (since > 1.5 * beat)
                r.beats.push_back (at - 0.5 * since);
            const int place = (((int) b - first) % r.beatsInBar + r.beatsInBar) % r.beatsInBar;
            ++votes[(size_t) ((((int) r.beats.size() - place) % r.beatsInBar + r.beatsInBar) % r.beatsInBar)];
            now[b] = (int) r.beats.size();
            r.beats.push_back (at);
        }
        for (const auto& p : old.pauses)
            if (now[(size_t) p.from] >= 0 && now[(size_t) p.to] > now[(size_t) p.from])
                r.pauses.push_back ({ now[(size_t) p.from], now[(size_t) p.to] });
        r.firstBar = (int) (std::max_element (votes.begin(), votes.end()) - votes.begin());
        if (used && (r.beats.size() < 4 || out->strums.size() < 4))
            return nullptr;
        out->readings.push_back (std::move (r));
    }
    return out;
}

Workshop::Workshop (Player& p, std::function<void()> r) : player (p), ready (std::move (r)), thread ([this] { run(); })
{
}

Workshop::~Workshop()
{
    {
        const std::lock_guard<std::mutex> guard (lock);
        closing = true;
        ++wanted;
    }
    wake.notify_all();
    thread.join();
}

int Workshop::order (Order o)
{
    int number;
    {
        const std::lock_guard<std::mutex> guard (lock);
        next = std::move (o);
        number = ++wanted;
    }
    wake.notify_all();
    return number;
}

void Workshop::clear()
{
    order ({});
}

bool Workshop::busy() const
{
    const std::lock_guard<std::mutex> guard (lock);
    return finished != wanted;
}

void Workshop::waitUntilDone()
{
    std::unique_lock<std::mutex> guard (lock);
    done.wait (guard, [this] { return finished == wanted || closing; });
}

std::shared_ptr<const Outcome> Workshop::outcome() const
{
    const std::lock_guard<std::mutex> guard (lock);
    return last;
}

void Workshop::run()
{
    for (;;)
    {
        Order o;
        int number;
        {
            std::unique_lock<std::mutex> guard (lock);
            wake.wait (guard, [this] { return closing || next.has_value(); });
            if (closing)
                return;
            o = std::move (*next);
            next.reset();
            number = wanted;
        }

        std::shared_ptr<const Outcome> result;
        if (o.recording != nullptr)
            result = work (o, number);
        else
        {
            steps = 0;
            was = {};
            splicer.reset();
            stretcher.reset();
            cut.reset();
            clean.reset();
            cutPeaks.reset();
            cleanPeaks.reset();
            analysis.reset();
            takes.reset();
        }
        if (outdated (number) && result == nullptr)
            continue;

        player.publish (result != nullptr ? result->sound : nullptr);
        {
            const std::lock_guard<std::mutex> guard (lock);
            last = result;
            finished = number;
        }
        done.notify_all();
        if (ready)
            ready();
    }
}

/** Where the beats of the sound are. */
void Workshop::count (Sound& s) const
{
    s.steady.line = s.played.line = leadSeconds;
    if (correction.moves.empty() || correction.bpm <= 0.0)
        return;
    const guitar::Move& first = correction.moves.front();
    s.beatsInBar = correction.beatsInBar;
    s.steady = { lineOf (correction, std::min (first.from, first.to)), 60.0 / correction.bpm, {}, 0 };
    s.played = pulseOf (beats, firstBar, beatsInBar, first.from);
    if (s.played.beat <= 0.0)
        s.played = s.steady;
}

/** The take after a cut, as it was played: the rest takes some seconds, and nobody should wait that long to see it. */
void Workshop::preview (const Order& o, int number)
{
    auto sound = std::make_shared<Sound>();
    sound->recorded = cut;
    sound->clean = sound->paced = clean;
    sound->takeBegins = sound->steady.line = sound->played.line = leadSeconds;
    auto out = std::make_shared<Outcome>();
    out->order = number;
    out->preliminary = true;
    if (o.known != nullptr && ! correction.moves.empty())           // a cut take keeps its count, so its bars can be shown at once
    {
        out->correction = correction;
        out->sure = o.confirmed || (correction.clear && o.known->readings[(size_t) reading].sure);
        for (const guitar::Move& m : correction.moves)
            out->strums.push_back (m.from);
        count (*sound);
    }
    out->cuts = o.cuts;
    out->recordedPeaks = cutPeaks;
    out->cleanPeaks = out->pacedPeaks = cleanPeaks;
    out->analysis = std::make_shared<const Analysis>();
    out->report = report;
    out->sound = std::move (sound);
    player.publish (out->sound);
    {
        const std::lock_guard<std::mutex> guard (lock);
        last = std::move (out);
    }
    if (ready)
        ready();
}

/** Where the takes are, and what to keep of each: a moment before its first strum, and until its last one has rung out. */
std::shared_ptr<const FoundTakes> Workshop::lookForTakes (const Order& o, int number) const
{
    const AudioData all = o.takesIn.render (*o.recording, 0);
    auto out = std::make_shared<FoundTakes>();
    out->in = o.takesIn;
    out->pause = o.pause;
    const bool isKnown = o.cuts == o.takesIn && analysis != nullptr && ! analysis->strums.empty();
    out->takes = guitar::findTakes (all, isKnown ? analysis->strums : guitar::findStrums (all), o.pause, o.askedBpm, [this, number] { return outdated (number); });
    const double rate = all.sampleRate;
    int before = 0;
    for (const guitar::FoundTake& t : out->takes.all)
    {
        FoundTakes::Part p;
        p.from = std::clamp ((int) ((t.from - 0.1) * rate), before, all.frames);
        p.to = std::clamp (t.until < all.frames / rate ? (int) ((t.until - 0.05) * rate) : all.frames, p.from, all.frames);
        if (outdated (number))
            return nullptr;
        Cuts one (all.frames);
        one.keepOnly (p.from, p.to);
        if (const Ends e = findEnds (one.render (all, 0)); e.fade > 0)
        {
            if (e.noiseTo > e.noiseFrom && e.noiseFrom >= e.to)
                p.noise = { p.from + e.noiseFrom, p.from + e.noiseTo };
            p.to = p.from + e.to;
            p.fade = e.fade;
        }
        else
            p.fade = std::min (p.to - p.from, (int) (0.03 * rate));             // it was cut off while it still rang
        before = p.to;
        out->parts.push_back (p);
    }
    return out;
}

std::shared_ptr<const Outcome> Workshop::work (const Order& o, int number)
{
    // Each step is good as long as what it was made from is.
    if (o.recording != was.recording || ! (o.cuts == was.cuts))
        steps = 0;
    if (o.recording != was.recording)
        takes.reset();
    if (! (o.amounts == was.amounts) || (o.amounts.noise > 0.0f && ! (o.silence == was.silence)))
        steps &= ~(cleaned | corrected);
    if (o.listen != was.listen || o.askedBpm != was.askedBpm || o.askedRoughly != was.askedRoughly || o.songBpm != was.songBpm || o.withSong != was.withSong || ! (o.heard == was.heard))
        steps &= ~(analysed | corrected);
    if (o.reading != was.reading || o.beatsInBar != was.beatsInBar || o.barLater != was.barLater || o.fitBpm != was.fitBpm || o.rules != was.rules
        || o.grid != was.grid || ! (o.asPlayed == was.asPlayed))
        steps &= ~corrected;
    was = o;
    const int lead = (int) (leadSeconds * o.recording->sampleRate);
    const bool isNew = (steps & isCut) == 0;

    if (isNew)
    {
        splicer.reset();
        stretcher.reset();
        cut = std::make_shared<const AudioData> (o.cuts.render (*o.recording, lead));
        cutPeaks = std::make_shared<const Peaks> (*cut);
        steps = isCut;
    }
    if (outdated (number))
        return nullptr;
    if ((steps & cleaned) == 0)
    {
        splicer.reset();
        stretcher.reset();
        report = {};
        clean = cut;
        if (o.amounts.any())
        {
            // The silence that was shown lies in the recording. It counts only if it is still in the take.
            clean::Silence there;
            if (o.silence.known())
            {
                int at = lead;
                for (const Piece& p : o.cuts.all())
                {
                    const int from = std::max (p.from, o.silence.from), to = std::min (p.to, o.silence.to);
                    if (p.in == 1.0f && p.out == 1.0f && to - from > there.to - there.from)
                        there = { at + from - p.from, at + to - p.from };
                    at += p.length();
                }
            }
            if (o.silence.known() && ! there.known())
            {
                // It was cut away since, so its noise is learned from the recording.
                const AudioData both = joined (*o.recording, o.silence, *cut);
                const int extra = both.frames - cut->frames;
                AudioData all = clean::cleaned (both, o.amounts, { 0, extra }, &report);
                all.pcmFloat.erase (all.pcmFloat.begin(), all.pcmFloat.begin() + (long) extra * all.channels);
                all.frames -= extra;
                clean = std::make_shared<const AudioData> (std::move (all));
            }
            else
                clean = std::make_shared<const AudioData> (clean::cleaned (*cut, o.amounts, there, &report));
        }
        cleanPeaks = clean == cut ? cutPeaks : std::make_shared<const Peaks> (*clean);
        steps |= cleaned;
    }
    if (outdated (number))
        return nullptr;
    if (isNew && o.known == nullptr && o.listen)
        preview (o, number);

    if ((steps & analysed) == 0)
    {
        analysis = o.known != nullptr ? o.known : ! o.listen ? std::make_shared<const Analysis>() : std::make_shared<const Analysis> (analyse (without (*cut, lead), o.songBpm, o.withSong, o.askedBpm, o.heard));
        steps |= analysed;
    }
    if (outdated (number))
        return nullptr;

    if ((steps & corrected) == 0)
    {
        splicer.reset();
        stretcher.reset();
        correction = {};
        reading = 0;
        beats.clear();
        if (! analysis->readings.empty())
        {
            const double shift = lead / cut->sampleRate;
            std::vector<guitar::Strum> strums = analysis->strums;
            for (guitar::Strum& s : strums)
                s.seconds += shift;
            const int asked = std::clamp (o.reading, 0, (int) analysis->readings.size() - 1);
            guitar::Reading r = analysis->readings[(size_t) asked];
            reading = asked;
            for (double& b : r.beats)
                b += shift;
            if (o.beatsInBar > 0)
                r.beatsInBar = o.beatsInBar;
            r.firstBar = ((r.firstBar + o.barLater) % r.beatsInBar + r.beatsInBar) % r.beatsInBar;
            beatsInBar = r.beatsInBar;
            firstBar = r.firstBar;
            beats = r.beats;
            // A take that was meant for the song gets exactly the song's tempo.
            correction = guitar::findCorrection (*cut, strums, r, o.fitBpm > 0.0 ? o.fitBpm : o.fitBpm < 0.0 || o.askedRoughly ? 0.0 : o.askedBpm > 0.0 && ! analysis->fitsSong ? o.askedBpm : analysis->fitsSong ? o.songBpm : 0.0, o.rules, o.grid);
            std::vector<std::pair<double, double>> parts;
            int at = lead;
            for (const Piece& p : o.cuts.all())
            {
                for (const clean::Silence& s : o.asPlayed)
                    if (const int from = std::max (p.from, s.from), to = std::min (p.to, s.to); to > from)
                        parts.emplace_back ((at + from - p.from) / cut->sampleRate, (at + to - p.from) / cut->sampleRate);
                at += p.length();
            }
            guitar::leaveAsPlayed (correction, parts);
        }
        steps |= corrected;
    }
    if (outdated (number))
        return nullptr;
    if (isNew && o.known != nullptr)
        preview (o, number);

    auto out = std::make_shared<Outcome>();
    out->order = number;
    out->cuts = o.cuts;
    out->analysis = analysis;
    out->reading = reading;
    out->beatsInBar = beatsInBar;
    out->firstBar = firstBar;
    out->correction = correction;
    out->report = report;
    out->sure = ! correction.moves.empty() && (o.confirmed || (correction.clear && analysis->readings[(size_t) reading].sure));

    auto sound = std::make_shared<Sound>();
    sound->recorded = cut;
    sound->clean = clean;
    sound->paced = clean;
    for (const guitar::Move& m : correction.moves)
        out->strums.push_back (m.from);
    if (out->sure && (o.timing > 0.0f || o.loudness > 0.0f))
    {
        if (o.extreme)
        {
            if (stretcher == nullptr)
                stretcher = std::make_unique<guitar::Stretcher> (*clean, correction, o.rules);
            sound->paced = std::make_shared<const AudioData> (stretcher->render (o.timing, o.loudness));
            for (size_t i = 0; i < out->strums.size(); ++i)
                out->strums[i] = correction.moves[i].onGrid (o.timing);
        }
        else
        {
            if (splicer == nullptr)
                splicer = std::make_unique<guitar::Splicer> (*clean, correction, o.rules);
            const guitar::Plan plan = splicer->plan (o.timing, o.loudness);
            sound->paced = std::make_shared<const AudioData> (guitar::render (*clean, plan));
            for (size_t i = 0; i < std::min (out->strums.size(), plan.strums.size()); ++i)
                out->strums[i] = (double) plan.strums[i] / clean->sampleRate;
        }
    }
    sound->takeBegins = leadSeconds;
    count (*sound);
    out->recordedPeaks = cutPeaks;
    out->cleanPeaks = cleanPeaks;
    out->pacedPeaks = sound->paced == clean ? cleanPeaks : std::make_shared<const Peaks> (*sound->paced);
    out->sound = std::move (sound);

    if (! o.takesIn.all().empty())
    {
        if (takes == nullptr || ! (takes->in == o.takesIn) || takes->pause != o.pause)
        {
            // Everything else is ready, and looking through a long recording takes its time.
            {
                const std::lock_guard<std::mutex> guard (lock);
                last = std::make_shared<const Outcome> (*out);
            }
            player.publish (out->sound);
            if (ready)
                ready();
            const auto found = lookForTakes (o, number);
            if (outdated (number) || found == nullptr)
                return nullptr;
            takes = found;
        }
        out->takes = takes;
    }
    return out;
}

} // namespace julienne::tahdistin
