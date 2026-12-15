#pragma once

#include "core/HarmonicModel.h"

#include <juce_core/juce_core.h>

#include <memory>

// Lab のループの案「揺らぎテンプレート」（2026-12-15。ユーザーの指示「調べた資料を参考に、ループの案を作って」）。
// 調べ：~/research/voice-loop-sustain/（詳細レポート digest.html）。学んだ考え方は 2 つ：
// - Bonada 2008 の博士論文：声の値を「ゆっくり動く平均」と「そこからの揺らぎ」に分け、揺らぎのテンプレートを、
//   ループの始まりと終わりを毎回ランダムにして続けてループする（止めたままだとロボットのように聞こえる）。
// - Quatieri ら：高さのなめらかな成分と速い揺らぎを分けて別々に扱う（まとめて伸ばすと遅すぎる震えになる）。
// 値はどれも仮（D-100。聞き比べてから決める）
namespace lab
{
// ループの範囲 [loopStart, loopEnd)（素材のサンプル）の中で、倍音の大きさ（全体の音量）と F0 のゆっくりした変化
// （trendSeconds の移動平均）を、範囲全体の平均にそろえたモデルの写しを作る。細かい揺らぎ（移動平均からの差）は残す。
// 範囲の頭から rampSeconds かけてそろえ始める（入る所で飛ばないように）。残り（residual）も同じ音量の補正をかける
std::shared_ptr<const madizer::HarmonicModel> flattenSlowTrend(const madizer::HarmonicModel& m, double loopStart, double loopEnd,
                                                                double trendSeconds, double rampSeconds = 0.1);

// ランダムな区間をつないで読む位置。最初は start からループの終わりまで、そのあとはループの範囲の中から、
// 長さ [minLength, ループの長さ] と始まりを乱数で選んだ区間を次々に読む。区間の終わりの fade 手前から、
// 次の区間の頭の手前を混ぜる相手として返す（weight は 0→1）
class RandomSegments
{
public:
    RandomSegments(double start, double loopStart, double loopEnd, double minLength, double fade, juce::uint32 seed = 0x5eed);
    // 今のサンプルの位置と、混ぜる相手の位置・重みを返して、advance だけ進む
    void next(double advance, double& position, double& blendPosition, float& blendWeight);

private:
    void pickNext();
    double loopStart, loopEnd, minLength, fade;
    double position, segmentEnd, nextStart = 0.0, nextEnd = 0.0;
    juce::Random random;
};
} // namespace lab
