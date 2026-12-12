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
    // ループのクロスフェード（ループの長さに対する 0〜1。前向きのループだけ。2026-12-13）。ループの終わりの手前 F で、
    // ループの開始の F 手前から読んだ音をフェードインで重ね、終わりでちょうど開始に入れ替わる（ループの長さは変わらない）
    float loopFade = 0.0f;
    bool trigger = false;             // Trigger（最後まで鳴らす。D-022）。false は Gate
    bool exitLoopOnRelease = false;   // 離したらループを抜ける（D-028）
    int key = 60;                     // 割り当てるキー（分けたとき。§3.2.3）
    float tuneSemitones = 0.0f, volumeDb = 0.0f, pan = 0.0f;   // 全体のつまみに足す
    int envSet = 0;                   // 0：セット A（ENV 1 のパラメータ）、1：セット B（RegionMap::envB）
    float pitchHz = 0.0f;             // 代表ピッチ（解析。無声なら 0）。近い音高・順番でキーの高さに合わせるときに使う
    bool operator==(const RegionSpec&) const = default;
};

// 順番のステップに書く 1 つ：どのレイヤーの、どのスライスを鳴らすか（D-038、M6c）。
// int から作るとレイヤー 1（M6b までのステップ列はスライスの番号だけ）
struct StepSlice
{
    int slice = 0, layer = 0;
    StepSlice() = default;
    StepSlice(int sliceIndex, int layerIndex = 0) : slice(sliceIndex), layer(layerIndex) {}
    bool operator==(const StepSlice&) const = default;
};
using StepList = std::vector<std::vector<StepSlice>>;

// 鳴らし方のモード（D-054、04 §3.3.1）
enum class PlayMode
{
    keyMap = 0,     // キー割り当て
    sequence,       // 順番（ステップ列。04 §3.4）
    nearestPitch    // 近い音高（D-055）
};

// 鳴らすリージョンの並び（04）。分けないとき（sliced が false）は、先頭の 1 つを全部のキーで鳴らす（ノート 60 が元の高さ）。
// 分けたときは、キーが合うリージョンを元の高さで鳴らす（Slicex と同じ）。作ったあとは変えない（オーディオスレッドへ渡す）
struct RegionMap
{
    bool sliced = false;
    std::vector<RegionSpec> regions;
    AdsrSettings envB;   // ENV 1 のセット B（D-027）
    PlayMode mode = PlayMode::keyMap;
    // M6b までの保存だけが持つ（モードとステップ列は全体で 1 つにし、ModMap に移した。M6c）。古い保存はレイヤー 1 の並びのもの
    std::vector<std::vector<int>> steps;
    // 伸び縮みの印（D-076。M4）：(素材の位置, 鳴らす位置) のサンプルの組を素材の位置の順に。頭の (0, 0) は含めない。
    // 最後の印のうしろは 1 倍。PSOLA と再合成は、今いる区間の倍率で読む速さを割る（高さを変えずに長さを変える）
    std::vector<std::pair<double, double>> stretch;
    double stretchRate(double source) const;   // source のある区間の倍率（鳴らす長さ ÷ 素材の長さ）
    // GRAIN の PERIOD のゾーン（GRAIN IN〜OUT。素材のサンプル。end ≦ start なら決めていない：一番長い有声の区間。2026-12-12 夜）
    double grainZoneStart = 0.0, grainZoneEnd = 0.0;

    const RegionSpec* find(int note) const;   // キー割り当てで鳴らすリージョン。なければ nullptr
    // 近い音高：代表ピッチ（TUNE を含む）が note に一番近い有声のリージョン（同じなら番号の小さいほう。04 §3.3.2）。なければ nullptr
    const RegionSpec* nearest(int note) const;
    bool operator==(const RegionMap&) const = default;
};

using RegionMapPtr = std::shared_ptr<const RegionMap>;

// 保存（プロジェクト。画面を開いていなくても鳴らせるように、プロセッサが持つ）
juce::var toVar(const RegionMap& map);
RegionMap regionMapFromVar(const juce::var& v);
} // namespace madizer
