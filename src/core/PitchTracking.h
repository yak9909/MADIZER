#pragma once

#include <functional>
#include <vector>

namespace madizer
{
// ピッチ曲線（F0）の求め方（02 §6。段階 2 で比べた結果は 02 §6 に書く）
enum class PitchMethod
{
    harvest,   // WORLD の Harvest：声に強い。重い
    yin        // YIN：速い
};

// 刻みごとの F0（Hz。無声は 0）。刻みの数は Harvest と同じく「n / (fs × framePeriodSec) の切り捨て + 1」。
// 刻み i の中心は i × framePeriodSec 秒。短すぎて求められないときは全部 0。
// Harvest は途中で止められないので、2 秒ごとに区切って（前後 0.1 秒の余白つき）走らせ、区切りの前に shouldStop を見る。
// 止めたら空を返す。
// Harvest のときは YIN も求め、Harvest が取りこぼした有声の区間を YIN で補う（fillMissedVoicing。2026-12-15）
std::vector<float> trackPitch(PitchMethod method, const float* x, int n, double fs, double framePeriodSec, double f0Floor,
                              double f0Ceil, const std::function<bool()>& shouldStop = {});

int pitchFrameCount(int n, double fs, double framePeriodSec);

// Harvest が無声（0）にした刻みのうち、YIN が minRun 刻み以上続けて有声と言う所（その続きの中で Harvest がずっと無声の所）だけ、
// YIN の F0 を入れる。Harvest の有声の刻みは変えない。
// 理由：短く高い声（0.22 秒・約 600 Hz の「ポ」）を Harvest は前後に無音を足しても全部無声にした（2026-12-15 の指摘）。
// YIN のしきい値（0.15）は厳しめなので、続きの長さで一瞬の誤りを除けば足りる（PitchSculpt の調査の「最短の長さ」と同じ考え方）
void fillMissedVoicing(std::vector<float>& harvest, const std::vector<float>& yin, int minRun);
} // namespace madizer
