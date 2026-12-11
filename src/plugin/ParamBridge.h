#pragma once

#include "gui/MainPanels.h"

#include <juce_audio_processors/juce_audio_processors.h>

// ENV の欄のセット A と ENV 1 のパラメータのつなぎ（D-080、D-027）。M1 からスライスごとにセットを鳴らし分けるので、
// パラメータ（DAW の自動化）にはいつもセット A をつなぐ。セット B はリージョンの並び（RegionMap::envB）で渡す。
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
