#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cstdint>
#include <memory>

namespace madizer
{
// 素材プールの素材の番号。0 は「無し」
using MaterialId = std::uint32_t;

// 素材（01）。作ったあとは変えない。差し替えるときは別の Material を作る
struct Material
{
    MaterialId id = 0;
    juce::String name;
    juce::File sourceFile;
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> audio;   // 読み込んだチャンネル数・長さのまま（01 §3.1）
};

using MaterialPtr = std::shared_ptr<const Material>;
} // namespace madizer
