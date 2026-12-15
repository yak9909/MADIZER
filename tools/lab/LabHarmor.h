#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>
#include <functional>
#include <vector>

// Lab の「Harmor 式」：Harmor の再合成の振る舞い（~/research/plugin-analysis/harmor-resynth-notes.md）に学んだ形を、
// 自分の言葉と自分の値で作ったもの（D-100）。既存の Resynth・Additive とは別に持つ（2026-12-16 のユーザーの指示：
// 「前のまま残して Harmor 式として新しく作る」）。
// - 解析：素材（左右を混ぜたもの）を刻みごとに FFT し、ビンを間引いた 1 本を部分音 1 本の「行」にする。行ごとに大きさ・位相・
//   瞬時周波数（行の真ん中からのずれ）を持つ。低い所だけ広い窓で測り直す。刻みごとに印（山・山の仲間・立ち上がり・鳴り直し）を付ける。
// - 鳴らす：行ごとに sin の発振器を回し続ける。高さは全部の行の周波数を同じ倍率で動かす。位相は跳ばさず、
//   「次の直しまでに目標の位相へ着く」ように周波数を少し変えて寄せる（立ち上がりは画像の位相へ、山の仲間は山との位相の差を保つ）
namespace lab::harmor
{
struct AnalysisSettings
{
    int fftOrder = 11;            // FFT の大きさ 2^order
    int keepEvery = 4;            // ビンを何本に 1 本残すか（行の間隔 = レート × keepEvery / FFT の大きさ）
    double hopSeconds = 0.006;    // 刻みの間隔（仮。Lab で聞き比べて決める）
    double kaiserBeta = 34.0;     // 窓の鋭さ（大きいほど短い窓＝時間の分解能が高い。仮）
    double lowKaiserBeta = 20.0;  // 低い所だけ測り直す窓（広い窓＝周波数の分解能が高い。仮）
    double lowFraction = 1.0 / 16.0;   // 測り直す低い所（ナイキストまでに対する割合）
    int peakReach = 2;            // 山：左右この行数の中で一番大きい
    double onsetRatio = 2.0;      // 立ち上がり：ならした大きさが前の刻みのこの倍以上
    float onsetFloor = 0.003f;    // 立ち上がりとみなす大きさの下限（振幅。約 −50 dBFS）
    float silence = 0.001f;       // 鳴り直しの「無音」（振幅。−60 dBFS）
};

// 解析した画像（素材の [start, start + 長さ) の範囲）
struct Image
{
    double sampleRate = 44100.0;
    double start = 0.0;   // 刻み 0 の真ん中の素材の位置（サンプル）
    double hop = 256.0;   // 刻みの間隔（素材のサンプル）
    int rows = 0, columns = 0;
    double rowHz = 0.0;   // 行の間隔（Hz）。行 r の真ん中は (r + 1) × rowHz
    // 刻み c・行 r の値は [c * rows + r]
    std::vector<float> amp;       // 振幅（素材の正弦波の振幅にそろえたもの）
    std::vector<float> phase;     // 刻みの真ん中の位相（周の数、0〜1）
    std::vector<float> deviation; // 瞬時周波数の、行の真ん中からのずれ（行の間隔を 1 とした単位）
    // 印：-1 なし、0 以上は山の仲間（山の行の番号）。山・立ち上がり・鳴り直しは下の値
    std::vector<int> mark;
    static constexpr int peak = -2, onset = -3, reonset = -4;
    std::vector<int> onsetCount;  // 刻みごとの立ち上がり・鳴り直しの行の数

    float at(const std::vector<float>& plane, int c, int r) const { return plane[(size_t) c * (size_t) rows + (size_t) r]; }
};

// 素材の [from, to)（サンプル）を解析する。前後は窓の半分だけ余分に読む
Image analyse(const juce::AudioBuffer<float>& audio, double sampleRate, double from, double to, const AnalysisSettings& s,
              const std::atomic<bool>& cancel);

struct PlaySettings
{
    double pitchScale = 1.0;   // 高さの倍率
    double formant = 1.0;      // フォルマントの倍率（pitchScale と同じなら包絡の補正をしない）
    // 位相の直し（Harmor の sharp にあたる）：-1〜+1。大きさが強さ（2 乗して使う）、
    // 負は「立ち上がりだけ」、正は「立ち上がり＋山へのそろえ」
    double sharp = 1.0;
    bool transientLock = true;  // 立ち上がりが多い刻みでは読む位置を元の速さで進める（伸ばしても立ち上がりを伸ばさない）
    int updateSamples = 64;     // 発振器の周波数と位相を直す間隔（出力のサンプル。仮）
    double lockReference = 1.0;    // 山の仲間を山にそろえる重みが最大になる振幅（これより小さいと比例して弱く。2026-12-16 に測って決めた）
    // ループ（素材のサンプル）：ループの範囲で位相を直す重みを 1 から 0 へ下げる（くり返しで同じ位相へ引き戻し続けない）
    bool loop = false;
    double loopStart = 0.0, loopEnd = 0.0;
    // ループの継ぎ目：もう 1 つの読む位置の振幅と周波数をこの重みで混ぜる（ほかの方式の「継ぎ目 ms」と同じ。位相の目標は今の位置のまま）
    double blendPosition = 0.0;
    float blendWeight = 0.0f;
};

// 発振器の束（1 ボイス分）
class Player
{
public:
    void start(const Image& image, double position, double outRate, const PlaySettings& s);
    // 1 サンプル鳴らす。position は素材の読む位置（サンプル）、advance はこのサンプルで進んだ量（素材のサンプル。速さの重みに使う）
    float next(const Image& image, double position, double advance, const PlaySettings& s);

private:
    void update(const Image& image, double position, double advance, const PlaySettings& s);
    void columnValues(const Image& image, double column, const PlaySettings& s);

    double outRate = 44100.0;
    std::vector<double> phase, increment;   // 周の数、1 サンプルの進み
    std::vector<float> amp, ampStep;
    std::vector<double> rotRe, rotIm, zRe, zIm;
    std::vector<float> targetAmp, targetPhase, envelope;
    std::vector<double> baseIncrement;
    std::vector<float> mixAmp, mixPhase;
    std::vector<int> onsetApplied;   // 行ごとに、立ち上がりの位相を合わせた刻み（高さを変えたときは刻みごとに 1 回だけ合わせる）
    std::vector<double> mixIncrement;
    int counter = 0;
    double offset = 0.0;   // 立ち上がりの時間の保ちで足す読む位置のずれ（素材のサンプル）
    double lastPosition = 0.0;
    bool started = false;
};

// 範囲全体を書き出す（Lab 用）。at(i, 読む位置, 継ぎ目の相手の位置, 重み) で出力 i の読む位置を返す
juce::AudioBuffer<float> render(const Image& image, int length, const std::function<void(int, double&, double&, float&)>& at, double outRate,
                                PlaySettings s, const std::atomic<bool>& cancel);
} // namespace lab::harmor
