#pragma once

#include "core/Adsr.h"
#include "core/RegionMap.h"

#include <juce_core/juce_core.h>

#include <array>
#include <memory>
#include <optional>
#include <vector>

// モジュレーション（09。M5）。画面の MATRIX・LFO の欄から作ってプロセッサへ送り、プロセッサが保存する
// （RegionMap と同じく、画面を開いていなくても鳴る）。エンジンは 32 サンプルごとにボイスごとの値を求め、
// つなぐ先のパラメータの 0〜1 の割合に足す（画面の輪 ModMatrix::sweep と同じ空間。10 §3.10）
namespace madizer
{
// ソース（画面の名前は modcatalog::sourceGroups と同じ）
enum class ModSource : int
{
    macro1 = 0, macro8 = 7,
    env1 = 8, env4 = 11,
    lfo1 = 12, lfo6 = 17,
    velocity = 18, note, aftertouch, modWheel, pitchBend, random,
    loudness, pitchDrift, voiced,
    count
};

// つなぐ先。名前（"layer1.fin" など）は modcatalog::targetGroups と同じ。
// レイヤー 2〜4（M6）、GLIDE（ポルタメントがまだない）、FX のつまみ（FX の音がまだない）は対応がなく、無視する。
// LAYER のつまみ（fin〜rand）はレイヤー 1 のもの。レイヤー n は layerTarget(n − 1, つまみ)（M6）。
// ENV n の時間は envFirst + (n − 1) × 4 + (ATTACK・DECAY・SUSTAIN・RELEASE)、LFO n は lfoFirst + (n − 1) × 3 + (RATE・FADE・DELAY)
enum class ModTarget : int
{
    fin = 0, crs, vol, pan, keep, shift, speed, frame, scan, detune, spread, rand, blend,
    grainSize, grainDensity, grainSpray, grainPitch, grainPan,   // グラニュラー（2026-12-12）
    layerLast = 4 * 18 - 1,
    master,
    envFirst, envLast = envFirst + 15,
    lfoFirst, lfoLast = lfoFirst + 17,
    count
};
inline constexpr int layerKnobCount = 18;
inline ModTarget layerTarget(int layer, ModTarget knob) { return (ModTarget) ((int) knob + layer * layerKnobCount); }
inline ModTarget envTarget(int env, int stage) { return (ModTarget) ((int) ModTarget::envFirst + env * 4 + stage); }   // env 0〜3、stage 0〜3
inline ModTarget lfoTarget(int lfo, int knob) { return (ModTarget) ((int) ModTarget::lfoFirst + lfo * 3 + knob); }     // lfo 0〜5、knob 0〜2

inline constexpr int modSourceCount = (int) ModSource::count;
inline constexpr int modTargetCount = (int) ModTarget::count;

// 名前と番号の対応。対応がなければ空
std::optional<ModSource> modSourceFromName(const juce::String& name);
std::optional<ModTarget> modTargetFromName(const juce::String& id);
juce::String modSourceName(ModSource s);
juce::String modTargetId(ModTarget t);

// つなぐ先の値の範囲（パラメータと同じ。Parameters.cpp と突き合わせるテストがある）
juce::NormalisableRange<float> modTargetRange(ModTarget t);

struct ModLinkSpec
{
    ModSource source = ModSource::macro1;
    ModTarget target = ModTarget::fin;
    float amount = 0.5f;   // -1〜1。パラメータの範囲に対する割合
    bool bipolar = false;  // 片側：ソースの 0〜1 をそのまま、両側：-1〜1 にして掛ける
    bool operator==(const ModLinkSpec&) const = default;
};

// LFO 1 つ（09 §3.3）。形は 1 周期を lfoTableSize 等分した値（0〜1）。最後の 1 つは形の終わりの値（Envelope で止まる値）
inline constexpr int lfoTableSize = 256;
struct LfoSpec
{
    enum Mode { trigger = 0, sync, envelope };          // 画面の MODE の順
    enum Timing { hz = 0, tempo, dotted, triplet };      // 画面の速さの決め方の順
    std::array<float, lfoTableSize + 1> table {};
    int mode = trigger, timing = hz;
    float rateHz = 2.0f;
    int division = 5;      // 拍の長さの番号（画面の LfoPanel::divisions と同じ順。5 は 1/4）
    float fadeMs = 0.0f, delayMs = 0.0f;
    LfoSpec();             // 形はサイン
    float valueAt(double phase, bool once) const;   // once（Envelope）なら 1 を越えたら終わりの値
    double frequency(double bpm) const { return frequencyOf(timing, rateHz, division, bpm); }   // 1 秒あたりの周期の数
    static double frequencyOf(int timing, float rateHz, int division, double bpm);
    bool operator==(const LfoSpec&) const = default;
};

double lfoDivisionBeats(int division);   // 拍の長さの番号 → 4 分音符の数（"8 bar" は 32、"1/4" は 1）

struct ModMap
{
    std::vector<ModLinkSpec> links;   // バイパスの行は入れない
    std::array<LfoSpec, 6> lfos;
    // ENV 2〜4（ボイスごと。ノートを押すと最初から、ENV 1 がリリースに入るとリリース）
    std::array<AdsrSettings, 3> envs { AdsrSettings { 0.0f, 0.5f, 0.0f, 0.2f }, AdsrSettings { 0.0f, 0.5f, 0.0f, 0.2f },
                                       AdsrSettings { 0.0f, 0.5f, 0.0f, 0.2f } };
    // ENV 1 のセット B（全レイヤーで共通。M6b）。M6a までの保存にはないので、そのときはレイヤー 1 のリージョンの並びのものを使う
    bool hasEnvB = false;
    AdsrSettings envB;
    // 鳴らし方のモードと順番のステップ列（全体で 1 つ。D-054・D-038、M6c）。M6b までの保存にはないので、そのときはレイヤー 1 の並びのもの
    bool hasPlayMode = false;
    PlayMode mode = PlayMode::keyMap;
    StepList steps;
    bool sequenceToKey = false;   // 順番の高さ（D-112）：false で C3 が元の高さ、true で代表ピッチを押したキーに合わせる
    bool operator==(const ModMap&) const = default;
};

using ModMapPtr = std::shared_ptr<const ModMap>;

juce::var toVar(const ModMap& map);
ModMap modMapFromVar(const juce::var& v);

// ソースの今の値。uni は片側（0〜1）、bi は両側（-1〜1）で使う値。LFO の FADE IN・DELAY はどちらにも掛けてある
struct ModSourceValues
{
    std::array<float, modSourceCount> uni {}, bi {};
    void set(ModSource s, float unipolar)
    {
        uni[(size_t) s] = unipolar;
        bi[(size_t) s] = 2.0f * unipolar - 1.0f;
    }
    void setScaled(ModSource s, float unipolar, float gain)
    {
        uni[(size_t) s] = unipolar * gain;
        bi[(size_t) s] = (2.0f * unipolar - 1.0f) * gain;
    }
};

// つなぐ先ごとに、0〜1 の割合に足す量を集める
std::array<float, modTargetCount> modOffsets(const ModMap& map, const ModSourceValues& values);

// 基準の値（パラメータの単位）に、割合で offset を足した値（範囲に収める）
float modulatedValue(ModTarget t, float base, float offset);
} // namespace madizer
