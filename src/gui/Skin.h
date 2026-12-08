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

// パネル：左上と右下の角を斜めに落とした形。corner は落とす角の大きさ（一覧の行など小さな箱は小さく）
juce::Path panelShape(juce::Rectangle<float> area, float corner = 10.0f);
void drawPanel(juce::Graphics& g, juce::Rectangle<float> area);

// 段の見出し：文字のあとに細い横線を引いて、段を区切る（LAYER・SLICE・PRE の PROCESS で同じ形）
void drawSectionHeading(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area);

// 一覧の行の箱（LAYERS、PRE のチェーン）：パネルと同じく左上と右下を斜めに落とした形。
// 選んだ行は明るい面と、縁全体の光る銀色の線。hovered はカーソルが上にある行（選んでいなければ面を少し明るく）
void drawListRow(juce::Graphics& g, juce::Rectangle<int> row, bool selected, bool hovered = false);

// クリックできるものにカーソルを合わせたときの面の色（明るくする量はここだけで決める。2026-12-09）
juce::Colour hoverLift(juce::Colour surface);

// Linked の印（D-073）：鎖のアイコンと組の数を、area の右端に描く。描かずに残った左側を返す（count が 2 未満なら何も描かない）
juce::Rectangle<int> drawLinkBadge(juce::Graphics& g, juce::Rectangle<int> area, int count, juce::Colour colour);

// 光（グロー）：ぼかしの代わりに、太く薄い線を 4 回重ねる。部品ごとの画像を作らないので軽い
// strokeGlow は線を光らせて描く。fillGlow は形を塗り、周りに光を付ける。
// radius は光の広がりの目安（実際の広がりはその約 1.8 倍）。光は部品の枠で切れるので、小さな部品では小さくする
void strokeGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width = 1.6f, float radius = 6.0f);
void fillGlow(juce::Graphics& g, const juce::Path& shape, juce::Colour colour, float radius = 6.0f);
// 光だけ（本体は描かない）。本体を別の描き方で描くときに使う
void glowOnly(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float radius = 6.0f);
} // namespace madizer::gui::skin
