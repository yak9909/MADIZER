#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cstdint>
#include <memory>

namespace madizer
{
// 素材プールの素材の番号。0 は「無し」
using MaterialId = std::uint32_t;

// 素材（01）。作ったあとは変えない。差し替えるとき・切り直すときは別の Material を作る
struct Material
{
    MaterialId id = 0;
    int version = 0;   // 差し替え・切り直しのたびにプールが増やす（解析の結果がどの素材のものかを見分ける）
    juce::String name;
    juce::File sourceFile;
    double sampleRate = 44100.0;
    // 読み込んだままの音声（D-048。切り直した素材どうしで共有する）と、使う範囲（元の音声のサンプル位置）
    std::shared_ptr<const juce::AudioBuffer<float>> original;
    juce::int64 cropStart = 0, cropEnd = 0;
    juce::AudioBuffer<float> audio;   // 使う範囲の写し（読み込んだチャンネル数のまま。01 §3.1）。ボイスはこれを鳴らす
};

using MaterialPtr = std::shared_ptr<const Material>;
} // namespace madizer
