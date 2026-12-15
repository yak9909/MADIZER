#pragma once

#include "LabRender.h"

#include <vector>

// Lab のループの検出（2026-12-15。ユーザーの要望「ループの検出と設定をできるように。Spinal の Wave/Spec も参考に」）。
// Spinal は LOOP の鳴らし方（WAVE・SPECT）ごとにループ点を持ち、WAVE は FIND LOOP（周期 1 つに合わせ、継ぎ目の値と傾きをそろえる）、
// SPECT は AUTO LOOP（PLAY のあとの最初の、高さと声の色が安定した所）で決める。その考え方だけを借り、値は自分で決めた（D-100）
namespace lab
{
enum class LoopFinder
{
    madizer,   // 製品のループ候補（findLoopCandidates、D-107）
    wave,      // 周期に合わせる（cycles 周期ぶん）
    spec       // 高さと声の色が安定した所（周期には合わせない。Additive・Resynth 向け）
};

struct LoopFound
{
    double start = 0.0, end = 0.0;   // 素材（m.audio）のサンプル位置
    int cycles = 0;                  // 周期の数（Spec は 0）
    float score = 0.0f;              // 大きいほどよい（方式ごとの尺度）
};

// 範囲 [from, to)（m のサンプル位置）の中のループを、よい順に返す。解析（m.analysis）が要る
std::vector<LoopFound> findLoops(LoopFinder finder, const Material& m, double from, double to, int cycles = 1);
} // namespace lab
