#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// 見た目の描き方（10 §3.7、D-068）。reference-4 の形：黒に近い面、細い線の縁、角を斜めに落としたパネル、
// 銀色の平行四辺形のタブ。ぼかした影（DropShadow）は使わない。部品ごとにぼかしを作り直すと描画が重くなるため
// （2026-12-08 の計測で画面全体の描画が 1 回 170 ms かかっていた。原因はニューモーフィズムの影）。
namespace madizer::gui::skin
{
// 操作する部品の面（ボタン、ドロップダウン、つまみの本体）：平らな面と細い縁
void drawRaised(juce::Graphics& g, const juce::Path& shape, juce::Colour surface, float depth = 1.0f);
void drawRaised(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour surface, float depth = 1.0f);

// 下地（グラフ、溝、選んだ行）：暗い面と細い縁
void drawInset(juce::Graphics& g, const juce::Path& shape, juce::Colour well, float depth = 1.0f);
void drawInset(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour well, float depth = 1.0f);

// パネル：左上と右下の角を斜めに落とした形
juce::Path panelShape(juce::Rectangle<float> area);
void drawPanel(juce::Graphics& g, juce::Rectangle<float> area);

// 選んでいるタブ：銀色の平行四辺形
void drawSelectedTab(juce::Graphics& g, juce::Rectangle<float> area);

// 光る線：太く薄い線を下に重ねて光って見せる（ぼかしは使わない）
void strokeGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width = 1.6f);
} // namespace madizer::gui::skin
