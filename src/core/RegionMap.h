#pragma once

#include "core/Adsr.h"

#include <juce_core/juce_core.h>

#include <memory>
#include <vector>

namespace madizer
{
// リージョン 1 つ（04 §3.1）。位置は素材（切り取ったあと）のサンプル
struct RegionSpec
{
    enum class Loop { off, forward, pingPong };

    juce::int64 start = 0, end = 0;   // end が 0 以下なら素材の最後まで
    juce::int64 playStart = 0;
    juce::int64 loopStart = 0, loopEnd = 0;
    Loop loop = Loop::off;
    bool trigger = false;             // Trigger（最後まで鳴らす。D-022）。false は Gate
    bool exitLoopOnRelease = false;   // 離したらループを抜ける（D-028）
    int key = 60;                     // 割り当てるキー（分けたとき。§3.2.3）
    float tuneSemitones = 0.0f, volumeDb = 0.0f, pan = 0.0f;   // 全体のつまみに足す
    int envSet = 0;                   // 0：セット A（ENV 1 のパラメータ）、1：セット B（RegionMap::envB）
    bool operator==(const RegionSpec&) const = default;
};

// 鳴らすリージョンの並び（04）。分けないとき（sliced が false）は、先頭の 1 つを全部のキーで鳴らす（ノート 60 が元の高さ）。
// 分けたときは、キーが合うリージョンを元の高さで鳴らす（Slicex と同じ）。作ったあとは変えない（オーディオスレッドへ渡す）
struct RegionMap
{
    bool sliced = false;
    std::vector<RegionSpec> regions;
    AdsrSettings envB;   // ENV 1 のセット B（D-027）

    const RegionSpec* find(int note) const;   // 鳴らすリージョン。なければ nullptr
    bool operator==(const RegionMap&) const = default;
};

using RegionMapPtr = std::shared_ptr<const RegionMap>;

// 保存（プロジェクト。画面を開いていなくても鳴らせるように、プロセッサが持つ）
juce::var toVar(const RegionMap& map);
RegionMap regionMapFromVar(const juce::var& v);
} // namespace madizer
