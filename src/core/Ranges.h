#pragma once

#include <juce_core/juce_core.h>

#include <cmath>

// つまみの値の形（パラメータ・画面のつまみ・モジュレーションの量で同じものを使う）
namespace madizer::ranges
{
// 時間（ms）：0〜maxMs を指数の形で割り当てる。value = maxMs × (e^(k·p) − 1) / (e^k − 1)。
// 真ん中（p = 0.5）が centreMs になるよう k を決める（e^(k/2) + 1 = maxMs / centreMs）。
// 0 の近くが細かいので、0 ms と 1 ms の間に大きなすき間ができない（skew の形では 0〜1 ms でつまみの 12% を使っていた。
// 2026-12-12 の指摘「ADSR で 0 ms と 1 ms の間に大きな間がある。1 から 0 になるとき急に張り付く」）。刻みはない
template <typename T>
juce::NormalisableRange<T> exponentialTime(T maxMs, T centreMs)
{
    const double k = 2.0 * std::log((double) maxMs / (double) centreMs - 1.0);
    const double scale = (double) maxMs / (std::exp(k) - 1.0);
    return juce::NormalisableRange<T>(
        (T) 0, maxMs,
        [k, scale](T, T, T p) { return (T) (scale * (std::exp(k * (double) p) - 1.0)); },
        [k, scale](T, T, T v) { return (T) juce::jlimit(0.0, 1.0, std::log((double) v / scale + 1.0) / k); },
        [maxMs](T, T, T v) { return juce::jlimit((T) 0, maxMs, v); });
}

// ENV の ATTACK・DECAY・RELEASE（0〜10 s、真ん中 500 ms）
template <typename T>
juce::NormalisableRange<T> envTime() { return exponentialTime<T>((T) 10000, (T) 500); }
} // namespace madizer::ranges
