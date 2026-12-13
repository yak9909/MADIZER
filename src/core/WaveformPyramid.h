#pragma once

#include "core/Material.h"

#include <memory>
#include <vector>

namespace madizer
{
// SAMPLE の波形を、拡大の度合いに合わせて描くための最小・最大の表（D-109、2026-12-13 の指摘「SAMPLE の今の解像度の低いやつはやめて」）。
// 前は素材全体を 900 点の絶対値の山にしたものを引き伸ばしていたので、拡大すると粗く、正負の形もわからなかった。
// 素材ごとに、blockSize サンプルごとの最小・最大（全チャンネルを通して）を先に作っておき（メッセージスレッドで 1 回）、
// 1 列が blockSize 以上のサンプルにまたがるときは表を、それより細かいときは素材のサンプルをそのまま読む
class WaveformPyramid
{
public:
    static constexpr int blockSize = 64;
    explicit WaveformPyramid(MaterialPtr material);

    // 素材の [from, to)（サンプル。小数でよい）を columns 列に分け、列ごとの最小・最大（−1〜1 ぐらい）を書く
    void query(double from, double to, int columns, float* mins, float* maxs) const;
    // サンプル位置 s の値（全チャンネルの平均。4 点のエルミート補間）。拡大して 1 列が 1 サンプルより細かいときの線に使う
    float valueAt(double s) const;
    int numSamples() const { return length; }
    float peak() const { return peakAbs; }   // 素材全体の絶対値の最大（波形の高さをそろえる）
    const Material* source() const { return material.get(); }

private:
    MaterialPtr material;
    int length = 0;
    float peakAbs = 0.0f;
    std::vector<float> blockMin, blockMax;
    void rawRange(int from, int to, float& lo, float& hi) const;   // 素材のサンプルをそのまま見る
};

using WaveformPyramidPtr = std::shared_ptr<const WaveformPyramid>;
} // namespace madizer
