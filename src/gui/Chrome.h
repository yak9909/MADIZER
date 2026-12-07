#pragma once

#include "gui/MainPanels.h"

#include <juce_audio_utils/juce_audio_utils.h>

namespace madizer::gui
{
// 見出し：ロゴ、プリセット、元に戻す・やり直す、設定
class HeaderBar : public juce::Component
{
public:
    HeaderBar();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    IconButton prevPreset { "prev", IconButton::Icon::chevronLeft }, nextPreset { "next", IconButton::Icon::chevronRight };
    juce::ComboBox preset;
    IconButton undo { "undo", IconButton::Icon::undo }, redo { "redo", IconButton::Icon::redo },
        settings { "settings", IconButton::Icon::gear };
};

// ページのタブと、鳴らし方のモード（D-054）
class PageTabs : public juce::Component
{
public:
    explicit PageTabs(const juce::StringArray& pageNames);
    void resized() override;
    void paint(juce::Graphics& g) override;
    void setSelected(int index);
    std::function<void(int)> onChange;

private:
    juce::OwnedArray<juce::TextButton> buttons;
    juce::Label modeLabel;
    juce::ComboBox mode;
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
    static bool isKeyswitch(int note) { return note >= 24 && note < 36; } // 見本：C1〜B1
};

// 下段：ピッチ・モジュレーションのホイール、グライド、ボイス数、ボイスモード、鍵盤
class BottomBar : public juce::Component
{
public:
    explicit BottomBar(juce::MidiKeyboardState& state);
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::Slider pitchWheel, modWheel;
    juce::Label pitchLabel, modLabel, voicesLabel;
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

// MAIN ページ
class MainPage : public juce::Component
{
public:
    MainPage();
    void resized() override;

private:
    LayerList layers;
    WaveformView waveform;
    PlayPanel play;
    SequencePanel sequence;
    EnvPanel env;
    MacroPanel macros;
};
} // namespace madizer::gui
