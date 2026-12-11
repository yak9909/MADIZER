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
// 止めたら空を返す
std::vector<float> trackPitch(PitchMethod method, const float* x, int n, double fs, double framePeriodSec, double f0Floor,
                              double f0Ceil, const std::function<bool()>& shouldStop = {});

int pitchFrameCount(int n, double fs, double framePeriodSec);
} // namespace madizer
