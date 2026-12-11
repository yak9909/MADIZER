#pragma once

#include "core/Analysis.h"

#include <vector>

namespace madizer
{
// ループ候補（02 §3.6、04 §3.2.5.1）。位置はサンプル。cycles は何周期ぶんか。0 は無声の所の候補（周期がない）
struct LoopCandidateSamples
{
    int start = 0, end = 0, cycles = 1;
    float score = 0.0f;   // つなぎ目の目立たなさ（0〜1。1 が一番よい）
};

// 範囲 [from, to) の中のループ候補を、よい順に maxCount 個まで返す（設計書 §3-5。重みは Q-204 の暫定）
std::vector<LoopCandidateSamples> findLoopCandidates(const Analysis& a, int from, int to, int maxCount = 16);
} // namespace madizer
