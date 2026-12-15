#pragma once

#include "core/AdditiveSynth.h"
#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <cmath>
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
    // ループ（押し続けたとき）：読む位置が loopTo に来たら loopFrom へ戻る。holdSeconds の長さだけ書き出す
    bool loop = false;
    double loopFrom = 0.0, loopTo = 1.0;   // 素材の長さに対する割合（範囲の中）
    double holdSeconds = 4.0;
    double waveFade = 0.0;                 // Resample・STRETCH のクロスフェード（ループの長さに対する割合。プラグインの FADE と同じ式、D-103）
    double spectFadeSeconds = 0.03;        // Additive・Resynth の継ぎ目で表を混ぜる長さ（素材の秒）。揺らぎテンプレートではすべての方式の継ぎ目
    // ループのしかた：0 折り返し（今）、1 揺らぎテンプレート（ゆっくりした変化を平均にそろえ、ランダムな区間をつなぐ。LabSustain.h）
    int loopMode = 0;
    double segmentMinSeconds = 0.15;       // ランダムな区間の最短（仮）
    double trendSeconds = 0.2;             // ゆっくりした変化とみなす移動平均の幅（0 でそろえない。仮）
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
    harmor,   // Harmor 式（2026-12-16。LabHarmor.h）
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
    int noiseSource = 1;       // 0 Bands、1 Residual（2026-12-15 のユーザーの評価で Residual を初期値に）
    double blurMs = 0.0;       // Additive と Resynth
    int phase = 0;             // 0 Source、1 Random、2 Zero
    // Resynth：SPEED 100% 付近の残りの扱い。0 なめらかに近づける（案。99% を 100% に近づける）、1 プラグインの今（1% より
    // ずれたら全部散らす）、2 いつも散らす（前の案。100% で大きく劣化した）
    int exactAtNatural = 0;
    double attackMs = 15.0;    // 発音の頭から、倍音でない成分を元の残りにする長さ（0 で使わない。帯域の雑音のときだけ）
    // Harmor 式（値は仮。LabHarmor.h）
    double harmorSharp = 1.0;      // -1〜+1：位相の直しの強さ（2 乗）と、負は立ち上がりだけ・正は立ち上がり＋山へのそろえ
    int harmorKeepEvery = 4;       // ビンを何本に 1 本残すか（4：行の間隔 約 86 Hz、2：約 43 Hz）
    double harmorHopMs = 6.0;      // 刻みの間隔
    bool harmorTransientLock = true;
    int harmorUpdateSamples = 64;  // 発振器を直す間隔
    double harmorLockReference = 1.0;    // 山の仲間をそろえる重みが最大になる振幅（重みは振幅に比例。2026-12-16 に測って決めた）
};

// 出力 i 番目のサンプルで読む素材の位置（ループの折り返しつき）
struct ReadPath
{
    double start = 0.0, advance = 1.0;
    bool loop = false;
    double loopStart = 0.0, loopEnd = 0.0;
    double at(int i) const
    {
        const double u = start + i * advance;
        if (loop && u >= loopEnd && loopEnd > loopStart)
            return loopStart + std::fmod(u - loopStart, loopEnd - loopStart);
        return u;
    }
};

// 出力の i 番目が素材のどこか（画面の再生位置に使う）。method の読む速さで
ReadPath readPathFor(Method method, const Material& m, const Globals& g, double outRate);

// 書き出す（重い。裏のスレッドで）。cancel が立ったら途中でやめて空を返す
juce::AudioBuffer<float> render(Method method, const Material& m, const Globals& g, const MethodParams& p, double outRate,
                                const std::atomic<bool>& cancel);
} // namespace lab
