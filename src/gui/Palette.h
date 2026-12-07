#pragma once

#include <juce_graphics/juce_graphics.h>

// 配色（D-068）。値は docs/design/gui-references/reference-4.png から取り出したもの（10 §3.4）。
// 黒に近い背景に、青みのある銀色を差し色にする。以前の紫（D-060。reference-1）は取り消し。
namespace madizer::gui::palette
{
inline const juce::Colour background  { 0xff0b0c0f }; // 一番奥の背景（窓の左端）
inline const juce::Colour panel       { 0xff0f1013 }; // パネルの中（ENV の欄）
inline const juce::Colour raised      { 0xff131519 }; // 見出し・ボタン・ドロップダウンの面
inline const juce::Colour outline     { 0xff1e1f23 }; // パネルの縁
inline const juce::Colour text        { 0xffb9bccc }; // 文字
inline const juce::Colour selection   { 0xff393c4c }; // 選択中の行（左のページの一覧）
inline const juce::Colour tabSelected { 0xff999db4 }; // 選択中のタブ（銀色の面に暗い文字）
inline const juce::Colour accent      { 0xff999db4 }; // 差し色（選択中のタブと同じ銀色）
inline const juce::Colour line        { 0xffd6d9ec }; // 線（波形・エンベロープ・LFO）。白く光る線
inline const juce::Colour knobRing    { 0xff818399 }; // つまみの値の輪
inline const juce::Colour whiteKey    { 0xff898aa1 }; // 白鍵（下に向かって暗くなる）

// モジュレーションの輪と、ソースの取っ手の色（銀色の値の輪と見分けるため、青にする）
inline const juce::Colour modulation  { 0xff62c6f2 };

// 上の色から作る補助の色
inline juce::Colour textDim()    { return text.withAlpha(0.5f); }
inline juce::Colour textOnTab()  { return juce::Colour(0xff0b0c0f); }          // 銀色の面の上の文字
inline juce::Colour window()     { return background; }
inline juce::Colour well()       { return juce::Colour(0xff08090b); }          // グラフの下地
inline juce::Colour edge()       { return outline.brighter(0.35f); }          // 部品の縁（パネルの縁より少し明るい）
inline juce::Colour knobBody()   { return raised; }
} // namespace madizer::gui::palette
