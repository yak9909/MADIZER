#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <signalsmith-linear/fft.h>

#include <complex>
#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace madizer
{
struct Analysis;

// 再合成のための「倍音＋残り」のモデル（05 §3.6。2026-12-12 夜の作り直し。research/plugin-analysis.md）。
// Harmor の再合成と同じく、倍音ごとの大きさと位相を元の音から測る（位相を 0 にしない）。Spinal の SPECT と同じく、
// 倍音で表せない残り（息・子音・測りきれなかった分）を「元の音 − 倍音」として持つ。
// 倍音と残りを足すと元の音に戻る（SPEED 100%・高さそのまま・倍音の数と残りが 100% のとき、Resample と同じ音）。
//
// 刻みは解析と同じ（刻み f の中心は f × framePeriodSec 秒）。有声の刻みで、4 周期ぶんをハン窓で切り、
// 1 周期が 2 のべき乗の点になるよう読み直して FFT すると、倍音 k がちょうど 4k 番目の点に来る（窓の中で F0 が一定なら、隣の倍音のもれは 0）。
// 基本波の位相 Φ は刻みの中心で測った値をつなぎ（2π の飛びを直す）、刻みの間は直線で結ぶ。
// 倍音 k の位相は「k × Φ ＋ θ_k」（θ_k は基本波からのずれ。刻みの中心で測った値）。
struct HarmonicModel
{
    double sampleRate = 44100.0, hop = 220.5;   // hop：刻みの間隔（サンプル）
    int numSamples = 0;
    static constexpr int maxHarmonics = 512;   // D-083
    std::vector<float> f0;           // 刻みごと（Hz。倍音を持たない刻みは 0）
    std::vector<int> first;          // 刻み f の倍音は amp・rel の [first[f], first[f + 1])。大きさは刻みの数 + 1
    std::vector<float> amp, rel;     // 倍音 1, 2, … の大きさ（振幅）と θ（ラジアン）
    std::vector<float> logAmp;       // log(大きさ)（高さ・フォルマントを変えるときに対数で結ぶ。再生のたびに log を求めないよう先に）
    std::vector<double> phase;       // 刻みの中心での基本波の位相 Φ（つないだもの）
    juce::AudioBuffer<float> residual;   // 元の音 − 倍音（素材のチャンネルごと）

    int frames() const { return (int) f0.size(); }
    int count(int frame) const { return first[(size_t) frame + 1] - first[(size_t) frame]; }
    // 位置 s（素材のサンプル）を含む刻みの区間 [frame, frame + 1] と、その中の割合
    int frameFor(double s, double& alpha) const;
    double phaseAt(double s) const;   // 基本波の位相 Φ(s)
    double omegaAt(double s) const;   // 1 サンプルあたりの Φ の進み（ラジアン）
};

using HarmonicModelPtr = std::shared_ptr<const HarmonicModel>;

// 解析（F0）と素材の音からモデルを作る。audio が nullptr なら解析のモノラルの音から（残りは 1 チャンネル）。止めたら nullptr
HarmonicModelPtr buildHarmonicModel(const Analysis& analysis, const juce::AudioBuffer<float>* audio,
                                    const std::function<bool()>& shouldStop = {});

// 1 周期の表を作る（モデルを作るときの残りの計算と、ボイスの再生で同じ式を使う）
class HarmonicTableBuilder
{
public:
    static constexpr int tableSize = 2048;   // 倍音は tableSize / 2 − 1 まで（512 なら足りる）
    HarmonicTableBuilder();
    struct Params
    {
        double pitchScale = 1.0;   // 鳴らす高さ ÷ 元の高さ
        double formant = 1.0;      // フォルマントを動かす倍率（1 で元の位置。高さと一緒に動かすなら pitchScale）
        int harmonics = HarmonicModel::maxHarmonics;   // 鳴らす倍音の数の上限
        double nyquistHz = 22050.0;   // 出す側のナイキスト周波数
        // 位相をそろえる位置（GRAIN の PERIOD の粒。2026-12-13）：align なら、倍音 k の位相を「借りる元の倍音 k' の、基本波の位相 alignPhase
        // での位相」（k'·alignPhase + θ_k'）にし、表の頭（位相 0）がその位置の波形になる。高さを変えると k と k' が違うので、
        // Φ で読むと粒ごとに形が変わる（印の Φ がそろっていない）。これで粒どうしが同じ形でつながる
        bool align = false;
        double alignPhase = 0.0;
        bool operator==(const Params& o) const
        {
            return pitchScale == o.pitchScale && formant == o.formant && harmonics == o.harmonics && nyquistHz == o.nyquistHz
                   && align == o.align && alignPhase == o.alignPhase;
        }
    };
    // 刻み frame の 1 周期（table は tableSize）。倍音がなければ 0 で埋めて false
    bool build(const HarmonicModel& m, int frame, const Params& p, float* table);
    // 倍音 k（1〜n）の大きさと位相の並びから 1 周期を作る（partials と同じ形。Resynth の BLUR・ループの継ぎ目。2026-12-15）
    bool buildFrom(const float* amps, const float* phases, int n, float* table);
    // build と同じ式で、倍音 k（1〜返り値）の大きさと位相を出す（read で読んだ値が Σ amps[k−1]·cos(k·φ + phases[k−1]) になる）。
    // 倍音の少ない高い音で、逆 FFT の代わりに直接足すため（GRAIN の PERIOD の粒。2026-12-13）。maxCount は tableSize / 2 あれば足りる
    static int partials(const HarmonicModel& m, int frame, const Params& p, float* amps, float* phases, int maxCount);
    static float read(const float* table, double phase);   // phase はラジアン（4 点のエルミート補間）

private:
    signalsmith::linear::RealFFT<float> fft { tableSize };   // JUCE の内蔵 FFT より速い（2026-12-12 夜の計測で再合成が重かったため）
    std::vector<std::complex<float>> bins;
    float scale = 1.0f;   // 逆 FFT の倍率を、余弦 1 の振幅にそろえる係数（作るときに測る）
    float phaseSign = 1.0f;   // 逆 FFT の向き（e^{+j} なら 1。作るときに測る）
};
} // namespace madizer
