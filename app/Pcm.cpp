#include "Pcm.h"

namespace julienne
{

Pcm decode (juce::AudioFormatReader& reader)
{
    Pcm pcm;
    pcm.sampleRate = reader.sampleRate;
    pcm.channels = juce::jlimit (1, 2, (int) reader.numChannels);
    pcm.frames = (int) reader.lengthInSamples;

    juce::AudioBuffer<float> buffer (pcm.channels, pcm.frames);
    buffer.clear();
    reader.read (buffer.getArrayOfWritePointers(), pcm.channels, 0, pcm.frames);

    // What was MP3 or AAC decodes to float but holds no more than 16 bits, unless it was mastered beyond full scale.
    const float peak = buffer.getMagnitude (0, pcm.frames);
    const bool lossy = reader.getFormatName() == "Lossy" || reader.getFormatName().containsIgnoreCase ("mp3") || reader.getFormatName().containsIgnoreCase ("ogg");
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

AudioData toAudio (const Pcm& pcm, int silentFrames)
{
    AudioData audio;
    audio.sampleRate = pcm.sampleRate;
    audio.channels = pcm.channels;
    audio.frames = pcm.frames + silentFrames;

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
    return audio;
}

juce::MemoryBlock pack (const Pcm& pcm, size_t mostBytes)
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
    if (! written || out.getSize() > mostBytes)
        out.reset();
    return out;
}

Pcm unpack (const juce::MemoryBlock& packed, double sampleRate, float scale, juce::int64 mostFrames)
{
    Pcm pcm;
    const std::unique_ptr<juce::AudioFormatReader> reader (
        juce::FlacAudioFormat().createReaderFor (new juce::MemoryInputStream (packed, false), true));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > mostFrames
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

} // namespace julienne
