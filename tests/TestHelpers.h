#pragma once

#include "core/Material.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

namespace madizer::test
{
// 上向きのゼロ交差を数えて周波数を求める（左のチャンネル）
inline double estimateFrequency(const juce::AudioBuffer<float>& buf, double sr, int from = 0)
{
    const float* d = buf.getReadPointer(0);
    int first = -1, last = -1, count = 0;
    for (int i = juce::jmax(1, from); i < buf.getNumSamples(); ++i)
        if (d[i - 1] <= 0.0f && d[i] > 0.0f)
        {
            if (first < 0)
                first = i;
            else
                ++count;
            last = i;
        }
    if (count == 0)
        return 0.0;
    return (double) count * sr / (double) (last - first);
}

inline juce::AudioBuffer<float> sine(double freq, double sr, int samples, int channels = 1)
{
    juce::AudioBuffer<float> b(channels, samples);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < samples; ++i)
            b.setSample(c, i, (float) std::sin(2.0 * juce::MathConstants<double>::pi * freq * i / sr));
    return b;
}

inline MaterialPtr makeMaterial(juce::AudioBuffer<float> audio, double sr)
{
    auto m = std::make_shared<Material>();
    m->id = 1;
    m->sampleRate = sr;
    m->audio = std::move(audio);
    return m;
}

// WAV を一時ファイルに書く
inline juce::File writeTempWav(const juce::AudioBuffer<float>& audio, double sr)
{
    auto file = juce::File::createTempFile(".wav");
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(file);
    auto options = juce::AudioFormatWriterOptions {}
                       .withSampleRate(sr)
                       .withNumChannels(audio.getNumChannels())
                       .withBitsPerSample(24);
    if (auto writer = wav.createWriterFor(stream, options))
        writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
    return file;
}
} // namespace madizer::test
