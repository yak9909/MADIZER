#pragma once

#include "gui/Modulation.h"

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
    static juce::Font titleFont();

protected:
    juce::Rectangle<int> getContentBounds() const;
    juce::Rectangle<int> getTitleRow() const;
    int getTitleTextWidth() const;

private:
    juce::String title;
};

// 親の paint() から呼ぶ：子のうち Panel の面と影を描く
void paintPanelSurfaces(juce::Graphics& g, juce::Component& parent);

// つまみの本体。Alt を押しながらのドラッグは値を動かさず、onAlt… に回す（モジュレーションの量。D-074、Serum と同じ）
class KnobSlider : public juce::Slider
{
public:
    std::function<bool(const juce::MouseEvent&)> onAltDown;   // true なら、離すまで Alt のドラッグとして扱う
    std::function<void(const juce::MouseEvent&)> onAltDrag, onAltUp;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;

private:
    bool altDragging = false;
};

// つまみの値の欄。入力欄がキーを取る直前に、そのときフォーカスを持っていた窓（DAW）を覚える（D-016、HostFocus.h）
class ValueLabel : public juce::Label
{
protected:
    juce::TextEditor* createEditorComponent() override;
};

// つまみ：上に本体、下に名前と値。値はダブルクリックで数値を入力できる。
// 小さな形（setCompact）では値の行を持たず、触っている間だけ名前の位置に値を出す（MACRO。10 §3.6）。
// setModTarget で名前を付けたつまみは、モジュレーションのソースを落としてつなげる（10 §3.10）。
class Knob : public juce::Component, public juce::DragAndDropTarget, private juce::ChangeListener
{
public:
    Knob(const juce::String& name, double min, double max, double initial, const juce::String& suffix = {},
         int decimals = 0);
    ~Knob() override;
    void resized() override;
    void paint(juce::Graphics& g) override;   // 値の弧と針の光（本体の部品の枠で切れないよう、ここで描く）
    void paintOverChildren(juce::Graphics& g) override;
    void parentHierarchyChanged() override;
    void mouseEnter(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent& e) override;
    juce::Slider& getSlider() { return slider; }
    void setCompact(bool shouldBeCompact);
    // 数字の欄（Serum の OCT・SEM・FIN・CRS・UNISON と同じ形。2026-12-12）：値を箱の中に出し、上下のドラッグで変える。
    // ダブルクリックで初期値。モジュレーションの範囲は箱の下の細い帯で見せる
    void setNumberBox(bool shouldBeBox);
    bool isNumberBox() const { return numberBox; }
    juce::Rectangle<float> boxBounds() const;
    std::function<void()> onChange;                     // 値の表示を更新したあとに呼ぶ
    std::function<juce::String(double)> textFromValue;  // 値の表示を変えるとき（拍の長さなど）

    // モジュレーションのつなぐ先の名前（空ならつなげない。オフラインのパラメータなど。マスター R-1）
    void setModTarget(const juce::String& targetId);
    const juce::String& getModTarget() const { return modTarget; }
    void updateValueText();

    bool isInterestedInDragSource(const SourceDetails& details) override;
    void itemDragEnter(const SourceDetails&) override;
    void itemDragExit(const SourceDetails&) override;
    void itemDropped(const SourceDetails& details) override;

private:
    class ModRing;
    friend class ModRing;

    void showValueInName(bool show);
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    juce::String ringSignature() const;
    void repaintRing();
    juce::String sourceOf(const SourceDetails& details) const;
    juce::String ringSource() const;   // 輪に出す・輪で量を変える接続のソース
    void showModMenu();
    bool reservesRing() const { return ! numberBox && (!compact || modTarget.isNotEmpty()); }
    // 輪のドラッグと Alt ＋本体のドラッグで共通：押したときの量から、縦の動きで量を変える（Shift で細かく）
    void dragAmount(const juce::String& source, double startAmount, const juce::MouseEvent& e);

    KnobSlider slider;
    juce::String altSource;   // Alt ＋ドラッグで量を変えている接続のソース
    double altStartAmount = 0.0;
    juce::Label nameLabel;
    ValueLabel valueLabel;
    juce::String name, suffix;
    int decimals;
    bool compact = false, showingValue = false, numberBox = false;

    juce::String modTarget;
    ModulationHub* hub = nullptr;
    bool dropHover = false;
    juce::String lastRingSignature;
    std::unique_ptr<ModRing> ring;
};

// 切り替えボタンとタブ：平行四辺形を隙間なく並べ、選んでいるものを銀色にする（10 §3.7）
class Segmented : public juce::Component
{
public:
    explicit Segmented(const juce::StringArray& options, int selected = 0);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void setSelected(int index, bool notify = false);
    int getSelected() const { return selected; }
    int getHovered() const { return hovered; }   // カーソルの下の項目（なければ -1）
    std::function<void(int)> onChange;
    float fontHeight = 11.5f;

private:
    float slant() const;
    juce::Path segmentShape(int index) const;
    juce::Rectangle<float> segmentBounds(int index) const;
    int segmentAt(juce::Point<float> p) const;
    juce::StringArray options;
    int selected;
    int hovered = -1;
};

// 図形で描くアイコンのボタン
class IconButton : public juce::Button
{
public:
    enum class Icon { undo, redo, gear, chevronLeft, chevronRight, power, lock, cross };
    IconButton(const juce::String& name, Icon icon);
    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;
    bool raisedStyle = false; // 浮いたボタンの形にする（見出しのボタンなど）

private:
    Icon icon;
};

// 並べ替えのドラッグ中に、動かしている行（帯）の半透明の写しをカーソルについて上下に動かす（2026-12-09。
// CHAIN の行と PROCESS の帯で使う）。マウスもキーボード入力も取らない
class DragGhost : public juce::Component
{
public:
    DragGhost();
    void paint(juce::Graphics& g) override;
    // parent の子にして、from の位置に image を出す。grabY はつかんだ所の y（parent の座標）
    void start(juce::Component& parent, juce::Image image, juce::Rectangle<int> from, int grabY);
    void follow(int mouseY);   // つかんだ所がカーソルの y に来るよう上下に動かす（左右は動かさない）
    void stop();
    static constexpr float opacity = 0.6f;   // 写しの不透明度
    static constexpr float sourceOpacity = 0.3f;   // ドラッグ中の元の行（帯）の不透明度

private:
    juce::Image image;
    int grabOffset = 0;
};

// 小さな見出し（PLAYBACK など）
void setupCaption(juce::Label& label, const juce::String& text);

// 右クリックのメニューの出し方：target の見た目と親を使い、位置はカーソルの所（欄の横ではなく）
juce::PopupMenu::Options menuAtMouse(juce::Component& target);

// 部品とその子すべてについて、キーボード入力を受け取らないようにする（D-016）
void disableKeyboardFocus(juce::Component& root);
} // namespace madizer::gui
