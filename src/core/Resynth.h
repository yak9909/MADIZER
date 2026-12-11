#pragma once

#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

namespace madizer
{
// 再合成（05 §3.6。M4）。読む位置の解析（F0 と CheapTrick の包絡）から倍音を足し合わせる。
// 倍音 k の大きさは包絡の (k × 出す高さ ÷ formantFactor) の値（formantFactor 1 でフォルマントを保つ）。
// 全体の大きさは解析の音量（RMS）にそろえる。倍音は 512 まで、ナイキスト周波数の下まで（D-083）。
// 無声の所は元の音をそのまま読む。倍音の高さと大きさは 64 サンプルごとに決め直し、その間は回転で位相を進める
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

    static constexpr int maxHarmonics = 512, blockSize = 64;
    std::vector<double> re, im, stepRe, stepIm;   // 倍音ごとの位相（複素数）と、1 サンプルの回転
    std::vector<float> amplitude, target;
    int harmonics = 0, counter = 0;
    bool voiced = false;
};
} // namespace madizer
