#pragma once

#include "core/WaveformPyramid.h"
#include "gui/PreChain.h"
#include "gui/PreProcess.h"
#include "gui/SampleModel.h"
#include "gui/Widgets.h"

#include <memory>
#include <vector>

// PRE ページの部品（案 A。設計書：docs/superpowers/specs/2026-12-08-pre-page-design.md）
namespace madizer::gui
{
// SOURCE CHAIN・SLICE CHAIN：処理の並び。行の見た目は LAYERS と同じ
//   行のクリック：選ぶ（PROCESS のその帯に印を付ける）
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
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    int getHoveredRow() const { return hovered; }   // カーソルの下の行（なければ -1）
    const DragGhost& getGhost() const { return ghost; }   // 並べ替えのドラッグ中の、行の半透明の写し

    void setChain(PreChain* newChain);   // nullptr なら空の一覧。同じチェーンなら選択を保つ
    PreChain* getChain() const { return chain; }
    int getSelected() const { return selected; }
    void select(int index);              // -1 で選ばない。onSelect は呼ばない

    void addOp(PreOp op);                // 足した処理を選ぶ
    void removeStep(int index);
    void moveStep(int from, int insertIndex);   // insertIndex は行の間の位置（0〜size）
    int insertIndexAt(int y) const;
    juce::Rectangle<int> rowBounds(int index) const;

    void setSliceLabel(const juce::String& text);   // SLICE の欄だけ：見出しの行の ◀ ▶ の間の文字

    // Linked の組の数（2 以上なら名前の右に鎖の印と数を出す。D-073）。設定しなければ印を出さない
    std::function<int(const PreStep&)> linkCountOf;

    // 行の右クリック。true を返したら、この欄のメニュー（Remove・Move up・Move down）は出さない
    std::function<bool(int)> onRowMenu;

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
    int rowAt(juce::Point<int> p) const;
    void setHovered(int index);

    int selected = -1;
    int hovered = -1;
    int dragFrom = -1, dropIndex = -1;
    int pressedRow = -1;   // 名前の上で押した行（layout::dragStart 動いたら並べ替えを始める）
    void endDrag();   // 写しを消し、元の行の薄さを戻す
    std::vector<std::unique_ptr<IconButton>> powerButtons;
    DragGhost ghost;
    juce::TextButton addButton { "+ ADD" };
    IconButton prevSlice { "previous slice", IconButton::Icon::chevronLeft },
               nextSlice { "next slice", IconButton::Icon::chevronRight };
    juce::String sliceLabel;
};

// 倍音 EQ の棒（06 §3.3。Serum の倍音の棒と同じ考え方）
//   上下にドラッグ：その棒の値を描く。ドラッグ中にほかの棒の上へ動くと、その棒も描く
//   右クリック・ダブルクリック：その棒を 0 dB に戻す
class HarmonicEqEditor : public juce::Component
{
public:
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;

    void setGains(harmoniceq::Gains* newGains);
    int barAt(float x) const;    // 欄の外なら端の棒
    float dbAt(float y) const;   // -24〜+12 dB に押さえる
    std::function<void()> onEdited;

private:
    juce::Rectangle<float> plot() const;
    float toY(float db) const;
    void drawTo(int bar, float db);

    harmoniceq::Gains* gains = nullptr;
    int lastBar = -1;
    float lastDb = 0.0f;
};

// ANALYSIS：素材全体の波形（処理前を薄く、処理後を重ねる）とピッチ曲線。
// ホイールで拡大縮小、Shift ＋ホイールとミドルクリック＋ドラッグでスクロール（MAIN の SAMPLE と同じ）。
// カーソルの下のスライスをうっすら明るくし、左クリックでそのスライスを選ぶ（2026-12-09）
class AnalysisView : public Panel
{
public:
    explicit AnalysisView(SampleModel& model);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    void showFlatten(const pitchflatten::Params* params);   // nullptr なら寄せた曲線を描かない
    bool showsFlatten() const { return hasFlatten; }
    void setNormalized(bool shouldBeNormalized);
    // 本物のピッチ曲線（02。段階 2）：時刻 from〜to（素材の長さを 1 とした割合。両端を含む）を points 点に等しく分け、
    // スライス [regionStart, regionEnd] の代表ピッチからのずれ（半音）を返す。無声は NaN。空の関数なら見本の式で描く
    using PitchSource = std::function<std::vector<float>(float from, float to, int points, float regionStart, float regionEnd)>;
    void setPitchSource(PitchSource source);
    bool hasPitchSource() const { return pitchSource != nullptr; }
    // 本物の処理前・処理後（D-110）：処理前の解析のピッチ（PRE を通していないときは空）と、波形の表（処理前は PRE を通していないとき nullptr）
    void setBeforePitchSource(PitchSource source);
    void setWaveSources(madizer::WaveformPyramidPtr before, madizer::WaveformPyramidPtr after);
    bool hasWaveSources() const { return waveAfter != nullptr; }
    void setView(float start, float length);
    float getViewStart() const { return viewStart; }
    float getViewLength() const { return viewLength; }
    int xOf(float t) const;                                  // 素材の位置 t（0〜1）の x
    int getHoveredSlice() const { return hoveredSlice; }     // カーソルの下のスライス（なければ -1。分けないときも -1）
    static constexpr float minViewLength = 1.0f / 32.0f;

    std::function<void(int)> onSliceClicked;   // 左クリックしたスライス（分けないときは呼ばない）

private:
    juce::Rectangle<int> plotBounds() const;   // 波形とピッチの欄を合わせた範囲
    float toX(float t) const;
    int sliceAt(juce::Point<int> p) const;
    void setHoveredSlice(int index);

    SampleModel& model;
    const std::vector<float>& peaks;   // SampleModel::peaks（素材を読むまでは見本の波形）
    bool hasFlatten = false, normalized = false, scrolling = false;
    PitchSource pitchSource, beforePitch;
    madizer::WaveformPyramidPtr waveBefore, waveAfter;
    void paintRealWave(juce::Graphics& g, juce::Rectangle<int> area);
    pitchflatten::Params flatten;
    float viewStart = 0.0f, viewLength = 1.0f, scrollStartView = 0.0f;
    int hoveredSlice = -1;
};
} // namespace madizer::gui
