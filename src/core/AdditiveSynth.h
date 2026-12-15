#pragma once

#include "core/HarmonicModel.h"

#include <array>
#include <complex>
#include <memory>
#include <vector>

namespace madizer
{
// 加算合成の再合成（2026-12-15。聞き比べの Lab の候補「Additive」。設計書 2026-12-15-method-lab-design.md §5）。
// Spinal の SPECT の振る舞い（解析メモはリポジトリの外。D-100：値は写さず自分で決めた）に学んだ形：
// - 倍音：HarmonicModel の刻みごとの倍音の大きさを、読む位置の前後の刻みから混ぜる。倍音 k ごとに発振器（回る複素数）を持ち、
//   出す高さ × k の速さで回し続ける。読む位置は SPEED で進むが、発振器は止まらないので、遅くしても元の音の切れ端をくり返さない。
//   位相は元に合わせない（鳴らし始めだけ Phase で決める）。
// - 倍音でない成分：残り（元の音 − 倍音）を 24 の臨界帯域（Zwicker の境目）のエネルギーにして持ち、
//   白色雑音を同じ帯域の帯域通過に通して、その大きさで鳴らす（元の音の残りは読まない）。
// 確保は prepare と buildNoiseBands だけ
class AdditiveSynth
{
public:
    static constexpr int bands = 24;
    struct NoiseBands
    {
        double hop = 220.5;      // 刻みの間隔（素材のサンプル。HarmonicModel と同じ）
        int frames = 0;
        std::vector<float> rms;  // 刻み × 帯（帯域通過した残りの RMS）
        const float* at(int frame) const { return rms.data() + (size_t) frame * bands; }
    };
    // 残りから帯ごとの大きさを作る（重い。裏のスレッドで）
    static std::shared_ptr<const NoiseBands> buildNoiseBands(const HarmonicModel& m);

    enum class Phase
    {
        source,   // 鳴らし始めの位置の元の位相（k·Φ + θ_k）
        random,
        zero
    };
    struct Settings
    {
        double pitchScale = 1.0;
        double formant = 1.0;         // HarmonicTableBuilder::Params と同じ
        double sourcePerHost = 1.0;
        int harmonics = HarmonicModel::maxHarmonics;
        float noise = 1.0f;           // 倍音でない成分の大きさ（0〜2）
        double blurSeconds = 0.0;     // 倍音の大きさの時間のならし（1 次の平滑の時定数）
        Phase phase = Phase::source;
        // ループの継ぎ目：blendWeight が 0 より大きいと、倍音と雑音の大きさ・F0 を blendPosition の所の値と混ぜる
        // （発振器は回したまま、表だけをループの頭の手前へ移していく。Lab の Spec のループ。2026-12-15）
        double blendPosition = 0.0;
        float blendWeight = 0.0f;
        // 位相のそろえ（2026-12-15。Harmor の再合成の解析に学んだ。~/research/plugin-analysis/harmor-resynth-notes.md）：
        // relativeLock：倍音 k の位相を「k × 基本波の今の位相 ＋ 元の音の θ_k」へ、大きさを決め直すたびにこの割合で寄せる
        //   （Harmor が山に属するビンを山の位相にそろえるのにあたる。声の波形の形を保つ）。
        // absolutePull：基本波の位相を元の音の Φ（読む位置の所）へこの割合で寄せる（高さを変えていないときだけ。
        //   Harmor が立ち上がりのビンを画像の位相へ寄せるのにあたる。呼ぶ側が発音の頭の近くで大きくする）。
        // どちらも速さによらず同じ処理（SPEED 100% だけの特別な道を作らない）
        float relativeLock = 0.0f;
        float absolutePull = 0.0f;
        bool followPhaseSlope = true;   // 基本波の速さを Φ の傾き（瞬時周波数）から取る（false なら刻みの F0 をつなぐ。前の作り）
    };

    void prepare(double hostRate);
    void start(const HarmonicModel& m, double position, const Settings& s);
    // 1 サンプル（モノラル）。position は今の読む位置（素材のサンプル）
    float next(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s);

private:
    void update(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s);
    // position の所の倍音の大きさ（ampOut、ナイキストで切る前）と帯の大きさ（bandOut）。戻り値は F0（無声は 0）
    double targetsAt(const HarmonicModel& m, const NoiseBands* noise, double position, const Settings& s, float* ampOut, float* bandOut);

    static constexpr int block = 32;   // 大きさと速さを決め直す間隔（その間は大きさを直線で変える）
    double hostRate = 44100.0;
    int untilUpdate = 0;
    double lastF0 = 0.0;
    std::vector<std::complex<double>> osc, step;   // 倍音ごとの今の位相と 1 サンプルの回転
    std::vector<float> amp, ampTarget, ampFrom;    // 倍音ごとの大きさ（ならしたもの）、目標、ブロックの頭の値
    std::vector<float> tmpA, tmpB, tmpC, tmpPhase, tmpPhaseB;
    int active = 0;   // 鳴らしている倍音の数
    int blockPos = 0;
    bool started = false;

    struct Biquad
    {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process(float x)
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    std::array<Biquad, bands> filters;
    std::array<float, bands> calib {};          // 単位の白色雑音を通したときの RMS
    std::array<float, bands> gain {}, gainFrom {}, gainTarget {}, gainBlend {};
    juce::uint32 seed = 0x2468ace;
    float white();
};
} // namespace madizer
