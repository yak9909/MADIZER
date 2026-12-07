#pragma once

#include "gui/ModMatrix.h"

#include <juce_gui_basics/juce_gui_basics.h>

// ドラッグ＆ドロップでつなぐモジュレーション（10 §3.10、D-064）。
// 操作は Vital と Serum に合わせる：
//   ソースの取っ手をつまみに落とす → つながる（ドラッグ中は、つなげるつまみが光る。Vital）
//   つまみの外周の輪 → 動く範囲。輪を上下にドラッグして量を変える（Serum）
//   つまみを右クリック → 両側・バイパス・外す（Vital・Serum）
//   取っ手にマウスを乗せる → そのソースをつないだ先の輪が明るくなる（Vital）
namespace madizer::gui
{
// 接続の一覧と、ドラッグ・注目しているソースの状態。編集画面が 1 つ持つ
class ModulationHub : public juce::ChangeBroadcaster
{
public:
    ModMatrix matrix;
    juce::String dragging;   // ドラッグ中のソース
    juce::String focused;    // 取っ手にマウスを乗せているソース

    void changed() { sendChangeMessage(); }
};

// ModulationHub を持つ部品（編集画面）。子は findParentComponentOfClass で探す
class ModulationHost
{
public:
    virtual ~ModulationHost() = default;
    virtual ModulationHub& getModulationHub() = 0;
};

ModulationHub* findModulationHub(juce::Component& c);

// ドラッグのときに渡す文字列の頭
inline const juce::String modDragPrefix { "mod:" };

// ソースの取っ手（十字の矢印）。つまみへドラッグしてつなぐ
class ModSourceHandle : public juce::Component, public juce::SettableTooltipClient, private juce::ChangeListener
{
public:
    explicit ModSourceHandle(const juce::String& source = {});
    ~ModSourceHandle() override;
    void setSource(const juce::String& newSource);
    const juce::String& getSource() const { return source; }

    void paint(juce::Graphics& g) override;
    void parentHierarchyChanged() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent& e) override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }
    juce::String source;
    ModulationHub* hub = nullptr;
};
} // namespace madizer::gui
