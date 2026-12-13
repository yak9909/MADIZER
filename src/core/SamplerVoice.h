#pragma once

#include "core/Adsr.h"
#include "core/Analysis.h"
#include "core/Material.h"
#include "core/PeriodGrain.h"
#include "core/Psola.h"
#include "core/Resynth.h"
#include "core/Wavetable.h"
#include "core/StretchPool.h"
#include "core/RegionMap.h"

#include <array>
#include <cstdint>

namespace madizer
{
// 再生方式（D-043、05 §3.6。M4）。番号は画面の PLAYBACK の項目の順と同じ
enum class PlaybackMethod
{
    resample = 0,
    psola,
    resynth,
    wavetable
};

// グラニュラー（2026-12-12。設計書 2026-12-12-granular-design.md）。Resample で GRAIN がオンのとき。
// 再生位置は SPEED で進み（高さと別）、そこから SIZE の長さの粒を DENSITY（粒/秒）で作る。SPRAY は粒の読み始めのばらつき（±ms）、
// PITCH は粒ごとの高さのばらつき（±セント）、PAN は粒ごとの左右のばらつき（0〜1）。SYNC なら一定の間隔、オフなら乱数の間隔
struct GrainSettings
{
    bool on = false;
    float sizeMs = 80.0f, density = 25.0f, sprayMs = 0.0f, pitchCents = 0.0f, pan = 0.0f;
    bool sync = false;
    // PERIOD（1 周期の粒。2026-12-12 夜。core/PeriodGrain）。false なら CLOUD（上の SIZE・DENSITY の粒。D-095）
    bool period = true;
    PeriodGrain::Settings periodSettings;
};

// レイヤーの再生のしかた（LAYER の欄）。speed は PSOLA の長さの速さ（1 で元の長さ）。
// formantKeep（0〜1）は高さを変えたときにフォルマントを保つ割合、formantShift はフォルマントを動かす半音
// wave は波形テーブルの元（0：素材、1〜5：内蔵波形）、frame は波形テーブルの位置（0〜1）
struct PlaybackSettings
{
    PlaybackMethod method = PlaybackMethod::resample;
    float speed = 1.0f, formantKeep = 1.0f, formantShift = 0.0f;
    int wave = 0;
    float frame = 0.0f;
    float scan = 0.0f;   // 再合成で読み始める位置（リージョンの長さに対する 0〜1）
    bool stretch = false;   // リサンプル再生でタイムストレッチ（高さと長さを別に。SPEED・フォルマントが効く。2026-12-12）
    GrainSettings grain;    // リサンプル再生のグラニュラー（オンなら STRETCH より先。2026-12-12）
    int harmonics = HarmonicModel::maxHarmonics;   // 再合成で鳴らす倍音の数（2026-12-12 夜。Spinal の SPECT の HARMONICS）
    float noise = 1.0f;  // 再合成の倍音でない残り（息・子音）の大きさ 0〜1（Spinal の SPECT の「倍音でないもの」）
};
// リサンプル再生のボイス 1 つ（05）。リージョンの開始位置から鳴らし、ループがあればくり返し、範囲の終わりで止まる。
// ノートを離したときの動きは 04 §3.4.2 の表（Gate / Trigger とループの抜け方。D-028）、
// Trigger では範囲の終わりでちょうど 0 になるよう逆算してリリースに入る（D-022）。
// 読み出しの位置は 1 出力サンプルごとに ratio だけ進め、4 点のエルミート補間で読む。素材の外は 0。
// 音量は ベロシティ × ENV × 左右の倍率（setGain）。素材がモノラルなら左右に同じ値を足す。
// MaterialPtr はボイスが持ち、止まっても手放さない（オーディオスレッドで解放させないため。素材プールの退避と合わせる）
class SamplerVoice
{
public:
    SamplerVoice()
    {
        psola.prepare();
        periodGrain.prepare();
        resynth.prepare(44100.0);
        for (auto& r : streamRing)
            r.assign((size_t) streamRingSize, 0.0f);
    }
    void setSampleRate(double hostSampleRate);
    // 鳴らし方（ブロックの頭で毎回）。解析がない・素材と合わないときは、PSOLA でもリサンプル再生で鳴らす
    void setPlayback(const PlaybackSettings& s) { playback = s; }
    void setAnalysis(AnalysisPtr a) { analysis = std::move(a); }
    void setWavetable(WavetablePtr w) { wavetable = std::move(w); }
    void setStretch(RegionMapPtr map) { stretchMap = std::move(map); }   // 伸び縮みの印（PSOLA・再合成・タイムストレッチ。D-076）
    // タイムストレッチの置き場（エンジンが持つ）と、鳴らし始めに借りた置き場の番号（noteOn の前に。kill で返す）
    void setStretchPool(StretchPool* pool) { stretchPool = pool; }
    void attachStretchSlot(int slot) { stretchSlot = slot; }
    int stretchSlotIndex() const { return stretchSlot; }
    bool isWaitingForStretch() const { return stretchWaiting; }
    // pitchNote は高さを決めるノート（分けないときは押したノート、分けたときは基準の 60）
    void noteOn(int midiNote, float velocity, MaterialPtr material, double ratio, const AdsrSettings& env, std::uint64_t order,
                const RegionSpec& region = {}, int pitchNote = -1);
    void noteOff();
    void kill();
    void setRatio(double newRatio) { ratio = newRatio; }
    void setEnvelope(const AdsrSettings& env);
    void setGain(float linearLeft, float linearRight);   // ブロックの中でなめらかに変える（20 ms）
    bool isActive() const { return active; }
    bool isReleasing() const { return adsr.stage() == Adsr::Stage::Release; }
    int note() const { return midiNote; }
    void setLayer(int index) { layerIndex = index; }   // どのレイヤーのボイスか（M6。鳴らし始めにエンジンが決める）
    int layer() const { return layerIndex; }
    int pitchNote() const { return pitchNoteNumber; }
    const RegionSpec& region() const { return spec; }
    double materialSampleRate() const { return material != nullptr ? material->sampleRate : hostRate; }
    std::uint64_t order() const { return startOrder; }
    // ノート 1 つ（ユニゾンのボイスの組）の番号。同時発音数はノートで数える（Serum と同じ。2026-12-12 夜）
    void setNoteSerial(std::uint64_t serial) { noteSerialNumber = serial; }
    std::uint64_t noteSerial() const { return noteSerialNumber; }
    // 奪われたボイスは、いきなり止めずに samples かけて消す（プチッと鳴らないように）。エンジンが倍率を掛ける
    void beginFadeOut(int samples) { fadeTotal = fadeLeft = juce::jmax(1, samples); }
    bool isFading() const { return active && fadeLeft > 0; }
    int fadeRemaining() const { return fadeLeft; }
    float fadeGain(int offset) const { return (float) (fadeLeft - offset) / (float) fadeTotal; }
    void advanceFade(int samples)
    {
        fadeLeft -= samples;
        if (fadeLeft <= 0)
            kill();
    }
    void renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples);

    // モジュレーション（M5）。ボイスごとの LFO の位相と、鳴らし始めてからの時間（FADE IN・DELAY）。エンジンが読み書きする
    struct ModState
    {
        std::array<double, 6> lfoPhase {};
        std::array<double, 6> lfoHz {}, lfoFadeMs {}, lfoDelayMs {};   // 変調したあとの LFO の速さと FADE IN・DELAY
        double elapsedSec = 0.0;
        float random = 0.0f;       // ノートごとの乱数（0〜1）
        float unisonPosition = 0.0f;   // ユニゾンの中の位置（-1〜1。1 つなら 0）。DET・SPREAD を掛ける
        float startDraw = 0.0f;        // 開始位置のばらつきの乱数（0〜1）。RAND を掛ける
        int unisonCount = 1;           // 鳴らし始めたときのユニゾンの数
        bool unisonCenter = true;      // 中央の組か（BLEND で大きさが決まる）
    };
    // 鳴らし始めの位置を動かす（範囲に収める。SCAN・RAND の変調。M5）。ループに入るかも決め直す
    void moveStart(double newPosition);
    double regionStartPosition() const { return startPosition; }
    double regionEndPosition() const { return endPosition; }
    ModState& modState() { return mod; }
    float ampLevel() const { return adsr.level(); }
    const Wavetable* getWavetable() const { return wavetable.get(); }   // ENV 1 の今の値（ソース ENV 1）
    // ENV 2〜4（ソース）。鳴らし始めに最初から、ENV 1 がリリースに入るとリリース
    void startModEnvelopes(const std::array<AdsrSettings, 3>& settings)
    {
        for (size_t i = 0; i < modEnvs.size(); ++i)
        {
            modEnvs[i].setSampleRate(hostRate);
            modEnvs[i].reset();
            modEnvs[i].setSettings(settings[i]);
            modEnvs[i].noteOn();
        }
    }
    void setModEnvelopes(const std::array<AdsrSettings, 3>& settings)
    {
        for (size_t i = 0; i < modEnvs.size(); ++i)
            modEnvs[i].setSettings(settings[i]);
    }
    // つなぎが使う ENV だけ進める（使わない ENV の値は使われないので、止めたままでよい）
    void advanceModEnvelopes(int samples, bool env2, bool env3, bool env4)
    {
        const bool used[] { env2, env3, env4 };
        for (size_t i = 0; i < modEnvs.size(); ++i)
            for (int k = 0; used[i] && k < samples && modEnvs[i].isActive(); ++k)
                modEnvs[i].next();
    }
    float modEnvLevel(int index) const { return modEnvs[(size_t) index].level(); }
    float noteVelocity() const { return velocity; }
    // 聞こえている素材の位置。STRETCH は先に読んだぶん（遅れ）を戻す
    double playPosition() const
    {
        if (! usesStretch() || stretchFed == 0)
            return position;
        const std::int64_t heard = stretchFed - stretchLag;
        if (heard <= 0)
            return stretchHistory[0];   // 鳴らし始めの位置（まだ START が聞こえるところまで来ていない）
        if (stretchFed - heard >= (std::int64_t) stretchHistoryStep * (stretchHistorySize - 1))
            return position;            // 覚えている範囲より古い（遅れが極端に長い）
        return stretchHistory[(size_t) ((heard / stretchHistoryStep) % stretchHistorySize)];
    }
    // 鳴っている位置（素材の長さに対する 0〜1。カーソル用）
    double playFraction() const
    {
        const int n = material != nullptr ? material->audio.getNumSamples() : 0;
        return n > 0 ? juce::jlimit(0.0, 1.0, playPosition() / (double) n) : -1.0;
    }
    // 素材と合う解析（解析のソース。なければ nullptr）
    const Analysis* matchingAnalysis() const
    {
        return analysis != nullptr && material != nullptr && analysis->numSamples == material->audio.getNumSamples()
                       && (analysis->materialVersion < 0 || analysis->materialVersion == material->version)
                   ? analysis.get() : nullptr;
    }
    void snapGain()   // 鳴らし始め：左右の倍率を目標の値にそろえる（なめらかにしない）
    {
        gainLeft.setCurrentAndTargetValue(gainLeft.getTargetValue());
        gainRight.setCurrentAndTargetValue(gainRight.getTargetValue());
    }

private:
    float readChannel(int channel, double pos) const;
    // ループのクロスフェード（2026-12-13）を含めて素材を読む（Resample とタイムストレッチの入力）。
    // 前向きのループで [loopEnd − F, loopEnd) にいる間、pos から読む音（出ていく）と pos − ループの長さから読む音（入ってくる）を、
    // 2 つの相関に合わせた曲線で混ぜる。ループを抜けたら入ってくる側を 5 ms で消す
    void readSource(double pos, float& left, float& right);
    bool loopFadeGains(double pos, float& out, float& in) const;   // フェードの中なら true
    void prepareLoopFade();      // フェードの長さと、2 つの音の相関を決める（鳴らし始め）
    void beginLoopFadeExit();    // ループを抜けるとき、フェードの途中なら入ってくる側を消し始める
    double loopFadeLength = 0.0;     // F（素材のサンプル。0 ならフェードしない）
    float loopFadeCorrelation = 1.0f;
    int fadeExitLeft = 0, fadeExitTotal = 1;
    float fadeExitIn = 0.0f, fadeExitOut = 1.0f;
    double fadeExitOffset = 0.0;
    void release();          // ENV のリリースに入る（1 回だけ）
    void advanceLoop();      // 進めたあと、ループ・抜け方・Trigger の決まりを当てはめる

    double stepPerSample() const;   // 出力 1 サンプルで読む位置が進む量（向きを除く）
    // タイムストレッチ（リサンプル再生で STRETCH がオンで、置き場から借りられたとき）。入力は素材を 1 サンプルずつ詰める
    bool usesStretch() const
    {
        return playback.method == PlaybackMethod::resample && playback.stretch && ! playback.grain.on && material != nullptr
               && stretchSlot >= 0;
    }
    // グラニュラー（Resample で GRAIN がオン）。粒はボイスの中の固定の配列に持つ（確保しない）
    // PSOLA・Resynth でも使える（2026-12-13）。波形テーブルでは使えない
    bool usesGrain() const { return playback.method != PlaybackMethod::wavetable && playback.grain.on && material != nullptr; }
    // GRAIN で、粒の元（START からゾーンまでの音・CLOUD の流れ）を PSOLA・Resynth で鳴らす（解析が素材と合うとき）
    bool grainUsesMethod() const { return usesAnalysis() && (playback.method == PlaybackMethod::psola || playback.method == PlaybackMethod::resynth); }
    // PSOLA・Resynth で、素材の position から 1 サンプル鳴らす（advance は向きを含む進み。CLOUD の流れと PERIOD のゾーンまで）
    void methodSample(double advance, double pitchScale, double formant, float& left, float& right);
    // CLOUD の流れ（PSOLA・Resynth）：ボイスが鳴らした音を書いておき、粒はここから読む（出力のサンプルの番号で数える）
    static constexpr int streamRingSize = 1 << 15;
    std::array<std::vector<float>, 2> streamRing;
    std::int64_t streamWritten = 0;
    float readStream(int channel, double at) const;
    void renderGrain(juce::AudioBuffer<float>& out, int startSample, int numSamples);
    // PERIOD（1 周期の粒）：解析（周期の位置）があり素材と合うときだけ。なければ CLOUD で鳴らす
    bool usesPeriodGrain() const { return usesGrain() && playback.grain.period && matchingAnalysis() != nullptr; }
    void renderPeriodGrain(juce::AudioBuffer<float>& out, int startSample, int numSamples);
    PeriodGrain periodGrain;
    bool periodStarted = false;
    bool periodLeadIn = false;       // START からゾーンまで、普通に再生している
    double periodLeadEnd = 0.0;      // 粒に切り替える位置（ゾーンの最初の印）
    int periodCross = 0;             // 普通の再生から粒へ入れ替える残り（出力のサンプル数）
    struct Grain;
    Grain* spawnGrain(int cap);   // 作った粒（上限なら nullptr）
    bool cloudPrimed = false;     // 鳴らし始めの粒を置いた
    struct Grain
    {
        bool active = false;
        double position = 0.0, rate = 1.0;   // 素材の読む位置と、出力 1 サンプルでの進み
        int age = 0, length = 1;             // 出力のサンプル数
        float left = 1.0f, right = 1.0f;     // 左右の倍率（PAN のばらつき）
        float gain = 1.0f;                   // 鳴らし始めの粒だけ、重なりが揃うまでの分を補う
        // ハン窓 0.5 × (1 − cos θ) の cos θ・sin θ を、1 サンプルごとに回して求める（粒ごと・サンプルごとに cos を呼ばない）
        double cosPhase = 1.0, sinPhase = 0.0, cosStep = 1.0, sinStep = 0.0;
    };
public:
    static constexpr int maxGrains = 32;     // ボイス 1 つの粒の上限（ユニゾンでは数で割る）
    int activeGrainCount() const;
    bool isGranular() const { return usesGrain(); }
    void setGrainCap(int cap) { grainCap = juce::jlimit(1, maxGrains, cap); }
    void setGrainBudget(int* budget) { grainBudget = budget; }   // 全体の上限の残り（エンジンが持つ。なければ全体の上限なし）
    void setGrainShare(int share) { grainShare = share; }        // 全体の上限のうち、このボイスの取り分（区切りごとにエンジンが決める）
private:
    std::array<Grain, maxGrains> grains;
    int grainCap = maxGrains;
    int* grainBudget = nullptr;
    int grainShare = maxGrains;
    double nextOnset = 0.0;           // 次の粒までの出力のサンプル数
    bool playheadEnded = false;       // 再生位置が範囲の終わりを過ぎた（新しい粒を作らない）
    juce::Random grainRandom;
    int gatherStretchInput(Stretcher& st, int count);   // 素材から count 個を詰める（ループ・抜け方・Trigger の決まりは advanceLoop）。終わりのあとは 0
    void renderStretch(juce::AudioBuffer<float>& out, int startSample, int numSamples);
    StretchPool* stretchPool = nullptr;
    int stretchSlot = -1;          // 借りている置き場（なければ -1）
    bool stretchWaiting = false;   // 鳴らし始めの計算を裏で待っている（そのあいだ無音で、ENV も進めない）
    bool stretchStarted = false, sourceEnded = false;
    double stretchDebt = 0.0;   // 詰める入力の端数
    // STRETCH の聞こえている位置（2026-12-13 の指摘「再生位置がズレる」）：入力を 64 個ごとに、読んだ位置を覚えておく。
    // 聞こえているのは「渡した入力の数 − 遅れ（startLength）」番目の入力
    static constexpr int stretchHistoryStep = 64, stretchHistorySize = 1024;   // 65536 入力ぶん（48 kHz で 1.4 秒）
    std::array<double, stretchHistorySize> stretchHistory {};
    std::int64_t stretchFed = 0;   // 渡した入力の数
    int stretchLag = 0;            // 遅れ（入力の数）
    int tailLeft = 0;           // 素材が終わってから鳴らす残り（出力の遅れのぶん）

    MaterialPtr material;
    AnalysisPtr analysis;
    WavetablePtr wavetable;
    RegionMapPtr stretchMap;
    double wavePhase = 0.0;
    bool usesWavetable() const { return playback.method == PlaybackMethod::wavetable && wavetable != nullptr; }
    PlaybackSettings playback;
    Psola psola;
    Resynth resynth;
    bool resynthStarted = false;   // 再合成の位相と残りの粒は、最初の描画で今の位置から始める（ユニゾンの moveStart のあと）
    // PSOLA・再合成：解析があり、素材と合うときだけ（なければリサンプル再生）
    bool usesAnalysis() const
    {
        return (playback.method == PlaybackMethod::psola || playback.method == PlaybackMethod::resynth) && analysis != nullptr
               && material != nullptr && analysis->numSamples == material->audio.getNumSamples()
               && (analysis->materialVersion < 0 || analysis->materialVersion == material->version);   // 版も同じ（D-110）
    }
    Adsr adsr;
    AdsrSettings envSettings;
    RegionSpec spec;
    juce::SmoothedValue<float> gainLeft { 1.0f }, gainRight { 1.0f };
    double hostRate = 44100.0;
    double position = 0.0, ratio = 1.0;
    double startPosition = 0.0, endPosition = 0.0, loopStart = 0.0, loopEnd = 0.0;   // 素材の長さに収めたもの
    int direction = 1;            // 往復のループで戻っている間は -1
    bool looping = false;         // ループしている（抜けたら false）
    bool released = false;        // ノートを離した
    bool releaseAtLoop = false;   // Trigger ＋抜けない：頭で離したら、ループに入ったところでリリース
    bool skipLoop = false;        // Trigger ＋離したら抜ける：頭で離したら、ループを飛ばす
    float velocity = 1.0f;
    int midiNote = -1, pitchNoteNumber = -1;
    std::uint64_t startOrder = 0, noteSerialNumber = 0;
    int fadeLeft = 0, fadeTotal = 1;
    bool active = false;
    ModState mod;
    int layerIndex = 0;
    std::array<Adsr, 3> modEnvs;
};
} // namespace madizer
