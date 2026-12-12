#pragma once

#include "core/Modulation.h"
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

// ユニゾン（05 §3.8。2026-12-12 に Vital の作りへ。設計書 2026-12-12-playback-rework-design.md §1-1）。
// ボイスは中央から外へ等間隔の位置（-1〜1）に並び、上下に交互にずらす。detune 1 で一番外が ±100 セント（RANGE 2 半音）。
// blend：中央のボイスと脇のボイスの大きさの割合（Vital：中央 lerp(1, 0.4, blend)、脇 lerp(0.6, 0, (1 − blend)²)。
// 2 乗和で割って全体の大きさをそろえる）。spread（画面は WIDTH）：脇のボイスを交互に左右へ（1 で左右いっぱい）。
// randomStart 1 で開始位置を最大 50 ms 後ろへばらつかせる
struct UnisonSettings
{
    int voices = 1;
    float detune = 0.2f, spread = 0.5f, randomStart = 0.0f;   // 0〜1
    float blend = 0.75f;                                       // 0〜1（Serum の既定 75%）
};
// ユニゾンの 1 ボイスの大きさ（倍率）。count はボイス数、center は中央の組か（奇数なら真ん中の 1 つ、偶数なら一番内側の 2 つ）
float unisonGain(int count, bool center, float blend);
// ユニゾンの 1 ボイスの左右（-1〜1。中央は 0）。position は -1〜1 の位置。低い方から右・左・右…、上半分は下半分の鏡（Serum 2）
float unisonSide(int count, float position);
bool unisonIsCenter(int count, float position);
// ユニゾンの一番外のボイスのずれ（半音）。DET は 0〜1（Serum 2 の Linear：2 × DET^2.5）
float unisonOuterSemitones(float detune);

// 等パワーの PAN（中央で左右とも 1 倍）と音量から、左右の倍率を決める
std::pair<float, float> layerGains(const LayerMix& mix);

// MIDI → ボイスの割り当て → 出力（05 §3.4）。ポリだけ（ボイスモードは段階 3 以降）。
// レイヤーを 4 つ持つ（D-037、M6）。レイヤーごとに素材・解析・波形テーブル（素材から作ったもの）・リージョンの並び・設定を持ち、
// オンのレイヤーがそれぞれ鳴る。layer を省いた呼び出しはレイヤー 1（番号 0）
class Engine
{
public:
    static constexpr int kMaxVoices = 128;   // ボイスの置き場（ユニゾンのボイスも 1 つずつ）。同時発音数（ノートの数）とは別
    static constexpr int numLayers = 4;
    Engine()
    {
        layers[0].enabled = true;
        for (auto& v : voices)
        {
            v.setStretchPool(&stretchPool);
            v.setGrainBudget(&grainBudget);
        }
    }
    // 粒の全体の上限（全ボイスの合計。ノート 1 つの上限 SamplerVoice::maxGrains とは別。CPU の計測で決めた。D-095）
    static constexpr int maxGrainsTotal = 256;

    void prepare(double hostSampleRate, int maxBlockSize);
    void setMaterial(MaterialPtr material, int layer = 0);   // メッセージスレッドから
    MaterialPtr getMaterial(int layer = 0) const { return at(layer).material.load(); }
    // 鳴らすリージョンの並び（メッセージスレッドから。次に鳴らし始めるノートから使う。nullptr なら素材全体）
    void setRegionMap(RegionMapPtr map, int layer = 0) { at(layer).regionMap.store(std::move(map)); }
    RegionMapPtr getRegionMap(int layer = 0) const { return at(layer).regionMap.load(); }
    // 切り取り窓の試聴（メッセージスレッドから）：レイヤーの素材の元の音声の [from, to) を、元の高さで 1 回鳴らす
    void startPreview(juce::int64 from, juce::int64 to, int layer = 0);
    void stopPreview() { previewOn = false; }
    bool isPreviewing() const { return previewOn; }

    // 以下はオーディオスレッドから（processBlock の先頭）
    void setPitchSettings(const PitchSettings& s, int layer = 0) { at(layer).pitch = s; }
    void setAdsrSettings(const AdsrSettings& s) { adsr = s; }   // ENV 1 のセット A（全レイヤーで共通）
    void setMaxVoices(int n);
    // 鳴っている位置（素材の長さに対する 0〜1。鳴っていなければ -1）。レイヤーごとに一番新しいボイス。どのスレッドから読んでもよい
    float playhead(int layer) const { return playheads[(size_t) juce::jlimit(0, numLayers - 1, layer)].load(std::memory_order_relaxed); }
    void setLayerMix(const LayerMix& mix, int layer = 0) { at(layer).mix = mix; }
    void setUnison(const UnisonSettings& u, int layer = 0) { at(layer).unison = u; }
    void setPlayback(const PlaybackSettings& p, int layer = 0) { at(layer).playback = p; }
    void setLayerEnabled(int layer, bool on) { at(layer).enabled = on; }   // 初期はレイヤー 1 だけオン
    // 素材の解析（メッセージスレッドから。PSOLA などが使う。素材を替えるときは先に nullptr にする）
    void setAnalysis(AnalysisPtr a, int layer = 0) { at(layer).analysis.store(std::move(a)); }
    // 波形テーブル（メッセージスレッドから）。slot 0 はレイヤー 1 の素材から作ったもの（setMaterialWavetable と同じ）、1〜5 は内蔵波形（Wavetable.h）
    static constexpr int waveSlots = 6;
    void setWavetable(int slot, WavetablePtr w)
    {
        if (slot <= 0)
            setMaterialWavetable(std::move(w), 0);
        else
            wavetables[(size_t) juce::jmin(waveSlots - 1, slot)].store(std::move(w));
    }
    void setMaterialWavetable(WavetablePtr w, int layer) { at(layer).materialWavetable.store(std::move(w)); }
    void setMasterGainDb(float db) { masterDb = db; }
    // モジュレーション（M5）。つなぎと LFO はメッセージスレッドから（古いものはプロセッサが預かる）、
    // MACRO（0〜1）と DAW のテンポはオーディオスレッドから
    void setModMap(ModMapPtr map) { modMap.store(std::move(map)); }
    ModMapPtr getModMap() const { return modMap.load(); }
    void setMacros(const std::array<float, 8>& values) { macros = values; }
    void setTempo(double bpm) { tempo = bpm; }
    static constexpr int modulationStep = 32;   // この数のサンプルごとに変調の値を求め直す
    // LFO の速さを変調する。Hz ならつまみの範囲（0.01〜40 Hz）の割合、拍に合わせるときは長さの番号（0〜8）の割合で動かす
    static double modulatedLfoHz(const LfoSpec& lfo, float offset, double bpm);

    void process(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi);   // out を消してから描く
    int activeVoiceCount() const;

    // タイムストレッチ（2026-12-12）：同時に鳴らせる STRETCH のボイスは StretchPool::size まで（超えたら一番古いものを奪う）。
    // 鳴らし始めの計算を裏のスレッドで行うには、メッセージスレッドで startStretchWorkers を呼び、
    // オーディオスレッドで setRealtime(true) にする（書き出しのときは false：その場で計算してサンプル単位でそろえる）
    void startStretchWorkers(int threads) { stretchPool.startWorkers(threads); }
    void setRealtime(bool realtime) { stretchPool.setAsync(realtime); }
    int stretchSlotsInUse() const { return stretchPool.inUse(); }
    int fewestGrainsPerGrainVoice() const   // GRAIN で鳴っているボイスのうち、一番少ない粒の数（テスト用。なければ -1）
    {
        int fewest = -1;
        for (auto& v : voices)
            if (v.isActive() && v.isGranular())
                fewest = fewest < 0 ? v.activeGrainCount() : juce::jmin(fewest, v.activeGrainCount());
        return fewest;
    }
    int activeGrainCount() const   // 鳴っている粒の数（テスト・計測用）
    {
        int n = 0;
        for (auto& v : voices)
            n += v.isActive() ? v.activeGrainCount() : 0;
        return n;
    }

private:
    void handle(const juce::MidiMessage& m);
    void noteOn(int note, float velocity);
    void noteOff(int note);
    // 鳴っているボイスの高さ・ENV・左右の倍率・再生のしかたを、今の設定とモジュレーションに合わせる（modulationStep ごと）
    void modulateVoices(int samples);
    // ボイス 1 つ：ソースの値を求めて変調を当てはめる。返すのはつなぐ先ごとの量（0〜1 の割合）
    std::array<float, modTargetCount> modulateVoice(SamplerVoice& v);
    void fillGlobalSources(ModSourceValues& values) const;   // MACRO・演奏情報・Sync の LFO
    ModSourceValues voiceSources(SamplerVoice& v) const;     // ボイスのソースを全部（blockModMap がある時だけ呼ぶ）
    static float lfoGain(double fadeMs, double delayMs, double elapsedSec);   // DELAY のあいだ 0、FADE IN で 1 へ

    static AdsrSettings modulatedEnvelope(AdsrSettings e, int env, const std::array<float, modTargetCount>& offsets);   // env 0〜3
    const AdsrSettings& envelopeFor(const RegionSpec& r) const;   // セット B ならリージョンの並びの値、A なら ENV 1
    void noteOnLayer(int layer, int note, float velocity, PlayMode mode);   // キー割り当てか近い音高
    PlayMode playMode() const;
    void startVoice(int layer, int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote);   // ユニゾンぶん
    void startOneVoice(int layer, int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote,
                       float unisonPosition, float startDraw);   // ユニゾンの中の位置（-1〜1）と開始位置のばらつきの乱数
    void applyMix(SamplerVoice& v, const RegionSpec& r, LayerMix mix) const;   // 左右の倍率（全体の VOL・PAN ＋リージョンの VOL・PAN）
    void sequenceNoteOn(int note, float velocity);

public:
    // 順番の位置（次に鳴らすステップの番号）。画面に出し、画面から動かす（メッセージスレッドから読み書きしてよい）
    int getSequencePosition() const { return sequencePosition.load(); }
    void setSequencePosition(int step) { sequencePosition = juce::jmax(0, step); }
    static constexpr int keySwitchLow = 24, keySwitchHigh = 35;   // C0〜B0：位置を 1〜12 にする

private:
    std::atomic<int> sequencePosition { 0 };
    int lastStep = -1;                      // 以下はオーディオスレッドだけ
    std::int64_t lastStepTime = 0, eventTime = 0, blockTime = 0;
    void render(juce::AudioBuffer<float>& out, int start, int count);

    StretchPool stretchPool;   // voices より前に作り、あとで壊す
    int grainBudget = maxGrainsTotal;   // この区切りで、あといくつ粒を作れるか（オーディオスレッドだけ）
    std::vector<SamplerVoice> voices = std::vector<SamplerVoice>(kMaxVoices);   // 128 個はスタックに置けない大きさなのでヒープに持つ（数は変えない）

    // レイヤー 1 つ（M6）。atomic の 4 つはメッセージスレッドから、ほかはオーディオスレッドから
    struct Layer
    {
        std::atomic<MaterialPtr> material;
        std::atomic<RegionMapPtr> regionMap;
        std::atomic<AnalysisPtr> analysis;
        std::atomic<WavetablePtr> materialWavetable;   // 素材から作った波形テーブル（WAVE が Sample のとき）
        PitchSettings pitch;
        LayerMix mix;
        UnisonSettings unison;
        PlaybackSettings playback;
        bool enabled = false;
        // ブロックの頭で読んだもの（古いものはプロセッサも持っているので、ここで解放は起きない）
        RegionMapPtr blockMap;
        AnalysisPtr blockAnalysis;
        int waveSlot() const { return juce::jlimit(0, waveSlots - 1, playback.wave); }
    };
    std::array<Layer, numLayers> layers;   // コンストラクタでレイヤー 1 だけオンにする
    Layer& at(int layer) { return layers[(size_t) juce::jlimit(0, numLayers - 1, layer)]; }
    const Layer& at(int layer) const { return layers[(size_t) juce::jlimit(0, numLayers - 1, layer)]; }
    WavetablePtr wavetableFor(const Layer& l) const
    {
        return l.waveSlot() == 0 ? l.materialWavetable.load() : wavetables[(size_t) l.waveSlot()].load();
    }

    void renderPreview(juce::AudioBuffer<float>& out);
    std::atomic<bool> previewOn { false };
    std::atomic<int> previewRequest { 0 };
    std::atomic<juce::int64> previewFrom { 0 }, previewTo { 0 };
    std::atomic<int> previewLayer { 0 };
    int previewSeen = 0;            // 以下はオーディオスレッドだけ
    double previewPosition = 0.0;
    juce::int64 previewEnd = 0;
    MaterialPtr previewMaterial;
    AdsrSettings adsr;
    std::array<std::atomic<WavetablePtr>, waveSlots> wavetables;   // 1〜5：内蔵波形（全レイヤーで共通。0 は使わない）
    // 素材がないときに内蔵波形を鳴らすための、無音の 1 サンプルの素材（作るのはメッセージスレッド）
    MaterialPtr silentMaterial = [] {
        auto m = std::make_shared<Material>();
        m->audio.setSize(1, 1);
        m->audio.clear();
        return MaterialPtr(m);
    }();
    juce::Random random;   // オーディオスレッドだけ（開始位置のばらつき）
    juce::SmoothedValue<float> masterGain { 1.0f };
    float masterDb = 0.0f;
    std::atomic<ModMapPtr> modMap;
    ModMapPtr blockModMap;   // ブロックの頭で読んだもの（オーディオスレッドだけ。古いものはプロセッサが預かる）
    std::array<bool, modSourceCount> usedSources {};   // blockModMap のつなぎが使うソース
    std::array<float, 8> macros {};
    double tempo = 120.0;
    float modWheel = 0.0f, aftertouch = 0.0f, noteRandom = 0.0f;
    std::array<double, 6> syncPhase {};   // Sync の LFO の位相（全ボイスで共通）
    ModMap emptyModMap;                     // つなぎがないとき
    double hostRate = 44100.0;
    float pitchBend = 0.0f;
    int maxVoices = 16;   // 同時発音数（ノートの数。ユニゾンのボイスは数えない）
    std::uint64_t nextNoteSerial = 1, currentNoteSerial = 0;
    std::array<std::atomic<float>, numLayers> playheads { -1.0f, -1.0f, -1.0f, -1.0f };
    juce::AudioBuffer<float> fadeScratch;   // 消している途中のボイスを描く場所（prepare で確保）
    static constexpr int stealFadeMs = 5;
    SamplerVoice* claimVoice();             // 空いているボイス（なければ消している途中・一番古いものを止めて渡す）
    void limitNotes(int incomingVoices);    // 同時発音数を超えるなら、一番古いノートを消し始める
    std::uint64_t nextOrder = 1;
};
} // namespace madizer
