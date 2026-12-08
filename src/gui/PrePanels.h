#pragma once

#include "gui/PreChain.h"
#include "gui/Widgets.h"

#include <memory>
#include <vector>

// PRE ページの部品（案 A。設計書：docs/superpowers/specs/2026-12-08-pre-page-design.md）
namespace madizer::gui
{
// SOURCE CHAIN・SLICE CHAIN：処理の並び。行の見た目は LAYERS と同じ
//   行のクリック：選ぶ（EDIT に設定を出す）
//   ≡ の上でドラッグ：並べ替え（差し込む位置に横線。一覧の外で離したら端へ）
//   右クリック：Remove・Move up・Move down
//   + ADD：その段に置ける処理のメニューから足す
class ChainPanel : public Panel
{
public:
    ChainPanel(const juce::String& componentId, const juce::String& title, PreStage stage);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

    void setChain(PreChain* newChain);   // nullptr なら空の一覧
    PreChain* getChain() const { return chain; }
    int getSelected() const { return selected; }
    void select(int index);              // -1 で選ばない。onSelect は呼ばない

    void addOp(PreOp op);                // 足した処理を選ぶ
    void removeStep(int index);
    void moveStep(int from, int insertIndex);   // insertIndex は行の間の位置（0〜size）
    int insertIndexAt(int y) const;
    juce::Rectangle<int> rowBounds(int index) const;

    void setSliceLabel(const juce::String& text);   // SLICE の欄だけ：見出しの行の ◀ ▶ の間の文字

    std::function<void()> onChanged;        // 足す・消す・並べ替え・オンオフのあと
    std::function<void(int)> onSelect;      // 行を選んだ（-1 は選択が外れた）
    std::function<void(int)> onStepSlice;   // ◀ ▶（-1 か +1）

private:
    int size() const { return chain != nullptr ? chain->size() : 0; }
    void refreshRows();
    void changed();
    void showAddMenu();
    void showRowMenu(int index);
    juce::Rectangle<int> gripBounds(int index) const;
    juce::Rectangle<int> sliceLabelBounds() const;

    PreStage stage;
    PreChain* chain = nullptr;
    int selected = -1;
    int dragFrom = -1, dropIndex = -1;
    std::vector<std::unique_ptr<IconButton>> powerButtons;
    juce::TextButton addButton { "+ ADD" };
    IconButton prevSlice { "previous slice", IconButton::Icon::chevronLeft },
               nextSlice { "next slice", IconButton::Icon::chevronRight };
    juce::String sliceLabel;
};
} // namespace madizer::gui
