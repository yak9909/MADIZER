#pragma once

#include "core/Pitch.h"
#include "core/SamplerVoice.h"

#include <array>
#include <atomic>

namespace madizer
{
// レイヤーの音量と PAN（D-037。段階 1 ではレイヤー 1 だけ）
struct LayerMix
{
    float volumeDb = 0.0f;
    float pan = 0.0f;   // -100〜100
};

// 等パワーの PAN（中央で左右とも 1 倍）と音量から、左右の倍率を決める
std::pair<float, float> layerGains(const LayerMix& mix);

// MIDI → ボイスの割り当て → 出力（05 §3.4）。ポリだけ（ボイスモードは段階 3 以降）
class Engine
{
public:
    static constexpr int kMaxVoices = 64;

    void prepare(double hostSampleRate, int maxBlockSize);
    void setMaterial(MaterialPtr material);   // メッセージスレッドから
    MaterialPtr getMaterial() const { return currentMaterial.load(); }
    // 次に鳴らし始めるノートの範囲とループ（メッセージスレッドから。鳴っているノートは変えない）
    void setPlaySpan(const PlaySpan& span);
    // 切り取り窓の試聴（メッセージスレッドから）：今の素材の元の音声の [from, to) を、元の高さで 1 回鳴らす
    void startPreview(juce::int64 from, juce::int64 to);
    void stopPreview() { previewOn = false; }
    bool isPreviewing() const { return previewOn; }

    // 以下はオーディオスレッドから（processBlock の先頭）
    void setPitchSettings(const PitchSettings& s) { pitch = s; }
    void setAdsrSettings(const AdsrSettings& s) { adsr = s; }
    void setMaxVoices(int n);
    void setLayerMix(const LayerMix& mix) { layerMix = mix; }
    void setMasterGainDb(float db);

    void process(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi);   // out を消してから描く
    int activeVoiceCount() const;

private:
    void handle(const juce::MidiMessage& m);
    void noteOn(int note, float velocity);
    void noteOff(int note);
    void updateVoices();   // 鳴っているボイスの高さ・ENV・左右の倍率を今の設定に合わせる
    void retune();
    void render(juce::AudioBuffer<float>& out, int start, int count);

    std::array<SamplerVoice, kMaxVoices> voices;
    std::atomic<std::shared_ptr<const Material>> currentMaterial;
    std::atomic<juce::int64> spanStart { 0 }, spanEnd { 0 }, spanPlayStart { 0 }, spanLoopStart { 0 }, spanLoopEnd { 0 };
    std::atomic<bool> spanLoop { false }, spanExitOnRelease { false };

    void renderPreview(juce::AudioBuffer<float>& out);
    std::atomic<bool> previewOn { false };
    std::atomic<int> previewRequest { 0 };
    std::atomic<juce::int64> previewFrom { 0 }, previewTo { 0 };
    int previewSeen = 0;            // 以下はオーディオスレッドだけ
    double previewPosition = 0.0;
    juce::int64 previewEnd = 0;
    MaterialPtr previewMaterial;
    PitchSettings pitch;
    AdsrSettings adsr;
    LayerMix layerMix;
    juce::SmoothedValue<float> masterGain { 1.0f };
    double hostRate = 44100.0;
    float pitchBend = 0.0f;
    int maxVoices = 16;
    std::uint64_t nextOrder = 1;
};
} // namespace madizer
