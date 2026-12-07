#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// ニューモーフィズムの描き方（10 §3.7、D-061）。
// 影は形の外にはみ出すので、呼ぶ側は形のまわりに影の分の余白を残しておく。
namespace madizer::gui::neu
{
// 浮いた形：右下に影、左上に光。面は左上が明るいグラデーション。
// depth は影の大きさ（1 でパネル、0.4 前後でボタンなどの小さな部品）。
void drawRaised(juce::Graphics& g, const juce::Path& shape, juce::Colour surface, float depth = 1.0f);
void drawRaised(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour surface, float depth = 1.0f);

// へこんだ形：内側の左上に影、右下に光
void drawInset(juce::Graphics& g, const juce::Path& shape, juce::Colour well, float depth = 1.0f);
void drawInset(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour well, float depth = 1.0f);

// 部品のまわりに残す影の分の余白（depth に合わせる）
float shadowRoom(float depth);
} // namespace madizer::gui::neu
