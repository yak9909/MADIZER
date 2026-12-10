#pragma once

#include "gui/FxParams.h"
#include "gui/PrePanels.h"

#include <memory>
#include <utility>
#include <vector>

// PRE ページの PROCESS：処理の設定を上から順に全部並べる欄（Vital・Serum の形）。
// 設計書：docs/superpowers/specs/2026-12-08-pre-stack-design.md
//   SOURCE の処理、続けて選んでいるスライスの処理を、処理ごとの「帯」にして並べる。上から下への並びが音の流れと同じ
//   帯の高さは中身に合わせる。オフの処理と設定のない処理は見出しの行だけ
//   入りきらないときは縦にスクロールする
namespace madizer::gui
{
class ProcessStack : public Panel
{
public:
    ProcessStack(const juce::String& componentId = "pre-process", const juce::String& title = "PROCESS");
    ~ProcessStack() override;
    // 2 つの段の種類と、上の段の見出し。初期値は PRE の SOURCE と SLICE。FX ページはボイスFX とマスターFX（D-079）
    void setStages(PreStage first, const juce::String& firstLabel, PreStage second);
    void paint(juce::Graphics& g) override;
    void resized() override;

    // チェーンを指し直して帯を作り直す。slice は nullptr でもよい。sliceLabel は段の見出し（"SLICE 3" か "REGION"）
    void setChains(PreChain* source, PreChain* slice, const juce::String& sliceLabel);
    // 同じチェーンのまま帯を作り直す（足す・消す・並べ替え・オンオフのあと）。帯は PreStep を指すので、
    // チェーンを変えたら、帯に触る前に必ず呼ぶ
    void rebuild();
    // -1 で選ばない。scrollIntoView なら選んだ帯を見える位置までスクロールする。onSelect は呼ばない
    void setSelected(PreStage stage, int index, bool scrollIntoView = true);

    int stripCount() const { return (int) strips.size(); }
    PreStage stripStage(int strip) const;
    int stripStepIndex(int strip) const;   // チェーンの中の番号
    bool isStripSelected(int strip) const;
    bool isStripHeaderHovered(int strip) const;   // カーソルがその帯の見出しの行の上にあるか
    juce::Rectangle<int> stripBounds(int strip) const;   // スクロールする中身の座標
    juce::Component* stripComponent(int strip) const;
    juce::Viewport& getViewport() { return viewport; }
    // e の部品が帯（かその子の電源・RESET）で、位置が見出しの行の中か（キーを保つ所。D-072）
    bool isOnHeader(const juce::MouseEvent& e) const;
    void clickHeader(int strip, bool scrollIntoView = true);   // 帯の見出しの行をクリックしたのと同じ（取っ手のときはスクロールしない）
    // 帯の処理のオンオフを変えて、すぐに作り直す（帯の電源ボタンからは、クリックの中で自分を消さないよう後に回す）
    void toggleStrip(int strip, bool enabled);
    static int stripHeight(const PreStep& step);

    // 並べ替えのドラッグ（帯の取っ手 ≡ から。y は中身の座標）。同じ段の中だけで動かす。
    // endStripDrag はすぐに onMove を呼ぶ。帯のマウスからは、帯を消さないよう後に回して呼ぶ
    void beginStripDrag(int strip, int contentY);
    void dragStripTo(int contentY);
    void endStripDrag();
    int getDropIndex() const { return dropIndex; }   // 段の中の差し込む位置（0〜段の数）。ドラッグしていなければ -1
    const DragGhost& getGhost() const { return ghost; }

    // 帯を作り直さずに、各帯が params を読み直す（Linked の相手の設定が変わったとき）
    void refreshValues(const PreStep* except = nullptr);   // except：今つまみを回している処理（読み直さない）
    // Linked の組の数（2 以上なら見出しに鎖の印と数を出す。D-073）。設定しなければ印を出さない
    std::function<int(const PreStep&)> linkCountOf;

    std::function<void(PreStage, int)> onHeaderMenu;   // 帯の見出しを右クリックした（選んだあと）
    std::function<void(PreStage, int)> onSelect;   // 帯の見出しをクリックした
    std::function<void(PreStage, int)> onEdited;    // 帯のつまみ・棒で、その段のその番号の処理の設定を変えた
    std::function<void()> onToggled;                // 帯の電源で処理のオンオフを変えた（帯は作り直したあと）
    std::function<void(PreStage, int from, int insertIndex)> onMove;   // 帯を並べ替えた（ChainPanel::moveStep と同じ引数）

private:
    class Strip;
    class Content : public juce::Component
    {
    public:
        explicit Content(ProcessStack& o) : owner(o) {}
        void paint(juce::Graphics& g) override;

    private:
        ProcessStack& owner;
    };

    void layoutStrips();
    void toggled(PreStage stage, int index, bool enabled);
    void edited(PreStage stage, int index);
    void cancelStripDrag();
    std::vector<int> stageStrips(PreStage stage) const;   // その段の帯の番号（上から順）

    PreChain* source = nullptr;   // 上の段（PRE では SOURCE）
    PreChain* slice = nullptr;    // 下の段（PRE では SLICE）
    juce::String sliceLabel;
    PreStage firstStage = PreStage::source, secondStage = PreStage::slice;
    juce::String firstLabel { "SOURCE" };
    juce::Viewport viewport;
    Content content { *this };
    std::vector<std::unique_ptr<Strip>> strips;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> headings;   // 段の見出し（中身の座標）
    PreStage selectedStage = PreStage::source;
    int selectedIndex = -1;
    int dragStrip = -1, dropIndex = -1;   // ドラッグしている帯と、段の中の差し込む位置
    DragGhost ghost;
};
} // namespace madizer::gui
