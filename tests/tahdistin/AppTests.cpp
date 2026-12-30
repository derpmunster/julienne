/*
  ==============================================================================
    Tahdistin - AppTests.cpp

    The app with a sound card that isn't there: a guitar plays into it, what
    would be heard is written down, and it can be pulled out in the middle of a
    take. Its clock runs ten times as fast as a real one.
  ==============================================================================
*/
#include "../../standalone/Host.h"

#include "../Check.h"
#include "../guitar/MadeUp.h"

#include <thread>

using namespace julienne;
using namespace julienne::tests;
using namespace julienne::tahdistin;

namespace
{

void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

template <typename Condition>
bool until (Condition done, int ms = 20000)
{
    for (const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms; juce::Time::getMillisecondCounter() < end; pump (5))
        if (done())
            return true;
    return false;
}

//==============================================================================
/** All sound cards of a computer, and what happens to them. */
struct Desk
{
    juce::StringArray inputs { "Microphone", "Guitar box" }, outputs { "Speakers", "Headphones" };      // the first ones are Windows' choice
    double inputRate = 48000.0, outputRate = 44100.0;
    juce::AudioBuffer<float> played;                            // into the inputs, from each start on and round and round
    std::vector<float> heard[2];                                // from the outputs since the last start
    juce::String lastOpened;
    std::atomic<int> openInputs { 0 }, openOutputs { 0 };
    int scans = 0, opened = 0;
    bool taken = false;                                         // another program has them for itself
    std::atomic<bool> pulled { false };                         // the one that is open
    std::atomic<bool> stuck { false };                          // it says nothing any more, without telling anybody
    std::atomic<int> gaps { 1 };                                // that Windows has counted
    bool byHand = false;                                        // the test calls turn(), no thread does
};

class MadeUpDevice final : public juce::AudioIODevice
{
public:
    MadeUpDevice (Desk& d, const juce::String& deviceName, bool isInput) : juce::AudioIODevice (deviceName, "Made up"), desk (d), input (isInput) {}
    ~MadeUpDevice() override { close(); }

    juce::StringArray getOutputChannelNames() override { return input ? juce::StringArray() : juce::StringArray ("1", "2"); }
    juce::StringArray getInputChannelNames() override { return input ? juce::StringArray ("1", "2") : juce::StringArray(); }
    juce::Array<double> getAvailableSampleRates() override { return { rate() }; }
    juce::Array<int> getAvailableBufferSizes() override { return { frames }; }
    int getDefaultBufferSize() override { return frames; }
    bool isOpen() override { return isOpened; }
    bool isPlaying() override { return callback != nullptr && ! desk.pulled; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return frames; }
    double getCurrentSampleRate() override { return rate(); }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return input ? juce::BigInteger() : channels; }
    juce::BigInteger getActiveInputChannels() const override { return input ? channels : juce::BigInteger(); }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    int getXRunCount() const noexcept override { return desk.gaps; }

    juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double, int) override
    {
        close();
        ++desk.opened;
        if (desk.taken || ! (input ? desk.inputs : desk.outputs).contains (getName()))
            return "No";
        channels = input ? ins : outs;
        check ((input ? outs : ins).isZero(), "only the %s is asked for", input ? "input" : "output");
        desk.lastOpened = getName();
        desk.pulled = false;
        isOpened = true;
        ++(input ? desk.openInputs : desk.openOutputs);
        return {};
    }

    void close() override
    {
        stop();
        if (std::exchange (isOpened, false))
            --(input ? desk.openInputs : desk.openOutputs);
    }

    void start (juce::AudioIODeviceCallback* c) override
    {
        c->audioDeviceAboutToStart (this);
        at = 0;
        if (! input)
            for (auto& h : desk.heard)
                h.clear();
        callback = c;
        if (! desk.byHand)
            clock = std::thread ([this]
            {
                auto before = std::chrono::steady_clock::now();
                for (double due = 1.0; callback != nullptr && ! desk.pulled;)
                {
                    for (; due >= 1.0 && callback != nullptr && ! desk.pulled; due -= 1.0)
                        turn();
                    std::this_thread::sleep_for (std::chrono::milliseconds (1));        // on Windows it may be 16
                    const auto now = std::chrono::steady_clock::now();
                    // After a busy machine has stood still, it doesn't pour in everything at once.
                    due += 10.0 * rate() / frames * std::min (0.05, std::chrono::duration<double> (now - before).count());
                    before = now;
                }
            });
    }

    void stop() override
    {
        juce::AudioIODeviceCallback* const c = callback.exchange (nullptr);
        if (clock.joinable())
            clock.join();
        if (c != nullptr)
            c->audioDeviceStopped();
    }

    /** What Windows does after another sample rate was chosen in its settings. */
    void changeRate (double hz)
    {
        juce::AudioIODeviceCallback* const c = callback;
        stop();
        (input ? desk.inputRate : desk.outputRate) = hz;
        start (c);
    }

    void turn()
    {
        if (desk.stuck)
            return;
        float in[2][frames] {}, out[2][frames] {};
        const float* ins[2];
        float* outs[2];
        int n = 0;
        for (int c = 0; c < 2; ++c)
            if (channels[c])
            {
                for (int i = 0; i < frames && input && desk.played.getNumSamples() > 0; ++i)
                    in[n][i] = desk.played.getSample (c, (at + i) % desk.played.getNumSamples());
                ins[n] = in[n];
                outs[n] = out[n];
                ++n;
            }
        if (juce::AudioIODeviceCallback* const c = callback)
        {
            const long before = allocations;
            c->audioDeviceIOCallbackWithContext (ins, input ? n : 0, outs, input ? 0 : n, frames, {});
            allocated += allocations - before;
        }
        at += frames;
        for (int c = 0; c < 2 && ! input; ++c)
            desk.heard[c].insert (desk.heard[c].end(), out[c], out[c] + frames);
    }

    long allocated = 0;                                         // only right if nothing else runs: by hand

private:
    static constexpr int frames = 480;
    double rate() const { return input ? desk.inputRate : desk.outputRate; }

    Desk& desk;
    const bool input;
    juce::BigInteger channels;
    std::atomic<juce::AudioIODeviceCallback*> callback { nullptr };
    std::thread clock;
    bool isOpened = false;
    int at = 0;
};

class MadeUpCards final : public juce::AudioIODeviceType
{
public:
    explicit MadeUpCards (Desk& d) : juce::AudioIODeviceType ("Made up"), desk (d) {}
    void scanForDevices() override { ++desk.scans; }
    juce::StringArray getDeviceNames (bool wantInputs) const override { return wantInputs ? desk.inputs : desk.outputs; }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool asInput) const override { return getDeviceNames (asInput).indexOf (d->getName()); }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String& out, const juce::String& in) override
    {
        return last = new MadeUpDevice (desk, in.isNotEmpty() ? in : out, in.isNotEmpty());
    }

    /** Its cable is pulled out, and a moment later Windows tells. */
    void pull (const juce::String& name)
    {
        desk.inputs.removeString (name);
        desk.outputs.removeString (name);
        desk.pulled = true;
        callDeviceChangeListeners();
    }

    MadeUpDevice* last = nullptr;

private:
    Desk& desk;
};

//==============================================================================
/** The app from one start to the next. */
struct Run
{
    Run (Desk& desk, const juce::File& folder, const juce::File& file = {}, int toQuestions = -1)
        : cards (new MadeUpCards (desk)), host (std::unique_ptr<juce::AudioIODeviceType> (cards), folder), window (host.session, host.tools()), answer (toQuestions)
    {
        host.onChange = [this] { window.refresh(); };
        host.ask = [this] (const juce::String&, const juce::String&, const juce::StringArray&, std::function<void (int)> a) { ++asked; if (answer >= 0) a (answer); };
        host.start();
        if (file != juce::File())
            host.open (file);
    }

    tahdistin::Session& session() { return host.session; }
    bool settle() { return until ([this] { return ! session().isWorking() && ! session().isRecording(); }) && (pump (30), true); }
    /** The same key twice within half a second is a slip of the finger, and nothing happens. So it is only pressed after that. */
    void press (int key, bool ctrl = false)
    {
        const juce::uint32 now = juce::Time::getMillisecondCounter();
        if (key == lastKey && now - pressedAt < 520)
            pump ((int) (520 - (now - pressedAt)));
        lastKey = key;
        pressedAt = juce::Time::getMillisecondCounter();
        window.key (juce::KeyPress (key, ctrl ? juce::ModifierKeys::commandModifier : juce::ModifierKeys(), 0));
    }
    /** Seconds by the made-up clock. */
    void record (double seconds)
    {
        press ('r');
        until ([&] { return session().recordedSeconds() >= seconds || ! session().isRecording(); });
        press (juce::KeyPress::spaceKey);
        settle();
    }

    MadeUpCards* cards;
    Host host;
    tahdistin::Window window;
    int lastKey = 0;
    juce::uint32 pressedAt = 0;
    int asked = 0, answer;                                      // below 0: leaves the question open
};

bool same (const AudioData* a, const AudioData* b)
{
    return a != nullptr && b != nullptr && a->frames == b->frames && a->channels == b->channels && a->pcm16 == b->pcm16 && a->pcmFloat == b->pcmFloat;
}

/** Whether the take is exactly what was played into one input, or into both. */
bool isWhatWasPlayed (const AudioData& take, const juce::AudioBuffer<float>& played, int firstChannel)
{
    const int all = played.getNumSamples();
    for (int from = 0; from < all; from += 480)                 // the input may have been open for a while
    {
        bool right = true;
        for (int i = 0; i < take.frames && right; i += i < 20000 ? 1 : 7)
            for (int c = 0; c < take.channels; ++c)
                right = right && std::abs (take.at (c, i) - played.getSample (firstChannel + c, (from + i) % all)) < 3.0e-7f;
        if (right)
            return true;
    }
    return false;
}

/** A guitar in the first input and nothing in the second one, which hums and hisses by itself. */
void plugIn (Desk& desk)
{
    const auto all = patterns (false);
    const auto made = makeUp (*std::find_if (all.begin(), all.end(), [] (const Pattern& p) { return p.beatsInBar == 4; }), 110.0, 7u);
    juce::Random random (3);
    const int length = (int) (made.audio.frames / made.audio.sampleRate * desk.inputRate) / 480 * 480;
    desk.played.setSize (2, length);
    for (int i = 0; i < length; ++i)
    {
        const double at = i * made.audio.sampleRate / desk.inputRate;
        const int whole = (int) at;
        const float part = (float) (at - whole);
        desk.played.setSample (0, i, 0.6f * ((1.0f - part) * made.audio.at (0, whole) + part * made.audio.at (0, whole + 1)));
        desk.played.setSample (1, i, 0.0008f * (random.nextFloat() - 0.5f) + 0.0005f * std::sin ((float) i * 0.00654f));
    }
}

//==============================================================================
void testTheTake (const juce::File& folder)
{
    const juce::File kept = folder.getChildFile ("Latest take");
    Desk desk;
    plugIn (desk);

    std::puts ("The first start");
    auto app = std::make_unique<Run> (desk, folder);
    pump (100);
    check (app->session().source() == nullptr && app->session().problem().isEmpty(), "opens empty and without a message");
    check (desk.scans == 0 && desk.opened == 0, "and leaves the sound card alone");
    app->press (juce::KeyPress::spaceKey);
    pump (20);
    check (desk.opened == 0, "also when there is nothing to play");

    std::puts ("Recording");
    app->press ('r');
    check (app->session().isRecording() && desk.openInputs == 1 && desk.lastOpened == "Microphone", "R records from the input that Windows uses");
    until ([&] { return app->session().recordedSeconds() > 20.0; });
    check (app->session().player.inputLevel() > 0.01f, "with its level to see");
    app->press (juce::KeyPress::spaceKey);
    check (! app->session().isRecording(), "the space bar ends it");
    check (app->settle() && app->session().source() != nullptr && app->session().problem().isEmpty(), "and the take is there");
    if (app->session().source() == nullptr)
        return;
    {
        const AudioData& take = *app->session().source()->audio;
        check (take.sampleRate == 48000.0 && take.frames > 20 * 48000, "at the input's own sample rate");
        check (take.channels == 1, "a guitar in one of two inputs is a mono take");
        check (isWhatWasPlayed (take, desk.played, 0), "exactly as it was played");
        check (! app->session().isDetected() && ! app->session().isQuantized(), "and nothing is done to it");
        app->session().detect();
        app->settle();
        const auto o = app->session().outcome();
        check (o != nullptr && o->sure && std::abs (o->correction.bpm - 110.0) < 1.0, "its beat is found when asked for");
    }
    check (desk.openOutputs == 0 && desk.heard[0].empty(), "nothing went to the speakers meanwhile");
    check (until ([&] { return desk.openInputs == 0; }, 3000), "soon after that the input is closed");

    std::puts ("Listening");
    app->press (juce::KeyPress::spaceKey);
    check (desk.openOutputs == 1 && desk.openInputs == 0 && desk.lastOpened == "Speakers", "the space bar plays through the speakers");
    until ([&] { return app->session().player.position() > 6.0; });
    app->press (juce::KeyPress::spaceKey);
    pump (30);
    {
        float loudest = 0.0f, apart = 0.0f;
        for (size_t i = 0; i < desk.heard[0].size(); ++i)
        {
            loudest = std::max (loudest, std::abs (desk.heard[0][i]));
            apart = std::max (apart, std::abs (desk.heard[0][i] - desk.heard[1][i]));
        }
        check (loudest > 0.05f && apart == 0.0f, "a mono take is heard on both sides (up to %.2f)", loudest);
        check (! app->session().player.isListening() && std::abs (desk.heard[0].back()) == 0.0f, "and stops at once");
    }
    const auto stopped = juce::Time::getMillisecondCounter();

    std::puts ("Keeping the take");
    {
        tahdistin::Session& s = app->session();
        s.remove ({ 48000, 96000 });
        s.set (settingTiming, 0.4f);
        s.set (settingNoise, 0.3f);
        s.setBeatsInBar (3);
        app->settle();
        s.quantize (true);
        dynamic_cast<juce::Slider&> (*app->window.findChildWithID ("songTempo")).setValue (111.5, juce::sendNotificationSync);
        app->settle();
        check (s.isWorkedOn() && ! s.hasWav(), "the take is worked on");
    }
    check (until ([&] { return desk.openOutputs == 0; }, 8000), "the speakers are closed when nothing was played for a while");
    check (juce::Time::getMillisecondCounter() - stopped > 4000, "but not at once");
    const juce::File crash = folder.getSiblingFile (folder.getFileName() + " crash");
    folder.copyDirectoryTo (crash);
    const juce::File wav = app->session().writeWav (folder.getChildFile ("wavs"));
    const auto source = app->session().source();
    const Cuts cuts = app->session().cuts();
    const double bpm = app->session().outcome()->correction.bpm;
    check (app->session().hasWav() && app->host.finish().isEmpty(), "closing keeps it without a question");
    app.reset();
    check (desk.openInputs == 0 && desk.openOutputs == 0 && kept.getNumberOfChildFiles (juce::File::findFiles) == 2, "in two files");

    std::puts ("The next start");
    {
        const int scans = desk.scans, opened = desk.opened;
        app = std::make_unique<Run> (desk, folder);
        tahdistin::Session& s = app->session();
        check (s.source() != nullptr && same (s.source()->audio.get(), source->audio.get()) && s.source()->name == "Recording 1", "opens with the same take");
        check (app->settle() && s.cuts() == cuts && s.get (settingTiming) == 0.4f && s.get (settingNoise) == 0.3f && s.hasWav() && s.isWorkedOn(), "with the same cuts and settings");
        check (s.isQuantized() && s.songBpm() == 111.5, "quantized as before, and with the same song tempo");
        check (s.outcome()->correction.beatsInBar == 3 && s.outcome()->correction.bpm == bpm, "counted the same way");
        const juce::File again = s.writeWav (folder.getChildFile ("wavs"));
        check (again != wav && again.hasIdenticalContentTo (wav), "and it sounds the same to the bit");
        check (desk.scans == scans && desk.opened == opened, "the sound card is left alone until it is needed");
    }
    {
        Run after (desk, crash);
        check (after.settle() && after.session().source() != nullptr && same (after.session().source()->audio.get(), source->audio.get()) && after.session().cuts() == cuts, "also after a crash, up to the last second");
    }

    std::puts ("Before a take is replaced");
    app->record (3.0);
    check (app->asked == 0 && app->session().source()->name == "Recording 2", "one with a WAV goes without a question, and the next one has the next number");
    app->record (3.0);
    check (app->asked == 0 && app->session().source()->name == "Recording 3", "a fresh one too: it is just played once more");
    app->session().undo();
    check (app->settle() && app->session().source()->name == "Recording 2", "Undo has it");
    app->session().redo();
    app->settle();
    app->session().remove ({ 0, 20000 });
    app->settle();
    app->press ('r');
    check (app->asked == 1 && ! app->session().isRecording(), "one that is worked on asks first");
    app->press ('r');
    check (app->asked == 1, "once");
    app->host.finish();
    app = std::make_unique<Run> (desk, folder);
    app->settle();
    app->answer = 2;
    app->press ('r');
    check (app->asked == 1 && ! app->session().isRecording() && app->session().source()->name == "Recording 3", "Cancel leaves everything as it is");
    app->window.filesDropped ({ wav.getFullPathName() }, 0, 0);
    check (app->asked == 2 && ! app->session().isLoading(), "it asks before a file, too");
    app->answer = 1;
    app->record (3.0);
    check (app->asked == 3 && app->session().source()->name == "Recording 4", "without saving it goes on");
    app->host.finish();
    app = std::make_unique<Run> (desk, folder);
    app->settle();
    app->answer = 0;
    app->press ('r');
    check (app->asked == 1 && app->session().isRecording(), "a recording from the last time isn't replaced without asking either");
    check (tahdistin::Session::standardFolder().findChildFiles (juce::File::findFiles, false, "Recording 4*.wav").size() == 1, "and saved first if wanted");
    for (const juce::File& f : tahdistin::Session::standardFolder().findChildFiles (juce::File::findFiles, false, "Recording 4*.wav"))
        f.deleteFile();

    std::puts ("Closing in the middle of a recording");
    until ([&] { return app->session().recordedSeconds() > 4.0; });
    check (app->host.finish().isEmpty() && desk.openInputs == 0, "ends it");
    app = std::make_unique<Run> (desk, folder);
    check (app->session().source() != nullptr && app->session().source()->name == "Recording 5" && app->session().source()->audio->frames > 4 * 48000, "and it is there the next time");
    crash.deleteRecursively();
}

//==============================================================================
void testTheSoundCard (const juce::File& folder)
{
    const juce::File kept = folder.getChildFile ("Latest take");
    Desk desk;
    plugIn (desk);
    const int length = desk.played.getNumSamples();

    std::puts ("Choosing");
    auto app = std::make_unique<Run> (desk, folder);
    SoundCard& card = app->host.card;
    check (card.names (SoundCard::Side::input)[0] == "Microphone" && card.inputs() == 2, "the names and the inputs");
    check (card.choose ({ "Guitar box", "Headphones", 2 }).isEmpty() && desk.openInputs + desk.openOutputs == 0, "a choice opens nothing");
    std::swap (desk.inputs.getReference (0), desk.inputs.getReference (1));
    app->record (3.0);
    check (desk.lastOpened == "Guitar box" && app->session().source()->audio->channels == 1 && isWhatWasPlayed (*app->session().source()->audio, desk.played, 1), "only the second input of the guitar box");
    check (app->session().problem().contains ("Nothing came in from Guitar box"), "where nothing is plugged in, and that is told: %s", app->session().problem().toRawUTF8());
    card.close();
    desk.byHand = true;
    app->press ('r');
    app->press (juce::KeyPress::spaceKey);
    check (! app->session().isRecording() && app->session().source()->name == "Recording 1" && app->session().problem().isEmpty(), "a slip of the finger is nothing to talk about");
    desk.byHand = false;
    app->press (juce::KeyPress::spaceKey);
    check (desk.lastOpened == "Headphones" && desk.openOutputs == 1, "the headphones");
    until ([&] { return app->session().player.position() > 0.5; });
    check (card.choose ({ "Guitar box", {}, 0 }).isEmpty() && desk.lastOpened == "Speakers" && app->session().player.isListening(), "listening goes on through others");
    app->press (juce::KeyPress::spaceKey);
    check (card.watch (true).isEmpty() && desk.openInputs == 1 && desk.openOutputs == 0, "the input can be watched");
    pump (1800);
    check (desk.openInputs == 1 && app->session().player.inputLevel() > 0.0f, "for as long as wanted");
    app->press ('r');
    pump (200);
    app->press ('r');
    check (app->session().isRecording(), "and recorded from meanwhile, however long R is held down");
    app->press (juce::KeyPress::spaceKey);
    app->settle();
    pump (1800);
    check (desk.openInputs == 1, "is watched after it again");
    card.watch (false);
    check (until ([&] { return desk.openInputs == 0; }, 3000), "and closed after that");

    std::puts ("Two different sides");
    juce::File file;
    {
        const juce::AudioBuffer<float> before (desk.played);
        for (int i = 0; i < length; ++i)
            desk.played.setSample (1, i, 0.7f * desk.played.getSample (0, (i + 5000) % length));
        app->record (3.0);
        check (app->session().source()->audio->channels == 2 && isWhatWasPlayed (*app->session().source()->audio, desk.played, 0), "stay two");
        file = app->session().writeWav (folder.getChildFile ("wavs"));
        desk.played.clear();
        app->record (3.0);
        check (app->session().problem().contains ("Nothing came in from Guitar box"), "silence is told: %s", app->session().problem().toRawUTF8());
        desk.played = before;
    }

    std::puts ("Trouble");
    app->press ('r');
    until ([&] { return app->session().recordedSeconds() > 3.0; });
    app->cards->pull ("Guitar box");
    check (! app->session().isRecording() && app->session().problem().contains ("Guitar box was disconnected"), "pulled out: %s", app->session().problem().toRawUTF8());
    app->settle();
    check (app->session().source()->audio->frames > 3 * 48000 && isWhatWasPlayed (*app->session().source()->audio, desk.played, 0) && app->session().problem().isNotEmpty(), "the take up to there is saved, and the message stays");
    app->press ('r');
    check (! app->session().isRecording() && app->session().problem().contains ("Guitar box isn't connected"), "no other input takes its place: %s", app->session().problem().toRawUTF8());
    desk.inputs.add ("Guitar box");
    app->press ('r');
    check (app->session().isRecording() && desk.lastOpened == "Guitar box" && app->session().problem().isEmpty(), "back again, it records");
    until ([&] { return app->session().recordedSeconds() > 3.0; });
    app->cards->last->changeRate (44100.0);
    const bool ended = until ([&] { return ! app->session().isRecording(); }, 2000) && app->settle()
                       && until ([&] { return app->session().problem().isNotEmpty(); }, 2000);        // the card looks a few times a second
    check (ended && app->session().problem().contains ("changed in Windows"), "another sample rate ends it: %s", app->session().problem().toRawUTF8());
    check (app->session().source()->audio->sampleRate == 48000.0 && isWhatWasPlayed (*app->session().source()->audio, desk.played, 0), "with the take up to there at the old one");
    pump (300);
    app->press ('r');
    until ([&] { return app->session().recordedSeconds() > 3.0; });
    check (app->session().problem().isEmpty(), "it records again");
    ++desk.gaps;
    app->press (juce::KeyPress::spaceKey);
    check (app->settle() && app->session().problem().contains ("may be missing"), "a gap is told: %s", app->session().problem().toRawUTF8());
    app->press ('r');
    until ([&] { return app->session().recordedSeconds() > 3.0; });
    desk.stuck = true;
    const bool noticed = until ([&] { return ! app->session().isRecording(); }, 3000) && app->settle();
    check (noticed && app->session().problem().contains ("Guitar box stopped"), "a device that stops without a word: %s", app->session().problem().toRawUTF8());
    check (app->session().source()->audio->frames > 3 * 44100 && desk.openInputs == 0, "with the take up to there, too");
    desk.stuck = false;
    desk.taken = true;
    app->press ('r');
    check (! app->session().isRecording() && app->session().problem().contains ("can't be opened"), "used by another program: %s", app->session().problem().toRawUTF8());
    app->press (juce::KeyPress::spaceKey);
    check (! app->session().player.isListening() && app->session().problem().contains ("Speakers can't be opened"), "the speakers: %s", app->session().problem().toRawUTF8());
    desk.taken = false;
    desk.outputs.removeString ("Headphones");
    card.choose ({ {}, "Headphones", 0 });
    app->press (juce::KeyPress::spaceKey);
    check (app->session().player.isListening() && desk.lastOpened == "Speakers" && app->session().problem().isEmpty(), "missing headphones: through what there is");
    app->press (juce::KeyPress::spaceKey);
    desk.inputs.clear();
    app->press ('r');
    check (app->session().problem().contains ("no input"), "nothing to record from: %s", app->session().problem().toRawUTF8());
    desk.inputs = { "Microphone" };
    desk.inputRate = 48000.0;
    app->press ('r');
    app->host.open (file);
    check (app->session().isRecording() && app->session().problem().contains ("Stop the recording"), "a file doesn't end a recording: %s", app->session().problem().toRawUTF8());
    app->press (juce::KeyPress::spaceKey);
    app->settle();

    std::puts ("Files");
    app->host.open (file);
    check (app->settle() && app->session().source()->name == file.getFileNameWithoutExtension(), "one from the icon is loaded");
    app->session().undo();
    app->settle();
    app->host.finish();
    app = std::make_unique<Run> (desk, folder, file, 1);
    check (app->settle() && app->asked == 1 && app->session().source()->path == file.getFullPathName(), "also at the start, after asking about the recording from the last time");
    app->host.finish();
    app = std::make_unique<Run> (desk, folder);
    check (app->settle() && app->session().source()->name == file.getFileNameWithoutExtension() && kept.getNumberOfChildFiles (juce::File::findFiles) == 2, "and kept, in place of the take before");
    const juce::File state = kept.getChildFile ("Latest take.tahdistin");
    {
        app->host.finish();
        app.reset();
        juce::MemoryBlock bytes;
        state.loadFileAsData (bytes);
        for (int i = 0; i < 3; ++i)
        {
            const juce::File flac = kept.findChildFiles (juce::File::findFiles, false, "*.flac")[0];
            if (i == 0)
                state.replaceWithData (bytes.getData(), bytes.getSize() / 2);
            else if (i == 1)
                flac.replaceWithData (bytes.getData(), bytes.getSize());
            else
                flac.deleteFile();
            Run broken (desk, folder);
            broken.settle();
            check (broken.session().source() == nullptr && broken.session().problem().contains ("damaged") && ! kept.exists(), "%s: %s",
                   i == 0 ? "half a file" : i == 1 ? "a damaged recording" : "a missing one", broken.session().problem().toRawUTF8());
            broken.host.open (file);
            check (broken.settle() && broken.host.finish().isEmpty() && kept.getNumberOfChildFiles (juce::File::findFiles) == 2, "the next take is kept as always");
        }
        check (folder.findChildFiles (juce::File::findDirectories, false, "Damaged take*").size() == 3, "and what is left of the damaged ones too");
    }
    kept.deleteRecursively();
    kept.replaceWithText ("in the way");
    {
        Run full (desk, folder);
        full.host.open (file);
        const bool told = until ([&] { return full.session().problem().contains ("can't be kept"); }, 5000);
        check (told, "told when it can't be kept: %s", full.session().problem().toRawUTF8());
        check (full.host.finish().isNotEmpty(), "also at closing");
        kept.deleteFile();
        check (full.host.finish().isEmpty() && kept.isDirectory(), "until it works again");
    }

    std::puts ("The audio thread");
    {
        desk.byHand = true;
        Run quiet (desk, folder.getChildFile ("quiet"));
        quiet.session().load (file);
        quiet.settle();
        quiet.press (juce::KeyPress::spaceKey);
        for (int i = 0; i < 300; ++i)
            quiet.cards->last->turn();
        check (quiet.cards->last->allocated == 0 && quiet.session().player.position() > 2.0, "listening allocates nothing");
        quiet.press (juce::KeyPress::spaceKey);
        quiet.press ('r');
        for (int i = 0; i < 300; ++i)
            quiet.cards->last->turn();
        check (quiet.cards->last->allocated == 0 && quiet.session().isRecording(), "recording neither");
    }
}

} // namespace

/** Without an argument both parts, otherwise "take" or "card". */
int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::String part = argc > 1 ? argv[1] : "";
    const juce::File folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tahdistin app " + part + juce::String (juce::Time::currentTimeMillis()));
    if (part != "card")
        testTheTake (folder);
    folder.deleteRecursively();
    if (part != "take")
        testTheSoundCard (folder);
    folder.deleteRecursively();
    std::printf ("%d failed\n", failures);
    return failures > 0 ? 1 : 0;
}
