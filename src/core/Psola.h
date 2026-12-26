#pragma once

#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>
#include <vector>

namespace madizer
{
// PSOLA（05 §3.6。M4、2026-12-12 に Praat の TD-PSOLA の形へ作り直した：設計書 2026-12-12-playback-rework-design.md §1-4、
// psola/sources/praat-sound-to-pitch-ppd.md 247-271・372-441）。
// 有声：目標の周期（隣の元のマークまでの間隔 ÷ 高さの倍率）ごとに、読む位置に一番近い元のマーク（周期の位置）を中心に粒を取り出して置く。
// 有声の始まりは元のマークにちょうど粒を置くので、±0・SPEED 100% では元の音に戻る。
// 粒の窓は左右非対称のハン（立ち上がりと立ち下がり）で、左右の幅は目標の周期。ただし元のマークの隣との間隔を超えない
// （Praat の copyBell2）。隣どうしの立ち下がりと立ち上がりが補い合うので、割り算をしなくても大きさがそろう。
// 無声（ピッチがない・近くにマークがない）：8〜12 ms の乱数の間隔の粒を、高さを変えずに置く（Praat と同じ）。
// 高さを変えても長さは変わらない（長さは読む位置の進み方で決まる）。フォルマントは粒を formantFactor 倍に縮めて動かす。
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
        double loopStart = 0.0, loopEnd = 0.0; // Forward loop, exclusive end
    };

    // sourcePosition：今の読む位置。advance：出力 1 サンプルで読む位置が進む量（向きを含む）。
    // pitchScale：高さの倍率。formantFactor：粒を縮める倍率（1 で保つ。2 でフォルマントが 1 オクターブ上）。
    // 粒だけで作る（元の音は混ぜない。Pitch Flatten 用：量がほぼ 0 の所で元の音と行き来させないため。D-111）
    void next(const Source& source, double sourcePosition, double advance, double pitchScale, double formantFactor,
              float& left, float& right);

    // dryLeft・dryRight：呼び出し元が今の位置で読んだ元の音（Resample と同じ読み方。ループの継ぎ目を含む）。
    // 自然な速さ（SPEED 100%・伸び縮みなし）のとき、高さとフォルマントがそのままなら元の音そのもの、無声の所も元の音にする。
    // 粒の音との間は dryFadeSeconds の 1 次の平滑で混ぜる（D-115）
    void next(const Source& source, double sourcePosition, double advance, double pitchScale, double formantFactor,
              float dryLeft, float dryRight, float& left, float& right);

    static constexpr double dryFadeSeconds = 0.005;

    // 無声の扱いの調整（2026-12-15 の指摘「キーを変えると無声と判断された所の音が残る。調整できるように」。聞き比べの Lab で決める）。
    // 初期値は D-115 のまま
    struct Tuning
    {
        // 有声とみなす、一番近い周期の位置までの距離（周期の何倍か）。1 より大きいときは、F0 が 0 の所でも
        // 周期の位置の間隔を周期として使う（声の消え際・周期の位置が抜けた所も粒で高さを変える）
        double reach = 1.0;
        double fadeSeconds = dryFadeSeconds;   // 元の音と粒の音を混ぜる時定数
        // どんな速さでも無声の所に元の音を使う（呼び出し元が、出力と時刻のそろった音を渡すとき。Lab の Shifted）
        bool dryAtAnySpeed = false;
        float unvoicedGain = 1.0f;   // 無声の所の元の音の大きさ（高さ・フォルマントがそのままのときは掛けない）
    };
    Tuning tuning;

    // 試し（2026-12-15。窓を測って比べるため。製品では使わない）：有声の粒を左右対称のハン（半幅 1 周期）にし、
    // √(高さの倍率) の補正をやめ、出力を重みの和（1 未満なら 1）で割る
    bool normalisedWindows = false;

private:
    // 今の読む位置が有声か（F0 があり、一番近い元のマークが 1 周期以内）
    static bool voicedAt(const Source& source, double sourcePosition, double reach);
    // 有声のときの周期（素材のサンプル）。F0 があれば fs ÷ F0、reach が 1 より大きく F0 が 0 なら近くの周期の位置の間隔。無声なら 0
    static double periodNear(const Source& source, double sourcePosition, double reach);
    // centreOut を中心に、左 leftOut・右 rightOut（出力のサンプル数）の窓で、素材の centreSource のまわりを factor 倍の速さで読んで足す
    void addGrain(const Source& source, double centreOut, double leftOut, double rightOut, double centreSource, double factor, float gain);

    // 先に書くのは長くても粒の右半分（元の周期 ÷ 粒を縮める倍率 ≦ 882 ÷ 0.125。無声は 12 ms）なので、16384 で足りる
    static constexpr int ringSize = 1 << 14;
    std::array<std::vector<float>, 2> ring;
    std::vector<float> weights;   // 窓の重みの和（normalisedWindows のときに割る）
    std::int64_t outTime = 0, writtenEnd = -1;
    double nextSynth = 0.0;
    double lastSpacing = 0.0;   // 前の粒との間隔（出力のサンプル数。0 なら鳴らし始め）
    bool lastVoiced = false;    // 前の粒が有声か（有声の始まりで、粒を元の印に合わせる）
    double wet = -1.0;          // 粒の音を混ぜる割合（0 で元の音。負なら鳴らし始めで、目標の値から始める）
    double dryGain = 1.0;       // 元の音に掛ける大きさ（Tuning::unvoicedGain へなめらかに寄せる）
    double previousCentre = 0.0, previousFactor = 0.0;
    juce::Random random { 0x5053 };   // 無声の粒の間隔（種を決めて結果をそろえる）
};
} // namespace madizer
