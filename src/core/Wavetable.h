#pragma once

#include "core/Analysis.h"

#include <memory>
#include <vector>

namespace madizer
{
// 波形テーブル（D-014、D-085、01 §3.7・§3.8、05 §3.6。M4）。1 フレームは 2048 サンプル。
// 折り返しノイズを防ぐため、フレームごとに倍音の数を 1 オクターブずつ減らした 11 段の版を持つ（段 L は 1024 >> L 番目の倍音まで）
struct Wavetable
{
    static constexpr int frameSize = 2048, levels = 11;
    int frames = 0;
    std::vector<float> data;   // frames × levels × frameSize

    // frame（0〜1 の位置。隣のフレームと混ぜる）、phase（0〜1）、frequency の音を折り返さない段で読む
    float read(double framePosition, double phase, double frequency, double sampleRate) const;
    // 段を先に決めて読む（ボイスはブロックの頭で levelFor を 1 回だけ呼ぶ）
    static int levelFor(double frequency, double sampleRate);
    float readLevel(double framePosition, double phase, int level) const;
};

using WavetablePtr = std::shared_ptr<const Wavetable>;

// 内蔵波形（01 §3.8）。番号は画面の WAVE の項目の順（0 は素材なのでここでは 1〜5）
enum class BuiltInWave
{
    sine = 1,
    saw,
    square,
    triangle,
    pulse   // パルス幅 25%（Q-106 は未決のまま固定）
};
WavetablePtr makeBuiltInWavetable(BuiltInWave wave);

// 素材から（01 §3.7 の「周期ごとに切り出して長さを揃える」）：有声の 1 周期（隣り合う周期の位置の間）を 2048 サンプルに伸ばし、
// 素材全体から等間隔に maxFrames 個まで選ぶ。有声の周期がなければ nullptr
WavetablePtr makeWavetableFromAnalysis(const Analysis& a, int maxFrames = 64);
} // namespace madizer
