/*
  ==============================================================================
    Tahdistin - CardTests.cpp

    The app with a sound card that is really there, and whose output comes back
    in through its input: a virtual cable does that. So a known guitar can be
    recorded, and what is heard can be written down.

        tahdistin_card_tests            lists the sound cards
        tahdistin_card_tests CABLE      uses those with that in their names

    It gives them other sample rates in Windows, and turns them off and on. So
    it is for a computer on which nobody works.
  ==============================================================================
*/
#include "../../standalone/Host.h"
#include "../../standalone/WindowsSound.h"

#include "../Check.h"
#include "../guitar/MadeUp.h"

#include <chrono>
#include <thread>

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <initguid.h>
 #include <mmdeviceapi.h>
 #include <functiondiscoverykeys_devpkey.h>
 #include <wrl/client.h>
#endif

using namespace julienne;
using namespace julienne::tests;
using namespace julienne::tahdistin;
using Side = SoundCard::Side;

namespace
{

double now() { return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count(); }
void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

template <typename Condition>
bool until (Condition done, double seconds = 20.0)
{
    for (const double end = now() + seconds; now() < end; pump (5))
        if (done())
            return true;
    return done();
}

std::unique_ptr<juce::AudioIODeviceType> othersSound (juce::WASAPIDeviceMode mode = juce::WASAPIDeviceMode::shared)
{
    return std::unique_ptr<juce::AudioIODeviceType> (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (mode));
}

//==============================================================================
#if JUCE_WINDOWS
/** What Windows' own sound settings use. There is no official way for programs, but this one has worked since Windows 7. */
struct __declspec (uuid ("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown
{
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat (PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat (PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat (PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat (PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod (PCWSTR, INT, INT64*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod (PCWSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode (PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode (PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue (PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue (PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint (PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility (PCWSTR, INT) = 0;
};

/** what: gets that and the id of the device. */
template <typename Change>
bool change (const juce::String& name, bool input, Change what)
{
    using Microsoft::WRL::ComPtr;
    constexpr CLSID policyClass { 0x870af99c, 0x171d, 0x4f9e, { 0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9 } };
    ComPtr<IMMDeviceEnumerator> all;
    ComPtr<IMMDeviceCollection> some;
    ComPtr<IPolicyConfig> policy;
    UINT count = 0;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS (&all)))
         || FAILED (CoCreateInstance (policyClass, nullptr, CLSCTX_ALL, IID_PPV_ARGS (&policy)))
         || FAILED (all->EnumAudioEndpoints (input ? eCapture : eRender, DEVICE_STATE_ACTIVE | DEVICE_STATE_DISABLED, &some)) || FAILED (some->GetCount (&count)))
        return false;
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> device;
        ComPtr<IPropertyStore> about;
        PROPVARIANT called;
        PropVariantInit (&called);
        LPWSTR id = nullptr;
        if (SUCCEEDED (some->Item (i, &device)) && SUCCEEDED (device->OpenPropertyStore (STGM_READ, &about)) && SUCCEEDED (about->GetValue (PKEY_Device_FriendlyName, &called))
             && juce::String (called.pwszVal) == name && SUCCEEDED (device->GetId (&id)))
            return SUCCEEDED (what (*policy.Get(), id));
    }
    return false;
}

bool setRate (const juce::String& name, bool input, int hz)
{
    return change (name, input, [hz] (IPolicyConfig& policy, PCWSTR id)
    {
        WAVEFORMATEX *format = nullptr, *mix = nullptr;
        HRESULT r = policy.GetDeviceFormat (id, 0, &format);
        if (SUCCEEDED (r))
            r = policy.GetMixFormat (id, &mix);
        if (FAILED (r))
            return r;
        for (WAVEFORMATEX* f : { format, mix })
        {
            f->nSamplesPerSec = (DWORD) hz;
            f->nAvgBytesPerSec = f->nBlockAlign * (DWORD) hz;
        }
        return policy.SetDeviceFormat (id, format, mix);
    });
}

/** For a program this is the same as pulling it out or plugging it in. */
bool setThere (const juce::String& name, bool input, bool there)
{
    return change (name, input, [there] (IPolicyConfig& policy, PCWSTR id) { return policy.SetEndpointVisibility (id, there ? 1 : 0); });
}

/** The one that programs use if nothing else is chosen. */
bool setUsual (const juce::String& name, bool input)
{
    return change (name, input, [] (IPolicyConfig& policy, PCWSTR id) { return policy.SetDefaultEndpoint (id, eMultimedia); });
}
#else
bool setRate (const juce::String&, bool, int) { return false; }
bool setThere (const juce::String&, bool, bool) { return false; }
bool setUsual (const juce::String&, bool) { return false; }
#endif

//==============================================================================
std::vector<float> guitarAt (double rate)
{
    const auto all = patterns (false);
    const auto made = makeUp (*std::find_if (all.begin(), all.end(), [] (const Pattern& p) { return p.beatsInBar == 4; }), 110.0, 7u);
    std::vector<float> sound ((size_t) (made.audio.frames / made.audio.sampleRate * rate) - 1);
    for (size_t i = 0; i < sound.size(); ++i)
    {
        const double at = (double) i * made.audio.sampleRate / rate;
        const int whole = (int) at;
        const float part = (float) (at - whole);
        sound[i] = 0.6f * ((1.0f - part) * made.audio.at (0, whole) + part * made.audio.at (0, whole + 1));
    }
    return sound;
}

/** At the other end of the cable is a guitar, or somebody who writes down what arrives. */
class OtherEnd final : private juce::AudioIODeviceCallback
{
public:
    OtherEnd (juce::AudioIODeviceType& type, const juce::String& name, bool isGuitar) : guitar (isGuitar)
    {
        type.scanForDevices();
        device.reset (type.createDevice (guitar ? name : juce::String(), guitar ? juce::String() : name));
        juce::BigInteger both;
        both.setRange (0, 2, true);
        problem = device == nullptr ? juce::String ("There is no " + name) : device->open (guitar ? juce::BigInteger() : both, guitar ? both : juce::BigInteger(), 0.0, 0);
    }
    ~OtherEnd() override { stop(); }

    double rate() { return device != nullptr ? device->getCurrentSampleRate() : 0.0; }
    int gaps() { return device != nullptr ? device->getXRunCount() : 0; }
    void start()
    {
        frames = 0;
        if (device != nullptr && problem.isEmpty())
            device->start (this);
        pump (300);
    }
    void stop()
    {
        if (device == nullptr)
            return;
        device->stop();
        device->close();
    }

    juce::String problem;
    std::vector<float> sound[2];                                // the guitar goes round and round; the other one fills it once
    std::atomic<int> frames { 0 }, sleeps { 0 };                // ms, before the next block

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int n, const juce::AudioIODeviceCallbackContext&) override
    {
        if (const int ms = sleeps.exchange (0); ms > 0)
            juce::Thread::sleep (ms);
        const int at = frames;
        for (int c = 0; c < (guitar ? outs : ins); ++c)
        {
            const size_t length = c < 2 ? sound[c].size() : 0;
            for (int i = 0; i < n; ++i)
                if (guitar && out[c] != nullptr)
                    out[c][i] = length > 0 ? sound[c][(size_t) (at + i) % length] : 0.0f;
                else if (! guitar && in[c] != nullptr && (size_t) (at + i) < length)
                    sound[c][(size_t) (at + i)] = in[c][i];
        }
        frames = at + n;
    }
    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped() override {}

    const bool guitar;
    std::unique_ptr<juce::AudioIODevice> device;
};

/** What a guitar plays: on the left side only, or on both, later on the right one. */
std::unique_ptr<OtherEnd> plugIn (juce::AudioIODeviceType& type, const juce::String& out, bool bothSides)
{
    auto guitar = std::make_unique<OtherEnd> (type, out, true);
    const std::vector<float> played = guitarAt (guitar->rate());
    guitar->sound[0] = played;
    guitar->sound[1] = bothSides ? std::vector<float> (played.begin() + 5000, played.end()) : std::vector<float> (played.size(), 0.0f);
    guitar->start();
    return guitar;
}

/** Somebody else who hears what comes in, for so many seconds. */
std::unique_ptr<OtherEnd> listenTo (juce::AudioIODeviceType& type, const juce::String& in, double seconds)
{
    auto ear = std::make_unique<OtherEnd> (type, in, false);
    for (auto& s : ear->sound)
        s.assign ((size_t) (seconds * ear->rate()), 0.0f);
    ear->start();
    return ear;
}

std::vector<float> channelOf (const AudioData& a, int channel)
{
    std::vector<float> x ((size_t) a.frames);
    for (int i = 0; i < a.frames; ++i)
        x[(size_t) i] = a.at (channel, i);
    return x;
}

//==============================================================================
double inDb (double x) { return 10.0 * std::log10 (x + 1.0e-20); }

/** Where one sound is in another one, and how different they are there, in dB against its loudness. */
struct Match
{
    int at = -1;
    double different = 0.0;
};

/** The loudest piece of it decides where that is. Of two places that are alike it is the last one. */
Match find (const std::vector<float>& part, const std::vector<float>& whole)
{
    constexpr int piece = 512;
    const int length = (int) part.size();
    Match m;
    int loudest = 0;
    double most = 0.0, best = 0.0;
    for (int at = length / 4; at < length * 3 / 4 - piece; at += piece)
    {
        double sum = 0.0;
        for (int i = at; i < at + piece; ++i)
            sum += juce::square ((double) part[(size_t) i]);
        if (sum > most)
            most = sum, loudest = at;
    }
    for (int at = (int) whole.size() - length; at >= 0; --at)
    {
        const float *a = part.data() + loudest, *b = whole.data() + at + loudest;
        float both = 0.0f, own = 0.0f;
        for (int i = 0; i < piece; ++i)
        {
            both += a[i] * b[i];
            own += b[i] * b[i];
        }
        if (const double like = both > 0.0f ? (double) both * both / own : 0.0; like > best)
            best = like, m.at = at;
    }
    double own = 0.0, left = 0.0;
    for (int i = 0; m.at >= 0 && i < length; ++i)
    {
        own += juce::square ((double) part[(size_t) i]);
        left += juce::square ((double) part[(size_t) i] - whole[(size_t) (m.at + i)]);
    }
    m.different = inDb (left / own);
    return m;
}

/** How a sound got through the cable. Now and then it leaves something out or says something twice, to keep its two ends
    together. */
struct Way
{
    int jumps = 0, unclear = 0;
    juce::String text;
};

/** Compares backwards from the end, 50 ms at a time. */
Way way (const std::vector<float>& take, const std::vector<float>& whole)
{
    constexpr int block = 2400, reach = 9600;
    const int length = (int) take.size() / block * block, last = length - 8 * block;
    Way w;
    const Match m = last > 0 ? find ({ take.begin() + last, take.begin() + length }, whole) : Match {};
    if (m.at < 0)
        return { 0, 1000, "not found" };
    const auto apart = [&] (int from, int offset)
    {
        if (from + offset < 0 || from + block + offset > (int) whole.size())
            return 1.0;
        double both = 0.0, own = 0.0, there = 0.0;
        for (int i = from; i < from + block; ++i)
        {
            const float a = take[(size_t) i], b = whole[(size_t) (i + offset)];
            both += (double) a * b, own += (double) a * a, there += (double) b * b;
        }
        return own < 3.0e-7 * block ? 0.0 : both > 0.0 ? 1.0 - both * both / (own * there) : 1.0;      // what is that quiet is mostly rounded
    };
    int offset = m.at - last;
    for (int from = last - block; from >= 0; from -= block)
    {
        if (apart (from, offset) < 0.001)
            continue;
        int best = offset;
        double least = 1.0;
        for (int o = offset - reach; o <= offset + reach; ++o)
            if (const double a = apart (from, o); a < least)
                least = a, best = o;
        if (least < 0.001)
        {
            w.text << ", " << std::abs (best - offset) << (best > offset ? " frames twice" : " frames missing") << " at " << juce::String (from / 48000.0, 2) << " s";
            offset = best;
            ++w.jumps;
        }
        else
            ++w.unclear;
    }
    if (w.jumps + w.unclear == 0)
        w.text = ", in one piece";
    else
        w.text << ", " << 50 * w.unclear << " ms are something else";
    return w;
}

/** A take against the guitar. What the cable gives in the first moments, after nobody has listened to it for a while, is
    its own. */
void checkPlayed (std::vector<float> take, const std::vector<float>& played, const char* what)
{
    take.erase (take.begin(), take.begin() + juce::jmin (4800, (int) take.size()));
    std::vector<float> twice (played);
    twice.insert (twice.end(), played.begin(), played.end());
    const Way w = way (take, twice);
    check (w.jumps + w.unclear < 6, "%s%s", what, w.text.toRawUTF8());
}

/** Against what somebody else heard at the same input, except for the last frames. Returns where it begins there. */
int checkExact (const AudioData& take, const OtherEnd& ear, const char* what, int side = -1, int except = 0)
{
    int at = -1;
    for (int c = 0; c < take.channels; ++c)
    {
        std::vector<float> x = channelOf (take, c);
        x.resize ((size_t) juce::jmax (0, take.frames - except));
        const Match m = find (x, ear.sound[side < 0 ? c : side]);
        check (m.at >= 0 && m.different < -100.0, "%s: %.0f dB different", what, m.different);
        at = m.at;
    }
    return at;
}

//==============================================================================
struct Run
{
    Run (const juce::File& folder, SoundCard::Choice c) : host (windowsSound(), folder), window (host.session, host.tools())
    {
        host.onChange = [this] { window.refresh(); };
        host.start();
        host.card.choose (c);
    }

    tahdistin::Session& session() { return host.session; }
    juce::String problem() { return host.session.problem(); }
    double press (int key)
    {
        const double at = now();
        window.key (juce::KeyPress (key));
        return 1000.0 * (now() - at);
    }
    bool settle() { return until ([this] { return ! session().isWorking() && ! session().isRecording(); }) && (pump (50), true); }
    /** Whether it did. */
    bool record (double seconds)
    {
        press ('r');
        const bool all = until ([&] { return session().recordedSeconds() >= seconds || ! session().isRecording(); }, seconds + 5.0) && session().isRecording();
        press (juce::KeyPress::spaceKey);
        return settle() && all;
    }

    Host host;
    tahdistin::Window window;
};

void list()
{
    const auto type = othersSound();
    if (type == nullptr)
        return;
    type->scanForDevices();
    for (const bool input : { true, false })
        for (const juce::String& name : type->getDeviceNames (input))
        {
            const std::unique_ptr<juce::AudioIODevice> d (type->createDevice (input ? juce::String() : name, input ? name : juce::String()));
            juce::BigInteger both;
            both.setRange (0, 2, true);
            const juce::String problem = d == nullptr ? juce::String ("none") : d->open (input ? both : juce::BigInteger(), input ? juce::BigInteger() : both, 0.0, 0);
            std::printf ("  %s %s: %d channels, %.0f Hz, blocks of %d%s%s\n", input ? "in " : "out", name.toRawUTF8(), d == nullptr ? 0 : (input ? d->getInputChannelNames() : d->getOutputChannelNames()).size(),
                         d == nullptr ? 0.0 : d->getCurrentSampleRate(), d == nullptr ? 0 : d->getCurrentBufferSizeSamples(), problem.isEmpty() ? "" : ", ", problem.toRawUTF8());
        }
}

//==============================================================================
struct Cable
{
    juce::AudioIODeviceType& type;
    juce::String in, out;                                       // what goes out there comes in here
    juce::File folder;
};

double secondsOf (const AudioData& a) { return a.frames / a.sampleRate; }

void testRecording (const Cable& cable)
{
    std::puts ("Recording");
    Run app (cable.folder.getChildFile ("recording"), { cable.in, cable.out, 0 });
    const auto guitar = plugIn (cable.type, cable.out, false);
    check (guitar->problem.isEmpty() && guitar->rate() > 0.0, "a guitar is plugged in, at %.0f Hz %s", guitar->rate(), guitar->problem.toRawUTF8());
    const double pressed = now(), took = app.press ('r');
    check (app.session().isRecording(), "R records, after %.0f ms %s", took, app.problem().toRawUTF8());
    until ([&] { return app.session().recordedSeconds() > 0.0; }, 5.0);
    std::printf ("  the first sound is there %.0f ms after R\n", 1000.0 * (now() - pressed));
    until ([&] { return app.session().recordedSeconds() > 8.0 || ! app.session().isRecording(); });
    check (app.session().isRecording() && app.session().player.inputLevel() > 0.0f, "for 8 seconds, with a level to see");
    app.press (juce::KeyPress::spaceKey);
    const bool settled = app.settle();
    check (settled && app.session().source() != nullptr && app.problem().isEmpty(), "and the take is there %s", app.problem().toRawUTF8());
    if (app.session().source() == nullptr)
        return;
    {
        const AudioData& take = *app.session().source()->audio;
        check (take.channels == 1 && secondsOf (take) >= 8.0, "a mono take of %.2f s at %.0f Hz", secondsOf (take), take.sampleRate);
        if (take.sampleRate == guitar->rate())
            checkPlayed (channelOf (take, 0), guitar->sound[0], "what was played");
        check (! app.session().isDetected(), "left as it came in");
        app.session().detect();
        app.settle();
        const auto o = app.session().outcome();
        check (o != nullptr && std::abs (o->correction.bpm - 110.0) < 2.0, "its tempo is found: %.1f", o != nullptr ? o->correction.bpm : 0.0);
    }
    const bool closed = until ([&] { return ! app.host.card.isOpen (Side::input); }, 3.0);
    check (closed, "soon the input is closed");

    std::puts ("What somebody else hears at the same input");
    const auto record = [&] (int channel, double seconds, auto meanwhile)
    {
        app.host.card.choose ({ cable.in, cable.out, channel });
        const auto ear = listenTo (cable.type, cable.in, seconds + 10.0);
        const int from = ear->frames;
        app.press ('r');
        pump (500);
        meanwhile();
        const bool all = until ([&] { return app.session().recordedSeconds() >= seconds || ! app.session().isRecording(); }, seconds + 10.0) && app.session().isRecording();
        const int to = ear->frames;
        app.press (juce::KeyPress::spaceKey);
        app.settle();
        const AudioData& take = *app.session().source()->audio;
        check (all && take.channels == 1, "a take of %.2f s %s", secondsOf (take), app.problem().toRawUTF8());
        const int at = checkExact (take, *ear, "the same", 0);
        std::printf ("  it begins %.0f ms after R, and ends %.0f ms before the space bar\n", 1000.0 * (at - from) / ear->rate(), 1000.0 * (to - at - take.frames) / ear->rate());
        checkPlayed (channelOf (take, 0), guitar->sound[0], "as it was played");
        check (app.problem().isEmpty(), "nothing is missing %s", app.problem().toRawUTF8());
    };
    record (0, 3.0, [] {});
    std::puts ("  from one of two inputs");
    record (1, 3.0, [] {});
    std::puts ("  while the window hangs for 3 s");
    record (0, 5.0, [] { juce::Thread::sleep (3000); });
    std::puts ("  while the computer is busy");
    {
        std::atomic<bool> busy { true };
        std::vector<std::thread> others;
        record (0, 5.0, [&]
        {
            for (unsigned i = 0; i < 2 * juce::jmax (1u, std::thread::hardware_concurrency()); ++i)
                others.emplace_back ([&busy] { for (volatile double x = 2.0; busy;) x = std::sqrt (x + 1.0); });
        });
        busy = false;
        for (auto& t : others)
            t.join();
    }

    std::puts ("  while it gets no time itself");
    {
        const auto ours = tahdistin::windowsSound();
        ours->scanForDevices();
        for (const int ms : { 800, 1000, 1200, 2500 })
        {
            const auto ear = listenTo (cable.type, cable.in, 6.0), slow = listenTo (*ours, cable.in, 6.0);
            const int from = slow->frames;
            slow->sleeps = ms;
            pump (ms + 500);
            slow->stop();
            pump (100);
            const int frames = slow->frames - from;
            const Way w = way ({ slow->sound[0].begin() + from, slow->sound[0].begin() + from + frames }, { ear->sound[0].begin(), ear->sound[0].begin() + ear->frames });
            const bool whole = w.jumps + w.unclear == 0;
            check (whole == (slow->gaps() == 0) && (whole || ms > 900), "for %.1f s: %.2f s are there%s, and it counts %d gaps", 0.001 * ms, frames / slow->rate(), w.text.toRawUTF8(), slow->gaps());
        }
    }

    std::puts ("Without a sound");
    app.host.card.choose ({ cable.in, cable.out, 2 });
    app.record (2.0);
    check (app.problem().contains ("Nothing came in"), "the other input: %s", app.problem().toRawUTF8());
    app.host.card.choose ({ cable.in, cable.out, 0 });
    guitar->stop();
    pump (500);
    const auto ear = listenTo (cable.type, cable.in, 1.0);      // so that the cable has got rid of what it still had
    pump (1000);
    app.record (2.0);
    check (app.problem().contains ("Nothing came in"), "without a guitar: %s", app.problem().toRawUTF8());
}

void testListening (const Cable& cable)
{
    std::puts ("Listening");
    Run app (cable.folder.getChildFile ("listening"), { cable.in, cable.out, 0 });
    {
        const auto guitar = plugIn (cable.type, cable.out, false);
        app.record (8.0);
    }
    if (app.session().source() == nullptr)
        return check (false, "there is something to listen to %s", app.problem().toRawUTF8());
    {
        const auto ear = listenTo (cable.type, cable.in, 12.0);
        int from = ear->frames;
        const double took = app.press (juce::KeyPress::spaceKey);
        check (app.session().player.isListening(), "the space bar plays, after %.0f ms %s", took, app.problem().toRawUTF8());
        const bool played = until ([&] { return app.session().player.position() > 5.0; }, 10.0);
        check (played, "for 5 seconds");
        app.press (juce::KeyPress::spaceKey);
        pump (500);
        ear->stop();
        const std::vector<float>& left = ear->sound[0];
        int to = juce::jmin ((int) left.size(), ear->frames.load());
        float apart = 0.0f;
        for (int i = from + (int) (0.25 * ear->rate()); i < to; ++i)        // before that the cable may still have some guitar
            apart = juce::jmax (apart, std::abs (left[(size_t) i] - ear->sound[1][(size_t) i]));
        while (from < to && std::abs (left[(size_t) from]) < 1.0e-3f)
            ++from;
        while (to > from && std::abs (left[(size_t) to - 1]) < 1.0e-3f)
            --to;
        check (to - from > (int) (4.0 * ear->rate()) && apart < 1.0e-3f, "%.2f s are heard, on both sides (%.0f dB apart)", (to - from) / ear->rate(), 2.0 * inDb (apart));
        if (const AudioData* const should = app.session().heard(); should != nullptr && should->sampleRate == ear->rate() && to - from > 48000)
            checkPlayed ({ left.begin() + from + 4800, left.begin() + to - 4800 }, channelOf (*should, 0), "what the window shows");
    }
    const bool closed = until ([&] { return ! app.host.card.isOpen (Side::output); }, 8.0);
    check (closed, "later the output is closed");

    std::puts ("Another program has it for itself");
    const auto alone = othersSound (juce::WASAPIDeviceMode::exclusive);
    {
        OtherEnd other (*alone, cable.in, false);
        check (other.problem.isEmpty(), "the input %s", other.problem.toRawUTF8());
        other.start();
        const double refused = app.press ('r');
        check (! app.session().isRecording() && app.problem().contains ("can't be opened"), "R says after %.0f ms: %s", refused, app.problem().toRawUTF8());
    }
    {
        OtherEnd other (*alone, cable.out, true);
        check (other.problem.isEmpty(), "the output %s", other.problem.toRawUTF8());
        other.start();
        const double refused = app.press (juce::KeyPress::spaceKey);
        check (! app.session().player.isListening() && app.problem().contains ("can't be opened"), "the space bar says after %.0f ms: %s", refused, app.problem().toRawUTF8());
    }
    pump (200);                                         // as fast as a finger, not as fast as a key that is held down
    app.press (juce::KeyPress::spaceKey);
    const bool plays = until ([&] { return app.session().player.position() > 0.5; }, 5.0);
    check (plays, "after that it plays again %s", app.problem().toRawUTF8());
}

void testRates (const Cable& cable)
{
    std::puts ("Sample rates");
    for (const int hz : { 44100, 96000, 192000, 48000 })
    {
        const bool set = setRate (cable.in, true, hz) && setRate (cable.out, false, hz);
        check (set, "Windows is set to %d Hz", hz);
        Run app (cable.folder.getChildFile (juce::String (hz)), { cable.in, cable.out, 0 });
        const auto guitar = plugIn (cable.type, cable.out, true);
        const auto ear = listenTo (cable.type, cable.in, 6.0);
        const bool recorded = app.record (3.0);
        check (recorded && app.session().source() != nullptr && app.problem().isEmpty(), "recorded %s", app.problem().toRawUTF8());
        if (app.session().source() == nullptr)
            continue;
        const AudioData& take = *app.session().source()->audio;
        check (take.sampleRate == (double) hz && take.channels == 2, "%d channels at %.0f Hz", take.channels, take.sampleRate);
        checkExact (take, *ear, "what somebody else hears");
        app.press (juce::KeyPress::spaceKey);
        const bool plays = until ([&] { return app.session().player.position() > 0.5; }, 5.0);
        check (plays, "and it plays %s", app.problem().toRawUTF8());
    }

    std::puts ("Another one in the middle of a take");
    Run app (cable.folder.getChildFile ("changed"), { cable.in, cable.out, 0 });
    auto guitar = plugIn (cable.type, cable.out, true);
    auto ear = listenTo (cable.type, cable.in, 10.0);
    app.press ('r');
    until ([&] { return app.session().recordedSeconds() > 3.0; });
    double changed = now();
    setRate (cable.in, true, 44100);
    const bool ended = until ([&] { return ! app.session().isRecording(); }, 5.0);
    const double took = 1000.0 * (now() - changed);
    if (! ended)
        app.press (juce::KeyPress::spaceKey);
    app.settle();
    check (ended && app.problem().contains ("changed in Windows"), "the recording ends after %.0f ms: %s", took, app.problem().toRawUTF8());
    if (app.session().source() == nullptr)
        return check (false, "the take up to there is kept");
    {
        const AudioData& take = *app.session().source()->audio;
        check (take.sampleRate == 48000.0 && secondsOf (take) > 2.8, "%.2f s are kept, at %.0f Hz", secondsOf (take), take.sampleRate);
        checkExact (take, *ear, "what somebody else heard", -1, 2400);
    }
    ear.reset();
    pump (1000);
    const bool again = app.record (4.0);
    check (again && app.session().source()->audio->sampleRate == 44100.0 && app.problem().isEmpty(), "R records at the new one %s", app.problem().toRawUTF8());
    guitar.reset();
    app.press (juce::KeyPress::spaceKey);
    until ([&] { return app.session().player.position() > 1.0; }, 5.0);
    changed = now();
    setRate (cable.out, false, 44100);
    const bool goesOn = until ([&] { return app.session().player.position() > 2.0; }, 5.0);
    check (goesOn, "listening goes on when the output gets another one, a second later after %.0f ms %s", 1000.0 * (now() - changed), app.problem().toRawUTF8());
    setRate (cable.in, true, 48000);
    setRate (cable.out, false, 48000);
}

void testPlugs (const Cable& cable)
{
    std::puts ("Pulled out in the middle of a take");
    Run app (cable.folder.getChildFile ("pulled"), { cable.in, cable.out, 0 });
    auto guitar = plugIn (cable.type, cable.out, true);
    auto ear = listenTo (cable.type, cable.in, 10.0);
    app.press ('r');
    until ([&] { return app.session().recordedSeconds() > 3.0; });
    double pulled = now();
    check (app.session().isRecording() && setThere (cable.in, true, false), "it records, and the input is gone %s", app.problem().toRawUTF8());
    const bool ended = until ([&] { return ! app.session().isRecording(); }, 5.0);
    double took = 1000.0 * (now() - pulled);
    if (! ended)
        app.press (juce::KeyPress::spaceKey);
    app.settle();
    check (ended && app.problem().contains ("was disconnected"), "the recording ends after %.0f ms: %s", took, app.problem().toRawUTF8());
    if (app.session().source() == nullptr)
        return check (false, "the take up to there is kept");
    check (secondsOf (*app.session().source()->audio) > 2.8, "%.2f s are kept", secondsOf (*app.session().source()->audio));
    checkExact (*app.session().source()->audio, *ear, "what somebody else heard", -1, 2400);
    ear.reset();
    guitar.reset();
    app.press ('r');
    check (! app.session().isRecording() && app.problem().contains ("isn't connected"), "R says: %s", app.problem().toRawUTF8());
    double plugged = now();
    const bool there = setThere (cable.in, true, true) && until ([&] { return app.host.card.names (Side::input).contains (cable.in); }, 10.0);
    check (there, "plugged in again, it is noticed after %.0f ms", 1000.0 * (now() - plugged));
    app.press ('r');
    const bool again = until ([&] { return app.session().recordedSeconds() > 1.0; }, 5.0);
    app.press (juce::KeyPress::spaceKey);
    app.settle();
    std::printf ("  (%s)\n", app.problem().toRawUTF8());         // there is no guitar now
    check (again, "R records again");
    app.session().undo();
    app.settle();

    std::puts ("Pulled out while listening");
    app.press (juce::KeyPress::spaceKey);
    until ([&] { return app.session().player.position() > 1.0; }, 5.0);
    pulled = now();
    check (app.session().player.isListening() && setThere (cable.out, false, false), "it plays, and the output is gone %s", app.problem().toRawUTF8());
    const bool silent = until ([&] { return ! app.session().player.isListening() && ! app.host.card.isOpen (Side::output); }, 5.0);
    took = 1000.0 * (now() - pulled);
    check (silent, "it stops after %.0f ms %s", took, app.problem().toRawUTF8());
    std::printf ("  now there is: %s\n", app.host.card.names (Side::output).joinIntoString (", ").toRawUTF8());
    app.press (juce::KeyPress::spaceKey);
    pump (1000);
    check (app.session().player.isListening() == ! app.host.card.names (Side::output).isEmpty(), "the space bar plays through what is there, or says why not: %s", app.problem().toRawUTF8());
    app.press (juce::KeyPress::spaceKey);
    plugged = now();
    const bool back = setThere (cable.out, false, true) && until ([&] { return app.host.card.names (Side::output).contains (cable.out); }, 10.0);
    check (back, "plugged in again, it is noticed after %.0f ms", 1000.0 * (now() - plugged));

    std::puts ("The one that Windows uses");
    app.host.card.choose ({});
    for (const juce::String& name : app.host.card.names (Side::output))
    {
        const double chosen = now();
        const bool usual = setUsual (name, false) && until ([&] { return app.host.card.names (Side::output)[0] == name; }, 5.0);
        check (usual, "%s, after %.0f ms", name.toRawUTF8(), 1000.0 * (now() - chosen));
        app.press (juce::KeyPress::spaceKey);
        pump (300);
        check (app.session().player.isListening(), "it plays %s", app.problem().toRawUTF8());
        app.press (juce::KeyPress::spaceKey);
    }
}

} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceInit;
    std::setvbuf (stdout, nullptr, _IONBF, 0);
    std::puts ("The sound cards");
    list();
    const auto type = othersSound();
    if (argc < 2 || type == nullptr)
        return 0;

    type->scanForDevices();
    Cable cable { *type, {}, {}, juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("tahdistin card " + juce::String (juce::Time::currentTimeMillis())) };
    for (const bool input : { true, false })
        for (const juce::String& name : type->getDeviceNames (input))
            if (juce::String& found = input ? cable.in : cable.out; found.isEmpty() && name.contains (argv[1]))
                found = name;
    check (cable.in.isNotEmpty() && cable.out.isNotEmpty(), "\"%s\" comes out of \"%s\"", cable.out.toRawUTF8(), cable.in.toRawUTF8());
    if (failures == 0)
    {
        testRecording (cable);
        testListening (cable);
        testRates (cable);
        testPlugs (cable);
    }
    cable.folder.deleteRecursively();
    std::printf ("%d failed\n", failures);
    return failures > 0 ? 1 : 0;
}
