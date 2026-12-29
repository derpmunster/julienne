#include "WindowsSound.h"

#if JUCE_WINDOWS
 #define NOMINMAX
 #include <windows.h>
 #include <initguid.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <functiondiscoverykeys_devpkey.h>
 #include <wrl/client.h>
#endif

namespace julienne::tahdistin
{

#if JUCE_WINDOWS

using Microsoft::WRL::ComPtr;

namespace
{

/** It has the sample rate and the channels that are chosen in Windows, whatever is asked for. */
class Input final : public juce::AudioIODevice,
                    private juce::Thread
{
public:
    Input (const juce::String& name, ComPtr<IMMDevice> d) : juce::AudioIODevice (name, "Windows"), juce::Thread ("Input"), device (std::move (d)) { connect(); }
    ~Input() override { close(); }

    /** Otherwise it is one for JUCE. */
    bool isUsable() const noexcept { return client != nullptr; }

    juce::StringArray getInputChannelNames() override
    {
        juce::StringArray names;
        for (int i = 1; i <= channels; ++i)
            names.add ("Input " + juce::String (i));
        return names;
    }
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { rate }; }
    juce::Array<int> getAvailableBufferSizes() override { return { blockFrames }; }
    int getDefaultBufferSize() override { return blockFrames; }

    juce::String open (const juce::BigInteger& inputs, const juce::BigInteger&, double, int) override
    {
        close();
        const Format format = connect();
        if (format == nullptr || FAILED (client->Initialize (AUDCLNT_SHAREMODE_SHARED, 0, room, 0, format.get(), nullptr))
             || FAILED (client->GetService (IID_PPV_ARGS (&capture))))
        {
            close();
            return error = "Windows doesn't open it.";
        }
        active = inputs;
        active.setRange (channels, juce::jmax (1, active.getHighestBit() + 1 - channels), false);
        sound.assign ((size_t) (active.countNumberOfSetBits() * blockFrames), 0.0f);
        sides.clear();
        for (int i = 0; i < active.countNumberOfSetBits(); ++i)
            sides.push_back (sound.data() + i * blockFrames);
        return error = {};
    }

    void close() override
    {
        stop();
        capture = nullptr;
        client = nullptr;
    }

    void start (juce::AudioIODeviceCallback* c) override
    {
        if (capture == nullptr || callback != nullptr || c == nullptr)
            return;
        callback = c;
        callback->audioDeviceAboutToStart (this);
        gaps = 0;
        if (SUCCEEDED (client->Start()))
            startThread (Priority::high);
    }

    void stop() override
    {
        if (callback == nullptr)
            return;
        stopThread (2000);
        client->Stop();
        client->Reset();
        std::exchange (callback, nullptr)->audioDeviceStopped();
    }

    bool isOpen() override { return capture != nullptr; }
    bool isPlaying() override { return isThreadRunning(); }     // it ends when the device is gone, or gets other settings
    juce::String getLastError() override { return error; }
    int getCurrentBufferSizeSamples() override { return blockFrames; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveInputChannels() const override { return active; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    int getInputLatencyInSamples() override { return 0; }
    int getOutputLatencyInSamples() override { return 0; }
    int getXRunCount() const noexcept override { return gaps; }

private:
    struct Free { void operator() (void* p) const { CoTaskMemFree (p); } };
    using Format = std::unique_ptr<WAVEFORMATEX, Free>;

    /** A new connection, and what it brings in, or nothing. */
    Format connect()
    {
        WAVEFORMATEX* f = nullptr;
        client = nullptr;
        if (FAILED (device->Activate (__uuidof (IAudioClient), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast<void**> (client.GetAddressOf()))) || FAILED (client->GetMixFormat (&f)))
            f = nullptr;
        Format format (f);
        // As far as anybody knows it is always this one.
        if (f == nullptr || f->wBitsPerSample != 32 || f->nChannels < 1
             || (f->wFormatTag == WAVE_FORMAT_EXTENSIBLE ? reinterpret_cast<const WAVEFORMATEXTENSIBLE*> (f)->SubFormat.Data1 : f->wFormatTag) != WAVE_FORMAT_IEEE_FLOAT)
        {
            client = nullptr;
            return {};
        }
        rate = f->nSamplesPerSec;
        channels = f->nChannels;
        return format;
    }

    void run() override
    {
        UINT64 next = 0;
        while (! threadShouldExit())
        {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 at = 0;
            HRESULT r;
            while ((r = capture->GetBuffer (&data, &frames, &flags, &at, nullptr)) == S_OK)
            {
                // Windows has a mark for gaps, but that also comes without one, and not at every gap.
                gaps += at > next && next > 0;
                next = at + frames;
                pass (reinterpret_cast<const float*> (data), (int) frames, (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0);
                capture->ReleaseBuffer (frames);
            }
            if (FAILED (r))
                return;
            wait (5);
        }
    }

    void pass (const float* in, int frames, bool silent)
    {
        for (int n; frames > 0; frames -= n, in += n * channels)
        {
            n = juce::jmin (frames, blockFrames);
            float* to = sound.data();
            for (int c = 0; c < channels; ++c)
                if (active[c])
                {
                    for (int i = 0; i < n; ++i)
                        to[i] = silent ? 0.0f : in[i * channels + c];
                    to += blockFrames;
                }
            callback->audioDeviceIOCallbackWithContext (sides.data(), (int) sides.size(), nullptr, 0, n, {});
        }
    }

    static constexpr REFERENCE_TIME room = 10'000'000;          // 1 s
    static constexpr int blockFrames = 512;

    const ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    double rate = 0.0;
    int channels = 0;
    juce::BigInteger active;
    std::vector<float> sound;                                   // blockFrames of each active channel
    std::vector<const float*> sides;
    juce::AudioIODeviceCallback* callback = nullptr;
    std::atomic<int> gaps { 0 };
    juce::String error;
};

/** Nothing if there isn't one, or more than one. JUCE numbers those. */
ComPtr<IMMDevice> inputCalled (const juce::String& wanted)
{
    ComPtr<IMMDevice> found;
    ComPtr<IMMDeviceEnumerator> windows;
    ComPtr<IMMDeviceCollection> all;
    UINT count = 0;
    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS (&windows)))
         || FAILED (windows->EnumAudioEndpoints (eCapture, DEVICE_STATE_ACTIVE, &all)) || FAILED (all->GetCount (&count)))
        return {};
    for (UINT i = 0; i < count; ++i)
    {
        ComPtr<IMMDevice> d;
        ComPtr<IPropertyStore> about;
        PROPVARIANT name;
        PropVariantInit (&name);
        const bool isIt = SUCCEEDED (all->Item (i, &d)) && SUCCEEDED (d->OpenPropertyStore (STGM_READ, &about)) && SUCCEEDED (about->GetValue (PKEY_Device_FriendlyName, &name))
                           && name.vt == VT_LPWSTR && wanted == juce::String (name.pwszVal);
        PropVariantClear (&name);
        if (isIt && found != nullptr)
            return {};
        if (isIt)
            found = d;
    }
    return found;
}

class WindowsSound final : public juce::AudioIODeviceType,
                           private juce::AudioIODeviceType::Listener
{
public:
    WindowsSound() : juce::AudioIODeviceType ("Windows"), juces (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared)) { juces->addListener (this); }

    void scanForDevices() override { juces->scanForDevices(); }
    juce::StringArray getDeviceNames (bool wantInputs) const override { return juces->getDeviceNames (wantInputs); }
    int getDefaultDeviceIndex (bool forInput) const override { return juces->getDefaultDeviceIndex (forInput); }
    int getIndexOfDevice (juce::AudioIODevice* d, bool asInput) const override { return getDeviceNames (asInput).indexOf (d->getName()); }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
    {
        if (output.isEmpty())
            if (ComPtr<IMMDevice> d = inputCalled (input))
                if (auto ours = std::make_unique<Input> (input, d); ours->isUsable())
                    return ours.release();
        return juces->createDevice (output, input);
    }

private:
    void audioDeviceListChanged() override { callDeviceChangeListeners(); }

    const std::unique_ptr<juce::AudioIODeviceType> juces;
};

} // namespace

std::unique_ptr<juce::AudioIODeviceType> windowsSound() { return std::make_unique<WindowsSound>(); }

#else

std::unique_ptr<juce::AudioIODeviceType> windowsSound() { return {}; }

#endif

} // namespace julienne::tahdistin
