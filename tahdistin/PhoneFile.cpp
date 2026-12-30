#include "PhoneFile.h"

#include <cstring>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
#endif

namespace julienne::tahdistin
{

#if JUCE_WINDOWS

namespace
{

template <typename T> struct Com
{
    T* p = nullptr;
    Com() = default;
    ~Com() { if (p != nullptr) p->Release(); }
    Com (const Com&) = delete;
    Com& operator= (const Com&) = delete;
    T* operator->() const { return p; }
};

/** Loaded when it is needed: some editions of Windows come without it, and Tahdistin has to start there too. */
struct MediaFoundation
{
    HMODULE platform = LoadLibraryExW (L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE readers = LoadLibraryExW (L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    HMODULE encoders = LoadLibraryExW (L"mf.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    decltype (&::MFStartup) startup = find<decltype (&::MFStartup)> (platform, "MFStartup");
    decltype (&::MFShutdown) shutdown = find<decltype (&::MFShutdown)> (platform, "MFShutdown");
    decltype (&::MFCreateFile) createFile = find<decltype (&::MFCreateFile)> (platform, "MFCreateFile");
    decltype (&::MFCreateMediaType) createMediaType = find<decltype (&::MFCreateMediaType)> (platform, "MFCreateMediaType");
    decltype (&::MFCreateSourceReaderFromByteStream) createReader = find<decltype (&::MFCreateSourceReaderFromByteStream)> (readers, "MFCreateSourceReaderFromByteStream");
    decltype (&::MFCreateSinkWriterFromURL) createWriter = find<decltype (&::MFCreateSinkWriterFromURL)> (readers, "MFCreateSinkWriterFromURL");
    decltype (&::MFCreateAttributes) createAttributes = find<decltype (&::MFCreateAttributes)> (platform, "MFCreateAttributes");
    decltype (&::MFCreateMemoryBuffer) createBuffer = find<decltype (&::MFCreateMemoryBuffer)> (platform, "MFCreateMemoryBuffer");
    decltype (&::MFCreateSample) createSample = find<decltype (&::MFCreateSample)> (platform, "MFCreateSample");
    decltype (&::MFTranscodeGetAudioOutputAvailableTypes) typesFor = find<decltype (&::MFTranscodeGetAudioOutputAvailableTypes)> (encoders, "MFTranscodeGetAudioOutputAvailableTypes");
    bool com = SUCCEEDED (CoInitializeEx (nullptr, COINIT_MULTITHREADED));
    bool runs = startup != nullptr && shutdown != nullptr && createFile != nullptr && createMediaType != nullptr && createReader != nullptr
                && SUCCEEDED (startup (MF_VERSION, MFSTARTUP_LITE));

    MediaFoundation() = default;
    ~MediaFoundation()
    {
        if (runs)
            shutdown();
        if (com)
            CoUninitialize();
        for (const HMODULE m : { encoders, readers, platform })
            if (m != nullptr)
                FreeLibrary (m);
    }

    template <typename F> static F find (HMODULE from, const char* name)
    {
        return from == nullptr ? nullptr : reinterpret_cast<F> (reinterpret_cast<void*> (GetProcAddress (from, name)));
    }

    JUCE_DECLARE_NON_COPYABLE (MediaFoundation)
};

/** How the decoder hands the sound over. */
struct Layout
{
    UINT32 channels = 0, rate = 0, bits = 0;
    bool floats = false;

    bool isGood() const { return channels > 0 && channels <= 32 && rate >= 1000 && rate <= 400000 && (floats ? bits == 32 : bits == 16 || bits == 24 || bits == 32); }
    bool operator== (const Layout&) const = default;

    float sample (const BYTE* at) const
    {
        if (floats)
        {
            float x;
            std::memcpy (&x, at, sizeof (x));
            return x;
        }
        juce::uint32 x = 0;
        for (UINT32 b = 0; b < bits / 8; ++b)
            x |= (juce::uint32) at[b] << (32 - bits + 8 * b);
        return (float) ((juce::int32) x / 2147483648.0);
    }
};

Layout layoutOf (IMFSourceReader* reader)
{
    Layout out;
    Com<IMFMediaType> type;
    GUID kind {};
    if (FAILED (reader->GetCurrentMediaType ((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, &type.p)) || FAILED (type->GetGUID (MF_MT_SUBTYPE, &kind)))
        return out;
    type->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &out.channels);
    type->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &out.rate);
    type->GetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, &out.bits);
    out.floats = kind == MFAudioFormat_Float;
    return out;
}

/** The decoded sound, for whoever reads files the way JUCE does. */
struct Decoded final : juce::AudioFormatReader
{
    Decoded (std::vector<float> d, const Layout& layout, UINT32 kept, bool lossy)
        : AudioFormatReader (nullptr, lossy ? "Lossy" : "Windows"), data (std::move (d))
    {
        sampleRate = layout.rate;
        bitsPerSample = 32;
        numChannels = kept;
        lengthInSamples = (juce::int64) (data.size() / kept);
        usesFloatingPointData = true;
    }

    bool readSamples (int* const* out, int channels, int offset, juce::int64 from, int count) override
    {
        for (int c = 0; c < channels; ++c)
            if (out[c] != nullptr)
                for (int i = 0; i < count; ++i)
                {
                    const juce::int64 at = from + i;
                    reinterpret_cast<float*> (out[c])[offset + i]
                        = at >= 0 && at < lengthInSamples && c < (int) numChannels ? data[(size_t) (at * numChannels + c)] : 0.0f;
                }
        return true;
    }

    std::vector<float> data;
};

} // namespace

juce::String phoneExtensions() { return ";*.m4a;*.mp4;*.aac;*.3gp"; }

std::unique_ptr<juce::AudioFormatReader> readPhoneFile (const juce::File& file, double mostSeconds, juce::String& problem)
{
    const MediaFoundation mf;
    if (! mf.runs)
    {
        problem = "This Windows has no Media Feature Pack, which " + file.getFileName() + " needs. Add it in Windows' settings, or save the recording as WAV or MP3.";
        return nullptr;
    }

    // By its path and not as an address, where a # or % in the name would mean something else.
    Com<IMFByteStream> bytes;
    Com<IMFSourceReader> reader;
    if (FAILED (mf.createFile (MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file.getFullPathName().toWideCharPointer(), &bytes.p))
        || FAILED (mf.createReader (bytes.p, nullptr, &reader.p)))
        return nullptr;

    constexpr DWORD all = (DWORD) MF_SOURCE_READER_ALL_STREAMS, sound = (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    Com<IMFMediaType> native;
    GUID codec {};
    if (FAILED (reader->SetStreamSelection (all, FALSE)) || FAILED (reader->SetStreamSelection (sound, TRUE))
        || FAILED (reader->GetNativeMediaType (sound, 0, &native.p)) || FAILED (native->GetGUID (MF_MT_SUBTYPE, &codec)))
        return nullptr;

    bool accepted = false;
    for (const GUID& kind : { MFAudioFormat_Float, MFAudioFormat_PCM })         // not every decoder has both
    {
        Com<IMFMediaType> wanted;
        accepted = accepted
                   || (SUCCEEDED (mf.createMediaType (&wanted.p)) && SUCCEEDED (wanted->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio))
                       && SUCCEEDED (wanted->SetGUID (MF_MT_SUBTYPE, kind)) && SUCCEEDED (reader->SetCurrentMediaType (sound, nullptr, wanted.p)));
    }
    Layout layout = layoutOf (reader.p);
    if (! accepted || ! layout.isGood())
        return nullptr;

    std::vector<float> data;
    UINT32 kept = std::min<UINT32> (2, layout.channels);
    while ((double) data.size() <= (mostSeconds + 1.0) * layout.rate * kept)
    {
        DWORD flags = 0;
        Com<IMFSample> sample;
        if (FAILED (reader->ReadSample (sound, 0, nullptr, &flags, nullptr, &sample.p)) || (flags & MF_SOURCE_READERF_ERROR) != 0)
            return nullptr;
        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)           // some find out only now what is in there
        {
            const Layout now = layoutOf (reader.p);
            if (! now.isGood() || (! data.empty() && (now.rate != layout.rate || now.channels != layout.channels)))
                return nullptr;
            layout = now;
            kept = std::min<UINT32> (2, layout.channels);
        }
        if (sample.p != nullptr)
        {
            Com<IMFMediaBuffer> buffer;
            BYTE* start = nullptr;
            DWORD size = 0;
            if (FAILED (sample->ConvertToContiguousBuffer (&buffer.p)) || FAILED (buffer->Lock (&start, nullptr, &size)))
                return nullptr;
            const size_t width = layout.bits / 8, frame = width * layout.channels;
            for (size_t at = 0; at + frame <= size; at += frame)
                for (UINT32 c = 0; c < kept; ++c)
                    data.push_back (layout.sample (start + at + c * width));
            buffer->Unlock();
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            break;
    }
    if (data.empty())
        return nullptr;
    const bool lossless = codec == MFAudioFormat_PCM || codec == MFAudioFormat_Float || codec.Data1 == 0x6c61 || codec.Data1 == 0x63616c61;     // "alac"
    return std::make_unique<Decoded> (std::move (data), layout, kept, ! lossless);
}

//==============================================================================
namespace
{

constexpr UINT32 mp3Bytes = 32000;          // a second

/** The best that this Windows' encoder offers up to 256 kbit/s, exactly as it describes it. rate 0 = any. */
void findMp3Type (const MediaFoundation& mf, UINT32 rate, UINT32 channels, Com<IMFMediaType>& best)
{
    Com<IMFCollection> all;
    DWORD count = 0;
    if (mf.typesFor == nullptr || FAILED (mf.typesFor (MFAudioFormat_MP3, (DWORD) (MFT_ENUM_FLAG_ALL & ~MFT_ENUM_FLAG_FIELDOFUSE), nullptr, &all.p)) || FAILED (all->GetElementCount (&count)))
        return;
    UINT32 most = 0;
    for (DWORD i = 0; i < count; ++i)
    {
        Com<IUnknown> one;
        Com<IMFMediaType> type;
        UINT32 r = 0, c = 0, bytes = 0;
        if (FAILED (all->GetElement (i, &one.p)) || FAILED (one->QueryInterface (IID_PPV_ARGS (&type.p)))
            || FAILED (type->GetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, &r)) || FAILED (type->GetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, &c)) || FAILED (type->GetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, &bytes)))
            continue;
        if ((rate != 0 && (r != rate || c != channels)) || bytes > mp3Bytes || bytes <= most)
            continue;
        most = bytes;
        std::swap (best.p, type.p);
    }
}

/** Empty when it worked, otherwise what didn't. */
juce::String encode (const MediaFoundation& mf, const juce::AudioBuffer<float>& sound, UINT32 rate, const juce::File& mp3)
{
    HRESULT result = S_OK;
    const auto failed = [&] (HRESULT r) { result = r; return FAILED (r); };
    const auto why = [&] (const char* step) { return juce::String (step) + " " + juce::String::toHexString ((int) result); };

    auto channels = (UINT32) sound.getNumChannels();
    Com<IMFMediaType> to, from;
    findMp3Type (mf, rate, channels, to);
    if (to.p == nullptr)
        findMp3Type (mf, rate, channels = 2, to);               // one that has no mono
    if (to.p == nullptr)
        return "no format";

    Com<IMFByteStream> bytes;
    Com<IMFAttributes> how;
    Com<IMFSinkWriter> writer;
    if (failed (mf.createFile (MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE, mp3.getFullPathName().toWideCharPointer(), &bytes.p)))
        return why ("file");
    if (failed (mf.createAttributes (&how.p, 1)) || failed (how->SetGUID (MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3))
        || failed (mf.createWriter (nullptr, bytes.p, how.p, &writer.p)))
        return why ("writer");

    if (failed (mf.createMediaType (&from.p)) || failed (from->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio)) || failed (from->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM))
        || failed (from->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, channels)) || failed (from->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, rate))
        || failed (from->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) || failed (from->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, 2 * channels))
        || failed (from->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 2 * channels * rate)))
        return why ("sound");
    DWORD stream = 0;
    if (failed (writer->AddStream (to.p, &stream)))
        return why ("output");
    if (failed (writer->SetInputMediaType (stream, from.p, nullptr)))
        return why ("input");
    if (failed (writer->BeginWriting()))
        return why ("beginning");

    const int all = sound.getNumSamples();
    for (int at = 0; at < all; at += (int) rate)
    {
        const int n = juce::jmin ((int) rate, all - at);
        Com<IMFSample> sample;
        Com<IMFMediaBuffer> buffer;
        BYTE* start = nullptr;
        const DWORD size = (DWORD) n * 2 * channels;
        if (failed (mf.createBuffer (size, &buffer.p)) || failed (buffer->Lock (&start, nullptr, nullptr)))
            return why ("memory");
        for (int i = 0; i < n; ++i)
            for (UINT32 c = 0; c < channels; ++c)
            {
                const auto v = (juce::int16) juce::jlimit (-32767, 32767, juce::roundToInt (32767.0f * sound.getSample (juce::jmin ((int) c, sound.getNumChannels() - 1), at + i)));
                std::memcpy (start + 2 * ((UINT32) i * channels + c), &v, 2);
            }
        buffer->Unlock();
        if (failed (buffer->SetCurrentLength (size)) || failed (mf.createSample (&sample.p)) || failed (sample->AddBuffer (buffer.p))
            || failed (sample->SetSampleTime (10000000LL * at / rate)) || failed (sample->SetSampleDuration (10000000LL * n / rate)) || failed (writer->WriteSample (stream, sample.p)))
            return why ("sample");
    }
    return failed (writer->Finalize()) ? why ("end") : juce::String();
}

} // namespace

bool canWriteMp3()
{
    static const bool can = []
    {
        const MediaFoundation mf;
        if (! mf.runs || mf.createWriter == nullptr || mf.createAttributes == nullptr || mf.createBuffer == nullptr || mf.createSample == nullptr)
            return false;
        Com<IMFMediaType> any;
        findMp3Type (mf, 0, 0, any);
        return any.p != nullptr;
    }();
    return can;
}

juce::String writeMp3 (const juce::File& wav, const juce::File& mp3)
{
    if (! canWriteMp3())
        return "no encoder";
    juce::AudioBuffer<float> sound;
    int rate = 0;
    {
        const std::unique_ptr<juce::AudioFormatReader> reader (juce::WavAudioFormat().createReaderFor (wav.createInputStream().release(), true));
        if (reader == nullptr || reader->lengthInSamples < 1)
            return "nothing to read";
        // An MP3 has only these rates.
        rate = juce::roundToInt (reader->sampleRate);
        const int fits = rate == 32000 || rate == 44100 || rate == 48000 ? rate : rate % 11025 == 0 ? 44100 : 48000;
        juce::AudioFormatReaderSource whole (reader.get(), false);
        juce::ResamplingAudioSource other (&whole, false, (int) juce::jmin (2u, reader->numChannels));
        juce::AudioSource& source = fits == rate ? static_cast<juce::AudioSource&> (whole) : other;
        other.setResamplingRatio ((double) rate / fits);
        sound.setSize ((int) juce::jmin (2u, reader->numChannels), (int) (reader->lengthInSamples * fits / rate));
        constexpr int block = 4096;
        source.prepareToPlay (block, fits);
        for (int at = 0; at < sound.getNumSamples(); at += block)
            source.getNextAudioBlock (juce::AudioSourceChannelInfo (&sound, at, juce::jmin (block, sound.getNumSamples() - at)));
        source.releaseResources();
        rate = fits;
    }
    if (const float loudest = sound.getMagnitude (0, sound.getNumSamples()); loudest > 0.99f)
        sound.applyGain (0.99f / loudest);                      // a WAV may go above 0 dB, an MP3 would distort
    const MediaFoundation mf;
    const juce::String problem = mf.runs ? encode (mf, sound, (UINT32) rate, mp3) : juce::String ("not started");
    if (problem.isNotEmpty())
        mp3.deleteFile();
    return problem;
}

#else

bool canWriteMp3() { return false; }
juce::String writeMp3 (const juce::File&, const juce::File&) { return "only on Windows"; }

juce::String phoneExtensions() { return {}; }
std::unique_ptr<juce::AudioFormatReader> readPhoneFile (const juce::File&, double, juce::String&) { return nullptr; }

#endif

} // namespace julienne::tahdistin
