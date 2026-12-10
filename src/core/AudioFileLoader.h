#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <optional>

namespace madizer
{
struct LoadedAudio
{
    juce::AudioBuffer<float> audio;
    double sampleRate = 0.0;
};

// WAV・AIFF・FLAC を読む。読めなければ std::nullopt
std::optional<LoadedAudio> loadAudioFile(const juce::File& file);
} // namespace madizer
