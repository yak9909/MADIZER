#pragma once

#include "gui/MainPanels.h"

#include <juce_audio_processors/juce_audio_processors.h>

// ENV の欄の「選んでいるスライスのセット」と ENV 1 のパラメータのつなぎ（D-080、設計書 2026-12-11-phase1-engine-design.md §3-3）。
// 段階 1 ではスライスごとに鳴らし分けないので、画面に出ているセットを鳴らす（見ている ENV と聞こえる ENV を同じにする）。
// 選ぶスライスを変えてセットが変わると、そのセットの値がパラメータに入る。
// ENV の欄はセットごとに値を持ち、つまみを持ち替えるので、つまみを直接パラメータにはつながない。
// 30 Hz で見比べ、前に合わせた値から変わった側の値をもう一方へ写す（両方変わっていたら画面を優先）
class ParamBridge : private juce::Timer
{
public:
    ParamBridge(juce::AudioProcessorValueTreeState& state, madizer::gui::EnvPanel& env);
    ~ParamBridge() override;
    void pullFromParameters();   // 画面を開いたとき・状態を戻したとき：パラメータの値で画面に出ているセットを直す
    void sync();                 // 1 回見比べる（タイマーから。テストからも呼ぶ）

private:
    void timerCallback() override { sync(); }
    madizer::gui::envscale::Adsr fromParameters() const;
    void toParameters(const madizer::gui::envscale::Adsr& e);

    juce::AudioProcessorValueTreeState& state;
    madizer::gui::EnvPanel& env;
    madizer::gui::envscale::Adsr last;
};
