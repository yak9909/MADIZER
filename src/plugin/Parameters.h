#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

// パラメータの ID・範囲・初期値（設計書 2026-12-11-phase1-engine-design.md §3-2）。
// 範囲・刻み・skew は画面のつまみと同じにする（つなぎがつまみの範囲をパラメータのもので置き換えるため）
namespace madizer::params
{
inline constexpr const char* oct = "oct";
inline constexpr const char* sem = "sem";
inline constexpr const char* fin = "fin";
inline constexpr const char* crs = "crs";
inline constexpr const char* vol = "vol";
inline constexpr const char* pan = "pan";
inline constexpr const char* attack = "attack";
inline constexpr const char* decay = "decay";
inline constexpr const char* sustain = "sustain";
inline constexpr const char* release = "release";
inline constexpr const char* attackCurve = "attackcurve";
inline constexpr const char* decayCurve = "decaycurve";
inline constexpr const char* releaseCurve = "releasecurve";
inline constexpr const char* bendUp = "bendup";
inline constexpr const char* bendDown = "benddown";
inline constexpr const char* master = "master";
inline constexpr const char* voices = "voices";
// ユニゾン（05 §3.8、M3）：ボイス数・デチューン・広がり・開始位置のばらつき
inline constexpr const char* unison = "unison";
inline constexpr const char* detune = "detune";
inline constexpr const char* spread = "spread";
inline constexpr const char* randomStart = "randstart";
inline constexpr const char* stretch = "stretch";   // リサンプル再生のタイムストレッチ（オン・オフ。2026-12-12）
inline constexpr const char* blend = "blend";   // 中央と脇のボイスの大きさの割合（%。2026-12-12、Vital・Serum の Blend）
// 再生方式とフォルマント（05 §3.5・§3.6、M4）
inline constexpr const char* playback = "playback";        // Resample・PSOLA・Resynth・Wavetable
inline constexpr const char* speed = "speed";              // PSOLA・再合成の長さの速さ（%）
inline constexpr const char* formantKeep = "keep";         // フォルマントを保つ割合（%）
inline constexpr const char* formantShift = "shift";       // フォルマントを動かす半音
inline const juce::StringArray playbackNames { "Resample", "PSOLA", "Resynth", "Wavetable" };
inline constexpr const char* wave = "wave";     // 波形テーブルの元：素材・内蔵波形（D-014）
inline constexpr const char* frame = "frame";   // 波形テーブルの位置（%）
inline constexpr const char* scan = "scan";     // 再合成で読み始める位置（%）
inline constexpr const char* resynthHarmonics = "resharm";   // 再合成で鳴らす倍音の数（1〜512。2026-12-12 夜）
inline constexpr const char* resynthNoise = "resnoise";       // 再合成の倍音でない残りの大きさ（%）
inline const juce::StringArray waveNames { "Sample", "Sine", "Saw", "Square", "Triangle", "Pulse" };
// グラニュラー（リサンプル再生。2026-12-12、設計書 2026-12-12-granular-design.md）
inline constexpr const char* grain = "grain";                 // オン・オフ
inline constexpr const char* grainSize = "grainsize";         // 粒の長さ（ms）
inline constexpr const char* grainDensity = "graindensity";   // 粒の数（粒/秒）
inline constexpr const char* grainSpray = "grainspray";       // 読み始めのばらつき（±ms）
inline constexpr const char* grainPitch = "grainpitch";       // 高さのばらつき（±セント）
inline constexpr const char* grainPan = "grainpan";           // 左右のばらつき（%）
inline constexpr const char* grainSync = "grainsync";         // 一定の間隔（オン）か乱数の間隔（オフ）
// GRAIN の PERIOD（1 周期の粒。2026-12-12 夜。core/PeriodGrain）
inline constexpr const char* grainPeriod = "grainperiod";     // PERIOD（オン）か CLOUD（オフ）
inline constexpr const char* grainRandom = "grainrandom";     // 次の粒の歩幅（%）
inline constexpr const char* grainMelt = "grainmelt";         // 前の波形に溶け込む時間（ms）
inline constexpr const char* grainBreath = "grainbreath";     // 息（倍音でない残り）の大きさ（%）
inline constexpr const char* grainHuman = "grainhuman";       // 負：ならす、正：揺れを足す（%）
inline constexpr const char* grainSeam = "grainseam";         // 周期を端から端に並べる（オン）か窓で重ねる（オフ）
inline constexpr const char* grainSeamWidth = "grainseamw";   // 周期の終わりを曲げる長さ（周期の %）
inline constexpr const char* grainLayers = "grainlayers";     // 粒の流れの数（1〜4）
inline constexpr const char* grainWidth = "grainwidth";       // 流れの左右の広がり（%）

// MACRO 1〜8（D-045、M5。0〜100 %）。ID は "macro1"〜"macro8"
inline juce::String macroId(int index) { return "macro" + juce::String(index + 1); }

// レイヤー（D-037、M6）。レイヤーごとのパラメータの ID：レイヤー 1 は上の ID のまま、2〜4 は "_2"〜"_4" を付ける
inline constexpr int numLayers = 4;
inline juce::String layerId(const char* base, int layer) { return layer == 0 ? juce::String(base) : juce::String(base) + "_" + juce::String(layer + 1); }
inline juce::String layerOnId(int layer) { return "layeron" + juce::String(layer + 1); }   // オンオフ。レイヤー 1 だけ初期でオン
// レイヤーごとに持つパラメータ（この順に ID を作る）
inline const std::array<const char*, 37> layerParams { oct, sem, fin, crs, vol, pan, unison, detune, spread, randomStart,
                                                        playback, speed, formantKeep, formantShift, wave, frame, scan, blend,
                                                        stretch, grain, grainSize, grainDensity, grainSpray, grainPitch, grainPan,
                                                        grainSync, resynthHarmonics, resynthNoise, grainPeriod, grainRandom, grainMelt,
                                                        grainBreath, grainHuman, grainSeam, grainSeamWidth, grainLayers, grainWidth };

inline constexpr std::array<int, 7> voiceChoices { 1, 2, 4, 8, 16, 32, 64 };
inline constexpr int defaultVoiceChoice = 4;   // 16 V

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
} // namespace madizer::params
