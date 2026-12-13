#pragma once

#include "core/RegionMap.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <map>
#include <vector>

namespace madizer
{
// 事前処理（03、06。D-110、設計書 2026-12-13-pre-processing-design.md）。番号は画面の PreOp と同じ
enum class PreOpId
{
    normalize = 0, reverse, dcRemove, fade, pitchFlatten, harmonicEq, harmonicMorph, breath
};

// 処理 1 つ（オンのものだけ）。params は画面と同じ { id: 値 } の形
struct PreStepSpec
{
    int op = 0;
    juce::var params;
};

// レイヤー 1 つぶんのチェーン：SOURCE と、スライスの番号ごと
struct PreSpec
{
    std::vector<PreStepSpec> source;
    std::map<int, std::vector<PreStepSpec>> slices;

    bool empty() const;
    juce::var toVar() const;
    static PreSpec fromVar(const juce::var& v);
    bool operator==(const PreSpec& o) const;
};

// 元の音に PRE をかける。長さは変えない。スライスのチェーンは regions の範囲の中だけ（番号が並びの外なら使わない）。
// shouldStop が true を返したら途中でやめて false
bool renderPre(juce::AudioBuffer<float>& audio, double sampleRate, const PreSpec& spec, const std::vector<RegionSpec>& regions,
               const std::function<bool()>& shouldStop = {});

// 処理 1 つを [from, to) にかける（テスト用にも出す）。shouldStop は Pitch Flatten の途中で見る（止めたら範囲は元のまま）
void applyPreStep(juce::AudioBuffer<float>& audio, double sampleRate, const PreStepSpec& step, int from, int to,
                  const std::function<bool()>& shouldStop = {});

// 画面と同じ初期値で、params の値を読む
double preParam(const juce::var& params, const char* id, double initial);
} // namespace madizer
