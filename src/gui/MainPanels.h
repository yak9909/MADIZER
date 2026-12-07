#pragma once

#include "gui/Widgets.h"

#include <array>
#include <memory>
#include <vector>

namespace madizer::gui
{
// LAYERS：番号・名前・オンオフの並び（D-037、D-041。最大 4）
class LayerList : public Panel
{
public:
    LayerList();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    std::function<void(int)> onSelect;

private:
    juce::Rectangle<int> rowBounds(int index) const;

    struct Row { juce::String name; bool used; };
    std::array<Row, 4> rows {{ { "Voice", true }, { "Voice -1 oct", true }, { "Saw", true }, { "(empty)", false } }};
    std::array<std::unique_ptr<IconButton>, 4> powerButtons;
    int selected = 0;
};

// 波形とスライス（Slicex・Simpler と同じく、波形の上に区切りとループの範囲を重ねる）
class WaveformView : public Panel
{
public:
    WaveformView();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<int> waveBounds() const;

    std::vector<float> peaks;                 // 見本用の波形（決まった式で作る）
    std::vector<float> sliceStarts;           // 0〜1
    int selectedSlice = 2;
    juce::ComboBox sliceMethod, loopMode;
    std::unique_ptr<Knob> sensitivity;
    juce::TextButton resliceButton { "Re-slice" };
    juce::Label layerLabel;
};

// PLAY：再生方式、OCT・SEM・FIN・CRS、フォルマント
class PlayPanel : public Panel
{
public:
    PlayPanel();
    void resized() override;

private:
    juce::ComboBox playback, formantMode;
    juce::Label playbackLabel, formantLabel;
    std::unique_ptr<Knob> oct, sem, fin, crs, keep, shift;
};

// SEQUENCE：ステップ列（順番モードのとき。D-038）
class SequencePanel : public Panel
{
public:
    SequencePanel();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<int> listBounds() const;
    juce::StringArray steps { "L1:3 + L2:7", "L3:2", "L1:4 + L2:8", "L1:5 + L2:9", "L3:6", "L1:6 + L2:10" };
    int current = 1;
    juce::TextButton addButton { "+ Step" }, autoButton { "Auto" };
};

// ENV：セットの選択と ADSR（D-027、D-057）
class EnvPanel : public Panel
{
public:
    EnvPanel();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    juce::Rectangle<int> graphBounds() const;
    juce::ComboBox envIndex, envSet;
    std::unique_ptr<Knob> a, d, s, r;
};

// MACRO 1〜8（D-045）
class MacroPanel : public Panel
{
public:
    MacroPanel();
    void resized() override;

private:
    std::array<std::unique_ptr<Knob>, 8> macros;
};
} // namespace madizer::gui
