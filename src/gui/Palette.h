#pragma once

#include <juce_graphics/juce_graphics.h>

// 配色（D-060）。値は docs/design/gui-references/reference-1.png から取り出したもの（10 §3.4）。
namespace madizer::gui::palette
{
inline const juce::Colour background  { 0xff0d0e11 }; // 一番奥の背景
inline const juce::Colour panel       { 0xff1d1e21 }; // パネル
inline const juce::Colour raised      { 0xff222329 }; // 浮いた部分（ボタンなど）
inline const juce::Colour outline     { 0xff35353b }; // 枠線
inline const juce::Colour text        { 0xffd0d0d0 }; // 文字
inline const juce::Colour selection   { 0xff3b2f5f }; // 選択中の背景
inline const juce::Colour tabSelected { 0xff382372 }; // 選択中のタブ
inline const juce::Colour accent      { 0xff9170ee }; // アクセント
inline const juce::Colour line        { 0xffa17ffb }; // 線（波形・エンベロープ）

// モジュレーションの輪と、ソースの取っ手の色（10 §3.4。紫の値の弧と見分けるため、紫から離した青にする）
inline const juce::Colour modulation  { 0xff62c6f2 };

// 上の色から作る補助の色
inline juce::Colour textDim()   { return text.withAlpha(0.55f); }
inline juce::Colour knobBody()  { return raised; }
// ニューモーフィズム（D-061）：窓の背景はパネルより少しだけ暗くし、影と光の両方が見えるようにする
inline juce::Colour window()    { return background.interpolatedWith(panel, 0.72f); }
inline juce::Colour well()      { return background; }                         // へこんだ面（グラフ、溝）
inline juce::Colour shadow()    { return juce::Colours::black.withAlpha(0.62f); }
inline juce::Colour light()     { return juce::Colours::white.withAlpha(0.055f); }
} // namespace madizer::gui::palette
