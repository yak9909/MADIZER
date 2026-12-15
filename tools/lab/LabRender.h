#pragma once

#include "core/AdditiveSynth.h"
#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <memory>

// 聞き比べの Lab（設計書 docs/superpowers/specs/2026-12-15-method-lab-design.md）：方式ごとに範囲全体を書き出す
namespace lab
{
struct Material
{
    juce::AudioBuffer<float> audio;   // 1〜2 チャンネル
    double sampleRate = 44100.0;
    madizer::AnalysisPtr analysis;    // Harvest まで（倍音のモデルつき）
    std::shared_ptr<const madizer::AdditiveSynth::NoiseBands> bands;
};

struct Globals
{
    double semitones = 0.0;   // KEY
    double speed = 1.0;       // SPEED（Resample には効かない。プラグインと同じ）
    double keep = 1.0;        // KEEP（0〜1）
    double shift = 0.0;       // SHIFT（半音）
    double from = 0.0, to = 1.0;   // 範囲（素材の長さに対する割合）
    double pitchScale() const;
    double formant() const;   // プラグインと同じ式：2^((SHIFT + (1 − KEEP)·KEY) / 12)
    bool identity() const;
};

enum class Method
{
    resample,
    stretch,
    psola,
    resynth,
    additive,
    count
};

struct MethodParams
{
    // PSOLA
    int unvoiced = 0;          // 0 Original（製品と同じ）、1 Shifted（STRETCH でキーへ移した音）
    double unvoicedGainDb = 0.0;
    double reach = 1.0;        // 周期の何倍
    double fadeMs = 5.0;
    // Resynth（今）と Additive
    int harmonics = 512;
    double noise = 1.0;        // 0〜2
    // Additive
    int noiseSource = 0;       // 0 Bands、1 Residual
    double blurMs = 0.0;
    int phase = 0;             // 0 Source、1 Random、2 Zero
};

// 書き出す（重い。裏のスレッドで）。cancel が立ったら途中でやめて空を返す
juce::AudioBuffer<float> render(Method method, const Material& m, const Globals& g, const MethodParams& p, double outRate,
                                const std::atomic<bool>& cancel);
} // namespace lab
