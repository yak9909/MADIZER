#pragma once

#include "gui/MainPanels.h"
#include "gui/Modulation.h"
#include "gui/PrePanels.h"
#include "gui/ProcessStack.h"

// FX ページ（08、10 §3.5.1、D-079。設計書 docs/superpowers/specs/2026-12-10-fx-page-design.md）。
// 左に VOICE FX のチェーン、右に MASTER FX のチェーン、中央に FX の設定を全部並べる欄（PRE の PROCESS と同じ部品）。
// 見本なので音は処理せず、並びとつまみの値だけを持つ。つまみはモジュレーションでつなげる
namespace madizer::gui
{
class FxPage : public juce::Component, public StateHolder
{
public:
    FxPage();
    void paint(juce::Graphics& g) override;
    void resized() override;
    juce::var saveState() const override;   // 2 つのチェーン（A/B）
    void loadState(const juce::var& state) override;

    PreChain& getVoiceChain() { return voice; }
    PreChain& getMasterChain() { return master; }
    ChainPanel& getVoicePanel() { return voicePanel; }
    ChainPanel& getMasterPanel() { return masterPanel; }
    ProcessStack& getStack() { return stack; }

    // チェーンが変わったあと：uid を振り、設定の欄を作り直し、消した FX へのモジュレーションを外す
    void chainsChanged();

private:
    ChainPanel& panelFor(PreStage stage) { return stage == PreStage::voiceFx ? voicePanel : masterPanel; }
    void assignUids();
    void dropDeadLinks();

    PreChain voice, master;
    int nextUid = 1;   // 戻さない（消した番号を使い回すと、古いモジュレーションが別の FX につながる）

    ChainPanel voicePanel { "voice-fx", "VOICE FX", PreStage::voiceFx };
    ChainPanel masterPanel { "master-fx", "MASTER FX", PreStage::masterFx };
    ProcessStack stack { "fx-process", "FX" };
};
} // namespace madizer::gui
