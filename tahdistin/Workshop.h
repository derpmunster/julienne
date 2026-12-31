/*
  ==============================================================================
    Tahdistin - Workshop.h

    Everything that takes longer than a moment, on a thread of its own: cuts,
    cleaning, finding the beat, correcting.

    It gets orders and always works on the newest one. What the last order has
    in common with it is not done again: turning Timing only plans anew, and
    turning Noise doesn't look for the beat anew.
  ==============================================================================
*/
#pragma once

#include "Clean.h"
#include "Cuts.h"
#include "Player.h"

#include "../guitar/Corrected.h"
#include "../guitar/Takes.h"

#include <condition_variable>
#include <functional>
#include <optional>
#include <thread>

namespace julienne::tahdistin
{

/** Silence before every take, so that a first strum has room to come earlier. */
constexpr double leadSeconds = 0.25;

/** Strums and readings of a take, in seconds from its beginning. Saved with the project, so that it opens as it was. */
struct Analysis
{
    std::vector<guitar::Strum> strums;
    std::vector<guitar::Reading> readings;
    bool fitsSong = false;                      // it was played at the song's tempo
};

/** How a take is counted, with everything that was changed by hand. */
struct Count
{
    std::shared_ptr<const Analysis> analysis;   // nullptr = not known yet
    int reading = 0;
    int beatsInBar = 4, firstBar = 0;           // which beat of the reading is the first one of a bar
    bool sure = false;                          // enough to correct the take
};

/** The same count for the take after another cut, so that it needn't be listened to again. nullptr if the count isn't sure,
    or if hardly anything is left. */
std::shared_ptr<const Analysis> carried (const Count&, const Cuts& before, const Cuts& after, double sampleRate);

/** What most takes of a recording agree on. It helps to count one of them. */
struct Heard
{
    double bpm = 0.0;                           // 0 = nothing
    int beatsInBar = 0;
    bool operator== (const Heard&) const = default;
};

/** The takes in a long recording. */
struct FoundTakes
{
    /** What to keep of the recording to have one of them alone, in frames of it as it was looked through. */
    struct Part
    {
        int from = 0, to = 0, fade = 0;         // fade: at its end
        clean::Silence noise;                   // the longest rest behind it, if there is one
    };

    Cuts in;                                    // what was looked through
    double pause = 0.0;                         // as asked for
    guitar::Takes takes;
    std::vector<Part> parts;                    // one for each of takes.all
};

struct Order
{
    // What the take is
    std::shared_ptr<const AudioData> recording;
    Cuts cuts;
    clean::Silence silence;                     // in the recording
    clean::Amounts amounts;

    // How it is read
    bool listen = true;                         // false: nobody has asked for the beat, so it isn't looked for
    double songBpm = 0.0;                       // of the project, 0 = unknown
    bool withSong = false;                      // recorded while the song played, so that is its tempo
    double askedBpm = 0.0;                      // typed by hand, 0 = none
    bool askedRoughly = false;                  // tapped by hand
    int reading = 0;                            // which suggestion
    bool confirmed = false;                     // by a click on it
    int beatsInBar = 0;                         // 0 = as found
    int barLater = 0;                           // beats that the bar was moved by hand

    guitar::Rules rules = guitar::Rules::now;   // older ones for a project that was finished with them

    double fitBpm = 0.0;                        // the tempo that the corrected take gets, 0 = its own or the song's

    int grid = 0;                               // strict places in a beat, 0 = by itself
    std::vector<clean::Silence> asPlayed;       // parts of the recording whose strums stay as they were played

    // How strongly it is corrected
    float timing = 1.0f, loudness = 1.0f;
    bool extreme = false;
    std::shared_ptr<const Analysis> known;      // from a project, for exactly these cuts
    Heard heard;                                // when this is one of several takes

    Cuts takesIn;                               // where to look for takes, which may be more than `cuts`. Empty = nobody asked
    double pause = 0.0;                         // that ends a take, 0 = find out
};

/** The highest and lowest sample of every 64, to draw a long take in no time. */
struct Peaks
{
    static constexpr int step = 64;
    std::vector<std::pair<float, float>> all;   // low, high
    explicit Peaks (const AudioData&);
};

struct Outcome
{
    int order = 0;                              // number of the order it belongs to
    bool preliminary = false;                   // the beat isn't known yet, but the cuts are already there
    Cuts cuts;
    std::shared_ptr<const Peaks> recordedPeaks, cleanPeaks, pacedPeaks;
    std::shared_ptr<const Sound> sound;
    std::shared_ptr<const Analysis> analysis;
    int reading = 0;                            // the one that is used
    int beatsInBar = 4, firstBar = 0;           // which of its beats is the first one of a bar
    bool sure = false;                          // enough to correct it
    guitar::Correction correction;              // in seconds of the sound, silence included
    std::vector<double> strums;                 // where they are now, one for each of correction.moves
    clean::Report report;
    std::shared_ptr<const FoundTakes> takes;    // nullptr = not asked for, or not known yet
};

/** The song's tempo is a help only if the take was played at it. Otherwise the take speaks for itself. */
Analysis analyse (const AudioData&, double songBpm, bool withSong, double askedBpm, const Heard& = {});

class Workshop
{
public:
    /** ready is called on the workshop's thread whenever there is another outcome, also a preliminary one. */
    Workshop (Player&, std::function<void()> ready);
    ~Workshop();

    /** Returns the order's number. */
    int order (Order);
    void clear();
    bool busy() const;
    /** For a host that renders to a file, where nothing may be missing. */
    void waitUntilDone();
    std::shared_ptr<const Outcome> outcome() const;

private:
    void run();
    void preview (const Order&, int number);
    std::shared_ptr<const Outcome> work (const Order&, int number);
    std::shared_ptr<const FoundTakes> lookForTakes (const Order&, int number) const;
    bool outdated (int number) const { return number != wanted; }

    Player& player;
    std::function<void()> ready;

    mutable std::mutex lock;
    std::condition_variable wake, done;
    std::optional<Order> next;
    std::shared_ptr<const Outcome> last;
    std::atomic<int> wanted { 0 };
    int finished = 0;
    bool closing = false;

    // Only the thread uses these: what it did last, and for what.
    enum Step { isCut = 1, cleaned = 2, analysed = 4, corrected = 8 };
    int steps = 0;
    Order was;
    std::shared_ptr<const AudioData> cut, clean;
    std::shared_ptr<const Peaks> cutPeaks, cleanPeaks;
    clean::Report report;
    std::shared_ptr<const Analysis> analysis;
    guitar::Correction correction;
    int reading = 0, beatsInBar = 4, firstBar = 0;      // as in the outcome
    std::vector<double> beats;                          // of the reading, in seconds of the sound
    std::shared_ptr<const FoundTakes> takes;
    void count (Sound&) const;
    std::unique_ptr<guitar::Splicer> splicer;
    std::unique_ptr<guitar::Stretcher> stretcher;

    std::thread thread;                         // last: it uses everything above
};

} // namespace julienne::tahdistin
