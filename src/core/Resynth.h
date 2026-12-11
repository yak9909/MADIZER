#pragma once

#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

namespace madizer
{
// 再合成（05 §3.6。M4）。読む位置の解析（F0 と CheapTrick の包絡）から倍音の大きさを決め、
// 512 サンプル（約 12 ms）ごとに 1 周期ぶんの波形（2048 サンプル）を逆 FFT で作り、前の波形と混ぜながら読む
// （倍音を 1 本ずつ回すと、低い声・ユニゾンで実時間に間に合わなかった。2026-12-11 のベンチ）。
// 倍音 k の大きさは包絡の (k × 出す高さ ÷ formantFactor) の値（formantFactor 1 でフォルマントを保つ）。
// 全体の大きさは解析の音量（RMS）にそろえる。倍音は 512 まで、ナイキスト周波数の下まで（D-083）。
// 無声の所は元の音をそのまま読む
class Resynth
{
public:
    void prepare();   // 確保（メッセージスレッドで 1 回）
    void reset();

    struct Source
    {
        const juce::AudioBuffer<float>* audio = nullptr;
        const Analysis* analysis = nullptr;
        double hostRate = 44100.0;
    };

    float next(const Source& source, double sourcePosition, double pitchScale, double formantFactor);

private:
    void update(const Source& source, double sourcePosition, double pitchScale, double formantFactor);

    static constexpr int maxHarmonics = 512, blockSize = 512, tableSize = 2048;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::array<std::vector<float>, 2> tables;   // 前の周期と今の周期
    std::vector<float> work;
    int current = 0, counter = 0;
    double phase = 0.0, frequency = 0.0;
    bool voiced = false, previousVoiced = false;
};
} // namespace madizer
