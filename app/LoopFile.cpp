#include "LoopFile.h"
#include "Pcm.h"

namespace julienne
{

namespace
{

constexpr size_t mostPackedBytes = 16u << 20;
constexpr double silenceAfter = 0.75;       // seconds: room for the last beat of a file that was cut too short

LoopFile failed (const juce::String& name, const juce::String& why)
{
    LoopFile f;
    f.name = name;
    f.error = why;
    return f;
}

std::shared_ptr<const Sample> analyse (const Pcm& pcm)
{
    return std::make_shared<const Sample> (toAudio (pcm, (int) (silenceAfter * pcm.sampleRate)));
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
    f.packed = pack (pcm, mostPackedBytes);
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
    const Pcm pcm = unpack (*packed, rate, scale, (juce::int64) (longestSeconds * 1.0e6));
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
