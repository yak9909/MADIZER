#include "core/AudioFileLoader.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace madizer
{
std::optional<LoadedAudio> loadAudioFile(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels <= 0
        || reader->lengthInSamples > std::numeric_limits<int>::max())
        return std::nullopt;

    LoadedAudio out;
    out.sampleRate = reader->sampleRate;
    out.audio.setSize((int) reader->numChannels, (int) reader->lengthInSamples);
    if (!reader->read(&out.audio, 0, (int) reader->lengthInSamples, 0, true, true))
        return std::nullopt;
    return out;
}
} // namespace madizer
