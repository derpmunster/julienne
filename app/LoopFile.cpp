#include "LoopFile.h"

namespace julienne
{

namespace
{

constexpr size_t mostPackedBytes = 16u << 20;
constexpr double silenceAfter = 0.75;       // seconds: room for the last beat of a file that was cut too short

/** Decoded sound as whole numbers, the way FLAC stores it. What is analysed, played and saved is the same
    to the last bit, so a project opens with the very slices it was saved with. */
struct Pcm
{
    double sampleRate = 44100.0;
    int channels = 1, frames = 0, bits = 16;
    float scale = 1.0f;
    std::vector<int> data;                  // interleaved
};

LoopFile failed (const juce::String& name, const juce::String& why)
{
    LoopFile f;
    f.name = name;
    f.error = why;
    return f;
}

Pcm decode (juce::AudioFormatReader& reader)
{
    Pcm pcm;
    pcm.sampleRate = reader.sampleRate;
    pcm.channels = juce::jlimit (1, 2, (int) reader.numChannels);
    pcm.frames = (int) reader.lengthInSamples;

    juce::AudioBuffer<float> buffer (pcm.channels, pcm.frames);
    buffer.clear();
    reader.read (buffer.getArrayOfWritePointers(), pcm.channels, 0, pcm.frames);

    // MP3 decodes to float but holds no more than 16 bits, unless it was mastered beyond full scale.
    const float peak = buffer.getMagnitude (0, pcm.frames);
    const bool lossy = reader.getFormatName().containsIgnoreCase ("mp3") || reader.getFormatName().containsIgnoreCase ("ogg");
    pcm.bits = (reader.usesFloatingPointData ? lossy && peak <= 1.0f : reader.bitsPerSample <= 16) ? 16 : 24;
    if (pcm.bits == 24 && std::isfinite (peak))
        pcm.scale = juce::jmax (1.0f, peak);

    const double full = pcm.bits == 16 ? 32768.0 : 8388608.0;
    pcm.data.resize ((size_t) pcm.frames * (size_t) pcm.channels);
    for (int c = 0; c < pcm.channels; ++c)
    {
        const float* in = buffer.getReadPointer (c);
        for (int i = 0; i < pcm.frames; ++i)
        {
            const double x = std::isfinite (in[i]) ? in[i] / (double) pcm.scale : 0.0;
            pcm.data[(size_t) (i * pcm.channels + c)] = (int) std::lround (juce::jlimit (-full, full - 1.0, x * full));
        }
    }

    // MP3 encoders put up to 50 ms of silence before the first beat.
    if (reader.getFormatName().containsIgnoreCase ("mp3"))
    {
        const int most = juce::jmin (pcm.frames, (int) (0.06 * pcm.sampleRate));
        const int quiet = (int) (0.001 * full);
        int at = 0;
        while (at < most && std::abs (pcm.data[(size_t) (at * pcm.channels)]) < quiet
               && std::abs (pcm.data[(size_t) (at * pcm.channels + pcm.channels - 1)]) < quiet)
            ++at;
        if (at < most)
        {
            pcm.data.erase (pcm.data.begin(), pcm.data.begin() + at * pcm.channels);
            pcm.frames -= at;
        }
    }
    return pcm;
}

std::shared_ptr<const Sample> analyse (const Pcm& pcm)
{
    AudioData audio;
    audio.sampleRate = pcm.sampleRate;
    audio.channels = pcm.channels;
    audio.frames = pcm.frames + (int) (silenceAfter * pcm.sampleRate);

    const size_t total = (size_t) audio.frames * (size_t) audio.channels;
    if (pcm.bits == 16)
    {
        audio.pcm16.resize (total);
        std::transform (pcm.data.begin(), pcm.data.end(), audio.pcm16.begin(), [] (int x) { return (int16_t) x; });
    }
    else
    {
        audio.pcmFloat.resize (total);
        const float unit = pcm.scale / 8388608.0f;
        std::transform (pcm.data.begin(), pcm.data.end(), audio.pcmFloat.begin(), [unit] (int x) { return (float) x * unit; });
    }
    return std::make_shared<const Sample> (std::move (audio));
}

juce::MemoryBlock pack (const Pcm& pcm)
{
    std::vector<std::vector<int>> channels ((size_t) pcm.channels);
    std::vector<const int*> pointers;
    for (int c = 0; c < pcm.channels; ++c)
    {
        auto& data = channels[(size_t) c];
        data.resize ((size_t) pcm.frames);
        for (int i = 0; i < pcm.frames; ++i)
            data[(size_t) i] = (int) ((unsigned) pcm.data[(size_t) (i * pcm.channels + c)] << (32 - pcm.bits));    // JUCE wants the top bits
        pointers.push_back (data.data());
    }
    pointers.push_back (nullptr);

    juce::MemoryBlock out;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (out, false);
    // The real sample rate is saved next to it, so any rate that FLAC knows will do here.
    auto writer = juce::FlacAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                       .withSampleRate (44100.0)
                                                                       .withNumChannels (pcm.channels)
                                                                       .withBitsPerSample (pcm.bits));
    const bool written = writer != nullptr && writer->write (pointers.data(), pcm.frames);
    writer.reset();
    if (! written || out.getSize() > mostPackedBytes)
        out.reset();
    return out;
}

Pcm unpack (const juce::MemoryBlock& packed, double sampleRate, float scale)
{
    Pcm pcm;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        juce::FlacAudioFormat().createReaderFor (new juce::MemoryInputStream (packed, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) (longestSeconds * 1.0e6)
        || reader->numChannels > 2 || (reader->bitsPerSample != 16 && reader->bitsPerSample != 24))
        return pcm;

    pcm.sampleRate = sampleRate;
    pcm.channels = (int) reader->numChannels;
    pcm.bits = (int) reader->bitsPerSample;
    pcm.scale = scale;

    const int frames = (int) reader->lengthInSamples;
    std::vector<std::vector<int>> channels ((size_t) pcm.channels, std::vector<int> ((size_t) frames));
    int* pointers[2] = { channels[0].data(), channels.back().data() };
    if (! reader->read (pointers, pcm.channels, 0, frames, false))
        return pcm;

    pcm.frames = frames;
    pcm.data.resize ((size_t) frames * (size_t) pcm.channels);
    for (int c = 0; c < pcm.channels; ++c)
        for (int i = 0; i < frames; ++i)
            pcm.data[(size_t) (i * pcm.channels + c)] = channels[(size_t) c][(size_t) i] >> (32 - pcm.bits);
    return pcm;
}

TempoHints hintsFrom (const juce::AudioFormatReader& reader, const juce::String& name, double songBpm)
{
    TempoHints hints;
    hints.name = name.toStdString();
    hints.songBpm = songBpm;

    const juce::StringPairArray& m = reader.metadataValues;
    if (m[juce::WavAudioFormat::acidOneShot].getIntValue() == 0)
    {
        hints.fileBpm = m[juce::WavAudioFormat::acidTempo].getDoubleValue();
        hints.fileBeats = m[juce::WavAudioFormat::acidBeats].getIntValue();
    }
    if (m[juce::AiffAudioFormat::appleOneShot].getIntValue() == 0 && hints.fileBeats == 0)
        hints.fileBeats = m[juce::AiffAudioFormat::appleBeats].getIntValue();
    return hints;
}

} // namespace

LoopFile LoopFile::fromDisk (const juce::File& file, double songBpm)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    const juce::String name = file.getFileName();
    if (! file.existsAsFile())
        return failed (name, "The file is not there any more.");

    const std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate < 1000.0 || reader->sampleRate > 400000.0 || reader->lengthInSamples <= 0)
        return failed (name, "This file can't be read. WAV, AIFF, MP3, FLAC and OGG work.");
    if ((double) reader->lengthInSamples > longestSeconds * reader->sampleRate)
        return failed (name, "This is longer than a minute. Cut a loop out of it first.");

    const Pcm pcm = decode (*reader);
    if (pcm.frames <= 0)
        return failed (name, "This file is empty.");

    LoopFile f;
    f.name = name;
    f.path = file.getFullPathName();
    f.recorded = pcm.frames;
    f.sample = analyse (pcm);
    f.tempo = guessTempo (pcm.frames, pcm.sampleRate, f.sample->hits, hintsFrom (*reader, file.getFileNameWithoutExtension(), songBpm));
    f.packed = pack (pcm);
    f.packedScale = pcm.scale;
    return f;
}

//==============================================================================
juce::ValueTree LoopFile::toProject() const
{
    juce::ValueTree t ("Sound");
    t.setProperty ("name", name, nullptr);
    t.setProperty ("path", path, nullptr);
    if (sample != nullptr)
        t.setProperty ("rate", sample->audio.sampleRate, nullptr);
    t.setProperty ("scale", packedScale, nullptr);
    if (! packed.isEmpty())
        t.setProperty ("flac", packed, nullptr);
    return t;
}

LoopFile LoopFile::fromProject (const juce::ValueTree& t)
{
    const juce::String name = t["name"].toString(), path = t["path"].toString();
    const juce::MemoryBlock* const packed = t["flac"].getBinaryData();
    if (packed == nullptr)
    {
        if (! juce::File::isAbsolutePath (path))
            return failed (name, "The project doesn't hold this sound.");
        LoopFile f = fromDisk (juce::File (path), 120.0);
        if (f.sample == nullptr)
            f.error = "Not found: " + path;
        f.path = path;
        return f;
    }

    const double rate = t["rate"];
    const float scale = t["scale"];
    if (! (rate >= 1000.0 && rate <= 400000.0 && scale >= 1.0f && scale < 1.0e6f))
        return failed (name, "The sound in this project is damaged.");
    const Pcm pcm = unpack (*packed, rate, scale);
    if (pcm.frames <= 0)
        return failed (name, "The sound in this project is damaged.");

    LoopFile f;
    f.name = name;
    f.path = path;
    f.recorded = pcm.frames;
    f.sample = analyse (pcm);
    f.packed = *packed;
    f.packedScale = scale;
    return f;
}

} // namespace julienne
