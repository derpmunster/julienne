#include "SoundCard.h"

namespace julienne::tahdistin
{

namespace
{

// How long a side stays open when it isn't needed any more, because opening it again takes a moment.
constexpr juce::uint32 inputRests = 1500, outputRests = 5000;       // ms
constexpr int stuck = 1000, slowStart = 2000;                       // without a word from the device, and how much longer at first
constexpr float silent = 0.003f;                                    // -50 dB, because an input without a guitar still hums and hisses

constexpr const char* blocked = "Windows doesn't let programs use the microphone and other inputs. Allow it in Windows Settings, under Privacy, Microphone.";

/** Windows has a switch for desktop programs that turns every microphone and line input off. */
bool inputsAreBlocked()
{
   #if JUCE_WINDOWS
    const juce::String microphone = "\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";
    for (const juce::String& key : { "HKEY_LOCAL_MACHINE" + microphone, "HKEY_CURRENT_USER" + microphone, "HKEY_CURRENT_USER" + microphone + "\\NonPackaged" })
        if (juce::WindowsRegistry::getValue (key + "\\Value").equalsIgnoreCase ("Deny"))
            return true;
   #endif
    return false;
}

} // namespace

SoundCard::SoundCard (Player& p, std::unique_ptr<juce::AudioIODeviceType> t) : player (p), type (std::move (t))
{
    player.keepInputSilent();
    if (type != nullptr)
        type->addListener (this);
}

SoundCard::~SoundCard()
{
    onLost = nullptr;
    close();
    if (type != nullptr)
        type->removeListener (this);
}

//==============================================================================
juce::StringArray SoundCard::names (Side s)
{
    if (type == nullptr)
        return {};
    if (! scanned)
        type->scanForDevices();                     // from then on it notices by itself when something is plugged in
    scanned = true;
    juce::StringArray all = type->getDeviceNames (s == Side::input);
    if (const int usual = type->getDefaultDeviceIndex (s == Side::input); usual > 0 && usual < all.size())
        all.move (usual, 0);
    return all;
}

/** The name of the device to open, or nothing. */
juce::String SoundCard::wanted (Side s)
{
    const juce::StringArray there = names (s);
    const juce::String& name = s == Side::input ? chosen.input : chosen.output;
    if (name.isNotEmpty() && (there.contains (name) || s == Side::input))
        return there.contains (name) ? name : juce::String();
    return there[0];
}

/** The same one as last time if possible. */
juce::AudioIODevice* SoundCard::find (Side s, const juce::String& name)
{
    auto& last = known[(int) s];
    if (last == nullptr || last->getName() != name)
        last.reset (type->createDevice (s == Side::output ? name : juce::String(), s == Side::input ? name : juce::String()));
    return last.get();
}

int SoundCard::inputs()
{
    const juce::String name = wanted (Side::input);
    if (name.isEmpty())
        return 0;
    if (auto* const d = find (Side::input, name))
        return d->getInputChannelNames().size();
    return 0;
}

juce::String SoundCard::choose (const Choice& c)
{
    const bool another = side == Side::input ? c.input != chosen.input || c.channel != chosen.channel : c.output != chosen.output;
    chosen = c;
    if (device == nullptr || ! another || player.recording() == Player::Recording::on)
        return {};
    const bool watched = watching;
    const double at = player.isListening() ? player.position() : -1.0;
    close();
    if (watched)
        return watch (true);
    if (at < 0.0)
        return {};
    const juce::String problem = open (Side::output);
    if (problem.isEmpty())
        player.listen (at);
    return problem;
}

//==============================================================================
juce::String SoundCard::open (Side s)
{
    const juce::String name = wanted (s);
    if (name.isEmpty())
    {
        close();
        if (s == Side::output)
            return "Windows has no speakers or headphones to play through.";
        return chosen.input.isNotEmpty() ? chosen.input + " isn't connected. Connect it, or choose another input under Sound card."
                                         : juce::String ("Windows has no input to record from. Connect a sound card or a microphone.");
    }

    lastNeeded = juce::Time::getMillisecondCounter();
    loudest = 0.0f;
    firstGaps = -1;
    if (isOpen (s) && device->getName() == name && device->isPlaying() && (s == Side::output || channel == chosen.channel))
        return {};
    close();

    for (bool again = true; again;)
    {
        again = known[(int) s] != nullptr;          // its settings in Windows may be others since then
        if (auto* const d = find (s, name); d != nullptr && start (s, *d))
            return {};
        known[(int) s].reset();
    }
    if (s == Side::input && inputsAreBlocked())
        return blocked;
    return name + " can't be opened. Another program may be using it alone.";
}

bool SoundCard::start (Side s, juce::AudioIODevice& d)
{
    const int count = (s == Side::input ? d.getInputChannelNames() : d.getOutputChannelNames()).size();
    juce::BigInteger channels;
    if (s == Side::input && chosen.channel > 0 && chosen.channel <= count)
        channels.setBit (chosen.channel - 1);
    else
        channels.setRange (0, juce::jmin (2, count), true);

    device = &d;
    side = s;
    channel = chosen.channel;
    interrupted = false;
    // 0 = the sample rate and block size that it has in Windows
    if (d.open (s == Side::input ? channels : juce::BigInteger(), s == Side::output ? channels : juce::BigInteger(), 0.0, 0).isEmpty())
        d.start (this);
    if (d.isPlaying())
    {
        seenTurns = turns;
        lastTurned = juce::Time::getMillisecondCounter() + slowStart;
        startTimer (100);
        return true;
    }
    close();
    return false;
}

juce::String SoundCard::watch (bool on)
{
    const juce::String problem = on && player.recording() != Player::Recording::on ? open (Side::input) : juce::String();
    watching = on && problem.isEmpty();
    return problem;
}

juce::String SoundCard::whatIsMissing() const
{
    if (loudest > silent)
    {
        const bool gaps = firstGaps >= 0 && device != nullptr && device->getXRunCount() > firstGaps;
        return gaps ? "The computer was too busy for a moment. Short pieces of this take may be missing." : "";
    }
    if (inputsAreBlocked())
        return blocked;
    return "Nothing came in from " + (device != nullptr ? device->getName() : juce::String ("the input")) + ". Is the right one chosen under Sound card, and turned up?";
}

void SoundCard::close()
{
    if (device == nullptr)
        return;
    stopTimer();
    if (side == Side::output && player.position() >= 0.0)
    {
        player.stop();                              // it fades out, and that has to get through the buffers
        juce::Thread::sleep (50);
    }
    closing = true;
    device->stop();
    device->close();
    closing = false;
    device = nullptr;
    watching = false;
    player.rest();
}

//==============================================================================
void SoundCard::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    player.setSampleRate (d->getCurrentSampleRate());
}

/** We did that, or Windows gave the device another sample rate. Then it goes on by itself, but the recording can't. */
void SoundCard::audioDeviceStopped()
{
    if (! closing && player.recording() == Player::Recording::on)
    {
        player.endRecording();
        interrupted = true;
    }
}

void SoundCard::audioDeviceListChanged()
{
    if (device != nullptr && ! names (side).contains (device->getName()))
        lose();
    for (auto& d : known)
        if (d.get() != device)
            d.reset();                              // what has this name now may be another one
}

void SoundCard::lose()
{
    const bool recording = interrupted || player.recording() == Player::Recording::on;
    const juce::String name = device->getName();
    const Side was = side;
    interrupted = false;
    player.endRecording();
    close();
    known[(int) was].reset();
    scanned = false;                                // Windows may not have told yet that it is gone
    if (recording && onLost)
        onLost (name + (names (was).contains (name) ? " stopped, or its settings were changed in Windows." : " was disconnected.") + " The recording up to there is here.");
}

void SoundCard::timerCallback()
{
    if (device == nullptr)
        return stopTimer();
    const juce::uint32 now = juce::Time::getMillisecondCounter();
    if (const int t = turns; t != seenTurns)
    {
        seenTurns = t;
        lastTurned = now;
    }
    if (interrupted || ! device->isPlaying() || (int) (now - lastTurned) > stuck)
        return lose();
    if (side == Side::input && firstGaps < 0)
        firstGaps = device->getXRunCount();         // Windows counts the beginning as one
    if (side == Side::input ? watching || player.recording() == Player::Recording::on : player.isListening())
        lastNeeded = now;
    else if (now - lastNeeded > (side == Side::input ? inputRests : outputRests))
        close();
}

//==============================================================================
/** The audio thread. */
void SoundCard::audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int frames, const juce::AudioIODeviceCallbackContext&)
{
    const juce::ScopedNoDenormals quick;
    ++turns;
    const float* const left = ins > 0 ? in[0] : nullptr;
    const float* const right = ins > 1 && in[1] != nullptr ? in[1] : left;
    for (int done = 0; done < frames; done += blockFrames)
    {
        const int n = juce::jmin (blockFrames, frames - done);
        float peak = loudest;
        for (int i = 0; i < n; ++i)
        {
            block[2 * i] = left != nullptr ? left[done + i] : 0.0f;
            block[2 * i + 1] = right != nullptr ? right[done + i] : 0.0f;
            peak = juce::jmax (peak, std::abs (block[2 * i]), std::abs (block[2 * i + 1]));
        }
        loudest = peak;
        player.process (block, block, n, {});
        for (int c = 0; c < outs; ++c)
            if (float* const to = out[c])
                for (int i = 0; i < n; ++i)
                    to[done + i] = outs == 1 ? 0.5f * (block[2 * i] + block[2 * i + 1]) : c < 2 ? block[2 * i + c] : 0.0f;
    }
}

} // namespace julienne::tahdistin
