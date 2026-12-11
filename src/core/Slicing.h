#pragma once

#include "core/Analysis.h"

#include <vector>

namespace madizer
{
// スライスの分け方（04 §3.2.1）。番号は画面の SLICE BY の項目の順と同じ
enum class SliceMethod
{
    none = 0,
    transient,
    beat,
    equal,
    silence,
    pitch,
    manual
};

struct SliceRange
{
    int start = 0, end = 0;   // サンプル
};

// 解析から区切りを作る（M1。計画 2026-12-11-main-complete.md）。sensitivity は SENS（0〜1）。
// どの分け方でも素材の頭から並び、重ならない。最大 maxSlices 個（キーの数に合わせる）。
//   none：全体で 1 つ
//   transient：発音の頭のうち強さが 1 − sensitivity 以上のもの。5 ms 前に寄せる。50 ms より短いスライスは作らない
//   beat：テンポ（bpm）の 1/4・1/8・1/16・1/32 音符（sensitivity で選ぶ）ごと
//   equal：2・4・8・16・32 等分（sensitivity で選ぶ）
//   silence：音量が素材の最大から (−60 + 30 × sensitivity) dB を下回る所が 50 ms 以上続いたら、そこで切る（無音は捨てる）
//   pitch：有声の区間の中で、高さがスライスの中央値から (100 − 75 × sensitivity) セント以上離れた状態が 30 ms 続いたら切る。
//          無声が 50 ms 以上続いても切る
//   manual：全体で 1 つ（区切りは人が足す）
std::vector<SliceRange> makeSlices(const Analysis& a, SliceMethod method, float sensitivity, double bpm, int maxSlices = 64);
} // namespace madizer
