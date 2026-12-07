#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace madizer::gui
{
// 見出しつきのパネル。子は getContentBounds() の中に置く。
class Panel : public juce::Component
{
public:
    Panel(const juce::String& componentId, const juce::String& title);
    void paint(juce::Graphics& g) override;

protected:
    juce::Rectangle<int> getContentBounds() const;
    juce::Rectangle<int> getTitleBarBounds() const;
    static constexpr int titleHeight = 30;

private:
    juce::String title;
};

// つまみ：上に本体、下に名前と値。値はダブルクリックで数値を入力できる。
class Knob : public juce::Component
{
public:
    Knob(const juce::String& name, double min, double max, double initial, const juce::String& suffix = {},
         int decimals = 0);
    void resized() override;
    juce::Slider& getSlider() { return slider; }
    std::function<void()> onChange;   // 値の表示を更新したあとに呼ぶ

private:
    void updateValueText();

    juce::Slider slider;
    juce::Label nameLabel, valueLabel;
    juce::String suffix;
    int decimals;
};

// 図形で描くアイコンのボタン
class IconButton : public juce::Button
{
public:
    enum class Icon { undo, redo, gear, chevronLeft, chevronRight, power };
    IconButton(const juce::String& name, Icon icon);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Icon icon;
};

// 部品とその子すべてについて、キーボード入力を受け取らないようにする（D-016）
void disableKeyboardFocus(juce::Component& root);
} // namespace madizer::gui
