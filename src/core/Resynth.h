#pragma once

#include "core/HarmonicModel.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <vector>

namespace madizer
{
// 再合成（05 §3.6。2026-12-12 夜に作り直し）。HarmonicModel の倍音と残りで鳴らす。
// 倍音：読む位置の刻みとその次の刻みの 1 周期の表（倍音の大きさと位相 θ から逆 FFT で作る）を、刻みの中の割合で混ぜ、
//       基本波の位相 ψ で読む。ψ は「素材の基本波の進み × 高さの倍率」で進む（SPEED で高さは変わらない）。
// 残り：素材の残り（元の音 − 倍音）を、23 ms のハン窓の粒を 4 重に重ねて読む。粒は今の読む位置から、元の速さで読む
//       （SPEED を変えても息・子音の高さは変わらない。SPEED 100% なら、重ねた結果は残りそのもの）。
// 倍音と残りを足すので、SPEED 100%・高さそのまま・HARMONICS が全部・NOISE 100% なら、元の音（Resample と同じ）に戻る
class Resynth
{
public:
    void prepare(double hostRate);   // 確保（メッセージスレッド）
    void reset();

    struct Settings
    {
        double pitchScale = 1.0;      // 鳴らす高さ ÷ 元の高さ
        double formant = 1.0;         // フォルマントを動かす倍率（HarmonicTableBuilder::Params と同じ）
        double sourcePerHost = 1.0;   // 素材のサンプルレート ÷ ホストのサンプルレート
        int harmonics = HarmonicModel::maxHarmonics;
        float noise = 1.0f;           // 残りの大きさ（0〜1）
        // BLUR（2026-12-15。Lab の聞き比べで Additive の BLUR が好評だったため、Resynth にも）：倍音の大きさを、刻みが進むたびに
        // 1 次の平滑でならす（時定数は秒。位相は元のまま）。0 なら今までと同じ作り
        double blurSeconds = 0.0;
        // ループの継ぎ目：blendWeight が 0 より大きいと、倍音を blendPosition の所の倍音と混ぜる（Additive と同じ考え。Lab）
        double blendPosition = 0.0;
        float blendWeight = 0.0f;
        // SPEED 100% でも残りの粒を散らす（元の速さで粒をそろえて元の音に戻す作りを使わない）。
        // 2026-12-15 のユーザーの指摘「SPEED 99% と 100% で違いすぎる。100% で無理やり元の音にしているように聞こえる」。Lab の案。
        // false（初期値）なら今までどおり（D-098：±0 で元の音）
        bool freeResidual = false;
        // 速さのずれに合わせて、粒を散らす量と音量の補正を少しずつ変える（0 なら今までどおり、1% より大きくずれたら全部散らす）。
        // 値は「全部散らすずれ」（0.25 なら SPEED 75% で今と同じ）。2026-12-15：100% でも散らすと音が大きく劣化した
        // （ユーザーの評価）ので、逆に 99% を 100% に近づける案。Lab の案
        double scatterRamp = 0.0;
    };
    // 鳴らし始め（位置を決めたあと）
    void start(const HarmonicModel& m, double position, int direction);
    // 1 サンプル。advance は次のサンプルまでに読む位置が進む量（素材のサンプル、向きを含む）
    void next(const HarmonicModel& m, double position, double advance, const Settings& s, float& left, float& right);

private:
    void ensureTables(const HarmonicModel& m, int frame, const HarmonicTableBuilder::Params& p);
    // BLUR・継ぎ目のときの表：刻み frame の倍音（混ぜてならしたもの）。advanceSmooth なら平滑を 1 刻み進める
    bool buildSmoothed(const HarmonicModel& m, int frame, int blendFrame, const HarmonicTableBuilder::Params& p, const Settings& s,
                       bool advanceSmooth, int hostSamples, float* table);

    HarmonicTableBuilder builder;
    std::array<std::vector<float>, 2> tables;
    std::array<bool, 2> voiced { false, false };
    int frameA = -10;
    HarmonicTableBuilder::Params builtWith;
    int sinceBuild = 0;
    bool smoothPath = false, smoothStarted = false;   // BLUR・継ぎ目の作りで表を作っているか
    int smoothCount = 0;
    std::vector<float> smoothAmp, lastPhase, tmpAmp, tmpPhase, tmpAmpB, tmpPhaseB;
    double psi = 0.0;
    double hostRate = 44100.0;

    static constexpr int grainLength = 1024, grainHop = grainLength / 4, maxGrains = 5;
    struct Grain
    {
        double from = 0.0;   // 読み始めの位置（素材のサンプル）
        int age = -1;        // -1 なら使っていない
        int direction = 1;
    };
    std::array<Grain, maxGrains> grains;
    std::vector<float> window;
    int untilGrain = 0;
    float residualGain = 0.5f, gainCoef = 0.0005f;
    // 高さを変えたときに有声の所の残りを弱める割合（05 §3.5。0・0.5・0.7・0.9 を測り、息を残せる 0.7 にした）
    static constexpr float voicedResidualCut = 0.7f;
    juce::uint32 seed = 0x1234567;
};
} // namespace madizer
