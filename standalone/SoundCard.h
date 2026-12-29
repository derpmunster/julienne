/*
  ==============================================================================
    Tahdistin - SoundCard.h

    What FL Studio's mixer is for the plugin: brings the guitar in and takes the
    sound out.

    Only one side is open at a time, the input to record and the output to
    listen, and soon after that neither. So nothing that comes in can get out
    through the speakers, each side keeps the sample rate that it has in Windows,
    and nothing runs while nothing is recorded or heard.
  ==============================================================================
*/
#pragma once

#include "../tahdistin/Player.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace julienne::tahdistin
{

class SoundCard final : private juce::AudioIODeviceCallback,
                        private juce::AudioIODeviceType::Listener,
                        private juce::Timer
{
public:
    /** type: where the devices come from. The tests bring their own. */
    SoundCard (Player&, std::unique_ptr<juce::AudioIODeviceType> type);
    ~SoundCard() override;

    enum class Side { input, output };

    /** What to use. Without a name it is whatever Windows uses at that moment. */
    struct Choice
    {
        juce::String input, output;
        int channel = 0;                            // of the input: 0 = the first two, otherwise only this one, counted from 1
        bool operator== (const Choice&) const = default;
    };
    /** What is open goes on with it. Returns why it can't, or nothing. */
    juce::String choose (const Choice&);
    const Choice& choice() const noexcept { return chosen; }

    /** The names of all that are connected; the first one is Windows' own choice. */
    juce::StringArray names (Side);
    /** How many inputs the chosen device has, 0 if it isn't there. */
    int inputs();

    /** Has to be called before the player records or listens. Returns why it can't, or nothing.
        An input that isn't connected is not replaced by another one: nobody wants to play a whole take into the wrong
        microphone. Listening goes on through whatever there is. */
    juce::String open (Side);
    bool isOpen (Side s) const noexcept { return device != nullptr && side == s; }
    /** Keeps the input open to show how loud it is, until it is turned off again. */
    juce::String watch (bool);
    /** After a recording: what to say if it is silent or has gaps, or nothing. */
    juce::String whatIsMissing() const;
    void close();

    /** The device is gone, or Windows changed it, in the middle of a recording. It has ended by now. */
    std::function<void (const juce::String& why)> onLost;

private:
    void audioDeviceIOCallbackWithContext (const float* const* in, int ins, float* const* out, int outs, int frames, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceListChanged() override;
    void timerCallback() override;
    void lose();
    juce::String wanted (Side);
    juce::AudioIODevice* find (Side, const juce::String& name);
    bool start (Side, juce::AudioIODevice&);

    static constexpr int blockFrames = 512;

    Player& player;
    std::unique_ptr<juce::AudioIODeviceType> type;
    bool scanned = false;
    Choice chosen;

    std::unique_ptr<juce::AudioIODevice> known[2];  // the last one of each side: finding out what it can do takes Windows a while
    juce::AudioIODevice* device = nullptr;          // the open one
    Side side = Side::input;
    int channel = 0;                                // it was opened with
    bool watching = false;
    std::atomic<bool> closing { false }, interrupted { false };
    juce::uint32 lastNeeded = 0, lastTurned = 0;    // ms
    int seenTurns = 0, firstGaps = -1;

    float block[2 * blockFrames] {};
    std::atomic<float> loudest { 0.0f };            // that came in since open()
    std::atomic<int> turns { 0 };                   // of the audio thread
};

} // namespace julienne::tahdistin
