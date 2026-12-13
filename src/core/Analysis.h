#pragma once

#include "core/HarmonicModel.h"
#include "core/PitchTracking.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace madizer
{
// 解析の設定（02、設計書 2026-12-11-phase2-analysis-design.md §3-4）。
// 裏のスレッドでは、先に YIN で全部を解析して出し、そのあと Harvest でピッチを求め直す（refinePitch。設計書 §6）
struct AnalysisSettings
{
    PitchMethod pitch = PitchMethod::yin;
    double framePeriodSec = 0.005, f0Floor = 50.0, f0Ceil = 1100.0;
};

// 発音の頭の候補（02 §3.1）。強さは 0〜1（一番強いものが 1）。感度（04）は強さのしきい値として使う
struct Onset
{
    int sample = 0;
    float strength = 0.0f;
};

// 素材 1 つの解析データ（02 §3.1）。左右を混ぜたモノラルの音に対して計算する（D-084）。作ったあとは変えない
struct Analysis
{
    double sampleRate = 44100.0, framePeriodSec = 0.005;
    int numSamples = 0;
    // 解析した素材の版（Material::version。−1 は不明＝テストなどで直接作った解析）。PRE（D-110）は長さを変えずに音を変えるので、
    // ボイスは長さではなくこの版で、解析が今の素材のものかを見分ける
    int materialVersion = -1;
    PitchMethod pitchMethod = PitchMethod::yin;   // F0 をどの方式で求めたか
    std::vector<float> mono;          // 左右の平均
    std::vector<float> f0;            // 刻みごとの F0（Hz。無声は 0）。刻み i の中心は i × framePeriodSec 秒
    std::vector<float> loudnessDb;    // 刻みごとの RMS（dB。下限 −120）
    std::vector<Onset> onsets;        // 位置の順
    std::vector<int> pitchMarks;      // 周期の位置（サンプル位置の順）。有声の所だけ
    std::vector<double> pitchMarkTimes;   // 同じ周期の位置を小数のサンプル位置で（山の放物線の頂点。PSOLA が使う。2026-12-12）
    int envelopeBins = 0;             // スペクトル包絡の点の数（0 なら包絡なし。素材が短すぎるとき）
    std::vector<float> envelopeDb;    // 刻み × envelopeBins（dB）
    HarmonicModelPtr harmonic;        // 再合成の倍音と残り（素材の音から作る。なければ再合成は元の音を鳴らす。2026-12-12 夜）

    int frameCount() const { return (int) f0.size(); }
    int frameAt(int sample) const;    // サンプル位置に一番近い刻み（範囲に収める）
    float f0At(int sample) const;
    const float* envelopeFrame(int frame) const;   // 包絡がなければ nullptr
};

using AnalysisPtr = std::shared_ptr<const Analysis>;

// 解析する。段の間で shouldStop を見て、止めたら nullptr
AnalysisPtr analyse(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisSettings& settings,
                    const std::function<bool()>& shouldStop = {});

// ピッチ（settings.pitch）と周期の位置だけを求める（音量・発音の頭・包絡・倍音のモデルは作らない）。
// Pitch Flatten（D-111）がその場の音を測るのに使う。止めたら nullptr
AnalysisPtr analysePitchMarks(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisSettings& settings,
                              const std::function<bool()>& shouldStop = {});

// ピッチを method で求め直し、ピッチに頼る部分（周期の位置・包絡・再合成のモデル）を作り直した写しを返す。
// 音量と発音の頭はそのまま使う。audio を渡すと、再合成の残りを素材のチャンネルごとに作る（渡さなければモノラルの音から）。止めたら nullptr
AnalysisPtr refinePitch(const Analysis& quick, PitchMethod method, const AnalysisSettings& settings,
                        const std::function<bool()>& shouldStop = {}, const juce::AudioBuffer<float>* audio = nullptr);

// 範囲 [from, to) の代表ピッチ（有声の刻みの F0 の中央値。Hz）。有声がなければ 0（02 §3.1）
float representativePitch(const Analysis& a, int from, int to);
} // namespace madizer
