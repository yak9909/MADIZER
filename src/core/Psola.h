#pragma once

#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>
#include <vector>

namespace madizer
{
// PSOLA（05 §3.6。M4）。読む位置（素材のサンプル）の近くの周期の位置から、2 周期ぶんの粒（ハン窓）を取り出し、
// 「周期 ÷ 高さの倍率」の間隔で重ねて足す。高さを変えても長さは変わらない（長さは読む位置の進み方で決まる）。
// 無声の所（ピッチがない）は 5 ms の粒を、高さを変えずに重ねる。フォルマントは粒を formantFactor 倍に縮めて動かす。
// 出力の 1 サンプルごとに next を呼ぶ。確保は prepare だけ（オーディオスレッドで確保しない）
class Psola
{
public:
    void prepare();   // リングを確保する（メッセージスレッドで 1 回）
    void reset();     // 鳴らし始め（汚れている所だけ消す。オーディオスレッドで呼んでよい）

    struct Source
    {
        const juce::AudioBuffer<float>* audio = nullptr;
        const Analysis* analysis = nullptr;
        double hostPerSource = 1.0;   // ホストのサンプルレート ÷ 素材のサンプルレート
    };

    // sourcePosition：今の読む位置。advance：出力 1 サンプルで読む位置が進む量（向きを含む）。
    // pitchScale：高さの倍率。formantFactor：粒を縮める倍率（1 で保つ。2 でフォルマントが 1 オクターブ上）
    void next(const Source& source, double sourcePosition, double advance, double pitchScale, double formantFactor,
              float& left, float& right);

private:
    void addGrain(const Source& source, double centreOut, double centreSource, double halfSource, double factor, float gain);

    // 先に書くのは長くても粒 1 つ（2 × 周期 ÷ 粒を縮める倍率 ≦ 2 × 882 ÷ 0.125）なので、16384 で足りる
    static constexpr int ringSize = 1 << 14;
    std::array<std::vector<float>, 2> ring;
    std::int64_t outTime = 0, writtenEnd = -1;
    double nextSynth = 0.0;
};
} // namespace madizer
