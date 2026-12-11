#pragma once

#include "core/Adsr.h"
#include "core/Material.h"

#include <cstdint>

namespace madizer
{
// 鳴らす範囲（素材のサンプル位置）。段階 2 の終わりに足した試聴用の最小の形：選んでいるスライスを開始位置から鳴らし、
// ループがあれば loopStart〜loopEnd をくり返す（つなぎ目は均さない。候補のつなぎ目をそのまま聞くため）。
// 本番のリージョン・キーの割り当て・Gate / Trigger は段階 3（04）で作る
struct PlaySpan
{
    juce::int64 start = 0, end = 0;   // end が 0 以下なら素材の最後まで
    juce::int64 playStart = 0;
    juce::int64 loopStart = 0, loopEnd = 0;
    bool loop = false;
    bool exitLoopOnRelease = false;   // 離したらループを抜けて最後まで鳴らす（D-028 の「離したら抜ける」）
    bool operator==(const PlaySpan&) const = default;
};

// リサンプル再生のボイス 1 つ（05）。PlaySpan の開始位置から鳴らし、ループがあればくり返し、範囲の終わりで止まる。
// 読み出しの位置は 1 出力サンプルごとに ratio だけ進め、4 点のエルミート補間で読む。素材の外は 0。
// 音量は ベロシティ × ENV × 左右の倍率（setGain）。素材がモノラルなら左右に同じ値を足す。
// MaterialPtr はボイスが持ち、止まっても手放さない（オーディオスレッドで解放させないため。素材プールの退避と合わせる）
class SamplerVoice
{
public:
    void setSampleRate(double hostSampleRate);
    void noteOn(int midiNote, float velocity, MaterialPtr material, double ratio, const AdsrSettings& env, std::uint64_t order,
                const PlaySpan& span = {});
    void noteOff();
    void kill();
    void setRatio(double newRatio) { ratio = newRatio; }
    void setEnvelope(const AdsrSettings& env) { adsr.setSettings(env); }
    void setGain(float linearLeft, float linearRight);   // ブロックの中でなめらかに変える（20 ms）
    bool isActive() const { return active; }
    bool isReleasing() const { return adsr.stage() == Adsr::Stage::Release; }
    int note() const { return midiNote; }
    double materialSampleRate() const { return material != nullptr ? material->sampleRate : hostRate; }
    std::uint64_t order() const { return startOrder; }
    void renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples);

private:
    float readChannel(int channel, double pos) const;

    MaterialPtr material;
    Adsr adsr;
    juce::SmoothedValue<float> gainLeft { 1.0f }, gainRight { 1.0f };
    double hostRate = 44100.0;
    double position = 0.0, ratio = 1.0;
    double endPosition = 0.0, loopStart = 0.0, loopEnd = 0.0;   // 素材の長さに収めたもの
    bool looping = false, exitLoopOnRelease = false, beforeLoopEnd = false;
    float velocity = 1.0f;
    int midiNote = -1;
    std::uint64_t startOrder = 0;
    bool active = false;
};
} // namespace madizer
