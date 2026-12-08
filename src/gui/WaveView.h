#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

// 波形の表示の範囲（0〜1 の中の位置と長さ）をホイールで動かす式。MAIN の SAMPLE と PRE の ANALYSIS で同じものを使う
// （10 §3.5.1。2026-12-09 の要望で、Ctrl なしのホイールで拡大縮小するようにした）
namespace madizer::gui::waveview
{
struct View
{
    float start = 0.0f, length = 1.0f;
};

// 端と拡大の上限に収める
inline View clamp(View v, float minLength)
{
    v.length = juce::jlimit(minLength, 1.0f, v.length);
    v.start = juce::jlimit(0.0f, 1.0f - v.length, v.start);
    return v;
}

// ホイール：縦に回すとマウスの位置（frac：欄の中の 0〜1）を中心に拡大縮小する。
// Shift ＋ホイールか、タッチパッドの横の動き（deltaX）なら、長さを変えずに左右に送る。
// タッチパッドの縦のスワイプにも少しだけ横の動きが混じるので、横の動きが縦より大きいときだけ横と見なす
inline View applyWheel(View v, float frac, const juce::MouseWheelDetails& wheel, bool shift, float minLength)
{
    frac = juce::jlimit(0.0f, 1.0f, frac);
    const bool sideways = std::abs(wheel.deltaX) > std::abs(wheel.deltaY);
    if (sideways || shift)
    {
        const float delta = sideways ? wheel.deltaX : wheel.deltaY;
        v.start -= delta * v.length;
        return clamp(v, minLength);
    }
    const float anchor = v.start + frac * v.length;   // マウスの下の位置が動かないように
    const float newLength = juce::jlimit(minLength, 1.0f, v.length * std::pow(2.0f, -wheel.deltaY * 4.0f));
    return clamp({ anchor - frac * newLength, newLength }, minLength);
}
} // namespace madizer::gui::waveview
