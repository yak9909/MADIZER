#pragma once

#include "core/Adsr.h"
#include "core/Material.h"

#include <cstdint>

namespace madizer
{
// リサンプル再生のボイス 1 つ（05）。素材の頭から最後まで 1 回鳴らす（段階 1 ではループしない）。
// 読み出しの位置は 1 出力サンプルごとに ratio だけ進め、4 点のエルミート補間で読む。素材の外は 0。
// 音量は ベロシティ × ENV × 左右の倍率（setGain）。素材がモノラルなら左右に同じ値を足す。
// MaterialPtr はボイスが持ち、止まっても手放さない（オーディオスレッドで解放させないため。素材プールの退避と合わせる）
class SamplerVoice
{
public:
    void setSampleRate(double hostSampleRate);
    void noteOn(int midiNote, float velocity, MaterialPtr material, double ratio, const AdsrSettings& env, std::uint64_t order);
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
    float velocity = 1.0f;
    int midiNote = -1;
    std::uint64_t startOrder = 0;
    bool active = false;
};
} // namespace madizer
