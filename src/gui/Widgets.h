#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace madizer::gui
{
// 見出しつきのパネル。面と影は親が paintPanelSurfaces() で描く（影がパネルの外にはみ出すため）。
// 子は getContentBounds() の中に、見出しの行に置く部品は getTitleRow() に置く。
class Panel : public juce::Component
{
public:
    Panel(const juce::String& componentId, const juce::String& title);
    void paint(juce::Graphics& g) override;
    void setTitle(const juce::String& newTitle);

protected:
    juce::Rectangle<int> getContentBounds() const;
    juce::Rectangle<int> getTitleRow() const;
    int getTitleTextWidth() const;

private:
    juce::String title;
};

// 親の paint() から呼ぶ：子のうち Panel の面と影を描く
void paintPanelSurfaces(juce::Graphics& g, juce::Component& parent);

// つまみ：上に本体、下に名前と値。値はダブルクリックで数値を入力できる。
// 小さな形（setCompact）では値の行を持たず、触っている間だけ名前の位置に値を出す（MACRO。10 §3.6）。
class Knob : public juce::Component
{
public:
    Knob(const juce::String& name, double min, double max, double initial, const juce::String& suffix = {},
         int decimals = 0);
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    juce::Slider& getSlider() { return slider; }
    void setCompact(bool shouldBeCompact);
    std::function<void()> onChange;   // 値の表示を更新したあとに呼ぶ

private:
    void updateValueText();
    void showValueInName(bool show);

    juce::Slider slider;
    juce::Label nameLabel, valueLabel;
    juce::String name, suffix;
    int decimals;
    bool compact = false, showingValue = false;
};

// 切り替えボタン：へこんだ溝の中で、選んでいるものだけを浮かせる（10 §3.7）
class Segmented : public juce::Component
{
public:
    explicit Segmented(const juce::StringArray& options, int selected = 0);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void setSelected(int index, bool notify = false);
    int getSelected() const { return selected; }
    std::function<void(int)> onChange;
    float fontHeight = 13.0f;

private:
    juce::Rectangle<float> segmentBounds(int index) const;
    juce::StringArray options;
    int selected;
};

// 図形で描くアイコンのボタン
class IconButton : public juce::Button
{
public:
    enum class Icon { undo, redo, gear, chevronLeft, chevronRight, power, lock };
    IconButton(const juce::String& name, Icon icon);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool raisedStyle = false; // 浮いたボタンの形にする（見出しのボタンなど）

private:
    Icon icon;
};

// 小さな見出し（PLAYBACK など）
void setupCaption(juce::Label& label, const juce::String& text);

// 部品とその子すべてについて、キーボード入力を受け取らないようにする（D-016）
void disableKeyboardFocus(juce::Component& root);
} // namespace madizer::gui
