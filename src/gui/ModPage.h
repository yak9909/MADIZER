#pragma once

#include "gui/MainPanels.h"
#include "gui/ModTargets.h"
#include "gui/Modulation.h"
#include "gui/Widgets.h"

#include <memory>
#include <vector>

// MOD ページ（10 §3.5.1、09 §3.1・§3.4。設計書 docs/superpowers/specs/2026-12-10-env-curve-mod-page-design.md）。
// 左に SOURCES（ソースの一覧。取っ手をつまみか MATRIX へドラッグ）、右の上に MATRIX（接続の一覧）、
// 右の下に LFO の大きな表示（MAIN の LFO と同じ中身を描く）。接続の本体は ModulationHub、LFO の本体は LfoPanel が持つ
namespace madizer::gui
{
// SOURCES の 1 つ。押すと選び（MATRIX の + ADD のソースになり、その行が明るくなる）、ドラッグするとつなぐ
class SourceChip : public juce::Component, private juce::ChangeListener
{
public:
    explicit SourceChip(const juce::String& source);
    ~SourceChip() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;

    const juce::String& getSource() const { return source; }
    void setSelected(bool shouldBeSelected);
    std::function<void()> onSelect;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    juce::String source;
    ModSourceHandle handle;
    ModulationHub* hub = nullptr;
    bool selected = false;
};

class SourceList : public Panel
{
public:
    SourceList();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void select(const juce::String& source);
    const juce::String& getSelected() const { return selected; }
    SourceChip* chipFor(const juce::String& source);
    std::function<void(const juce::String&)> onSelectionChanged;

private:
    std::vector<std::unique_ptr<SourceChip>> chips;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> headings;
    juce::String selected;
};

// 量の棒（-100〜+100 %）。左右にドラッグで変える（Shift で細かく）、ダブルクリックで 0（つまみの輪と同じ）
class AmountBar : public juce::Component, public juce::SettableTooltipClient
{
public:
    AmountBar();
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void setValue(double v) { value = juce::jlimit(-1.0, 1.0, v); repaint(); }
    double getValue() const { return value; }
    std::function<void(double)> onChange;

private:
    double value = 0.0, dragStart = 0.0;
};

// MATRIX の 1 行：番号、ソース → つなぐ先、量、片側・両側、バイパス、消す
class MatrixRow : public juce::Component
{
public:
    MatrixRow();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void show(int index, const ModLink& link, bool highlighted);

    std::function<void(const juce::String& source, const juce::String& target)> onRelink;
    std::function<void(double)> onAmount;
    std::function<void(bool)> onBipolar, onBypass;
    std::function<void()> onRemove;

    juce::ComboBox source, target;
    AmountBar amount;
    Segmented mode { { "UNI", "BI" } };
    IconButton power { "bypass", IconButton::Icon::power }, remove { "remove", IconButton::Icon::cross };

private:
    juce::StringArray targetIds;   // target の項目の番号 - 1 → つなぐ先の名前
    juce::String currentTarget;    // 今のつなぐ先（一覧にない FX のつまみでも持つ）
    int index = 0;
    bool highlighted = false;
};

class MatrixPanel : public Panel, public juce::DragAndDropTarget, private juce::ChangeListener
{
public:
    MatrixPanel();
    ~MatrixPanel() override;
    void paint(juce::Graphics& g) override;
    void paintOverChildren(juce::Graphics& g) override;
    void resized() override;
    void parentHierarchyChanged() override;

    void sync();   // 接続の一覧に合わせて行を作り直す・値を写す
    void setHighlightSource(const juce::String& source);
    int numRows() const { return (int) rows.size(); }
    MatrixRow* rowAt(int i) { return juce::isPositiveAndBelow(i, numRows()) ? rows[(size_t) i].get() : nullptr; }

    // つなぐ先のメニュー（グループごとの小さなメニュー）。項目の番号 - 1 は modcatalog の並び
    juce::PopupMenu targetMenu(const juce::String& source) const;
    bool connectFromMenu(const juce::String& source, int menuResult);
    juce::String pendingSource() const;   // + ADD のソース（SOURCES で選んだもの。なければ MACRO 1）
    std::function<juce::String()> selectedSource;

    bool isInterestedInDragSource(const SourceDetails& details) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails& details) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { sync(); }
    void showTargetMenu(const juce::String& source);
    void edited();   // 行を変えたあと：つまみの輪と SOURCES の数を直す

    ModulationHub* hub = nullptr;
    juce::TextButton addButton { "+ ADD" };
    juce::Viewport viewport;
    juce::Component content;
    std::vector<std::unique_ptr<MatrixRow>> rows;
    juce::String highlight;
    bool dropHover = false;
};

// LFO の大きな表示。形は MAIN の LFO の欄（LfoPanel）が持つものをそのまま編集する
class ModLfoPanel : public Panel
{
public:
    explicit ModLfoPanel(LfoPanel& lfoPanel);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void refresh();   // ほかの場所で形が変わったあと（A/B、MAIN で編集、ページを開いた）
    void selectLfo(int index);
    LfoEditor& getEditor() { return editor; }
    int getCurrent() const { return current; }

private:
    LfoPanel& lfoPanel;
    int current = 0;
    Segmented lfoIndex { { "1", "2", "3", "4", "5", "6" } };
    ModSourceHandle handle;
    juce::ComboBox preset;
    LfoEditor editor;
};

class ModPage : public juce::Component
{
public:
    explicit ModPage(LfoPanel& lfoPanel);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    void refresh();   // A/B・PASTE のあと

    SourceList& getSources() { return sources; }
    MatrixPanel& getMatrix() { return matrix; }
    ModLfoPanel& getLfo() { return lfo; }

private:
    SourceList sources;
    MatrixPanel matrix;
    ModLfoPanel lfo;
};
} // namespace madizer::gui
