#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

namespace madizer
{
// 切り取り窓（01 §3.6）の補助。位置はサンプル

// [from, to) を bins 個に分け、区間ごとの絶対値の最大（全チャンネル。0〜1 に収める）
std::vector<float> peaksOf(const juce::AudioBuffer<float>& audio, juce::int64 from, juce::int64 to, int bins);

// pos から radius 以内で、波形が 0 をまたぐ一番近い位置（直前のサンプルと符号が変わる位置）。なければ pos
juce::int64 nearestZeroCrossing(const juce::AudioBuffer<float>& audio, juce::int64 pos, juce::int64 radius);

// 範囲の両端の無音（素材全体の最大から thresholdDb より小さい所）を詰める。全部無音なら range のまま
juce::Range<juce::int64> trimSilence(const juce::AudioBuffer<float>& audio, juce::Range<juce::int64> range,
                                     float thresholdDb = -50.0f);
} // namespace madizer
