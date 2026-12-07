#pragma once

#include "gui/MainPanels.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace madizer::gui
{
// ページのタブ（見出しの中、ロゴのすぐ右。10 §3.5）
class PageTabs : public Segmented
{
public:
    explicit PageTabs(const juce::StringArray& pageNames);
};

// 見出し：ロゴ、ページのタブ、プリセット、マスターボリューム、A/B と COPY・PASTE、元に戻す・やり直す、設定
class HeaderBar : public juce::Component
{
public:
    explicit HeaderBar(const juce::StringArray& pageNames);
    void paint(juce::Graphics& g) override;
    void resized() override;
    PageTabs tabs;
    Segmented ab { { "A", "B" } };                  // A/B（10 §3.9。参考画像 1 の右上と同じ形）
    juce::TextButton copy { "COPY" }, paste { "PASTE" };
    std::unique_ptr<Knob> master;                   // マスターボリューム（Serum と同じく見出しの右）

private:
    IconButton prevPreset { "prev", IconButton::Icon::chevronLeft }, nextPreset { "next", IconButton::Icon::chevronRight };
    juce::ComboBox preset;
    IconButton undo { "undo", IconButton::Icon::undo }, redo { "redo", IconButton::Icon::redo },
        settings { "settings", IconButton::Icon::gear };
};

// キースイッチの鍵盤の色を変える鍵盤
class MadizerKeyboard : public juce::MidiKeyboardComponent
{
public:
    explicit MadizerKeyboard(juce::MidiKeyboardState& state);

protected:
    void drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;

private:
    // 見本：C0〜B0（ノート番号 24〜35。真ん中の C＝C3 の表記）
    static bool isKeyswitch(int note) { return note >= 24 && note < 36; }
};

// 下段（演奏）：ホイール、MACRO、鍵盤、ボイス数・ボイスモード・グライド。どのページでも見える
class BottomBar : public juce::Component
{
public:
    explicit BottomBar(juce::MidiKeyboardState& state);
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::Slider pitchWheel, modWheel;
    juce::Label pitchLabel, modLabel;
    MacroStrip macros;
    std::unique_ptr<Knob> glide;
    juce::ComboBox voices, voiceMode;
    MadizerKeyboard keyboard;
};

// まだ配置を決めていないページ
class PlaceholderPage : public juce::Component
{
public:
    PlaceholderPage(const juce::String& componentId, const juce::String& title, const juce::String& note);
    void paint(juce::Graphics& g) override;

private:
    juce::String title, note;
};

// MAIN ページ（案 1。10 §3.5）
class MainPage : public juce::Component, public StateHolder
{
public:
    MainPage();
    void paint(juce::Graphics& g) override;
    void resized() override;
    juce::var saveState() const override;   // スライスの区切りと設定（A/B）
    void loadState(const juce::var& state) override;

private:
    void selectSlice(int index);

    SampleModel model;   // 部品より先に作る
    LayerList layers;
    LayerPanel layer;
    WaveformView waveform { model };
    SlicePanel slice;
    EnvPanel env;
    LfoPanel lfo;
    SequencePanel sequence;
};
} // namespace madizer::gui
