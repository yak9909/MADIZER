#pragma once

#include "gui/LfoShape.h"

#include <juce_core/juce_core.h>

// ENV の表示の縮尺と時間の目盛り（10 §3.8、D-062）。時間はすべて ms。
namespace madizer::gui::envscale
{
struct Adsr
{
    double attack = 0.0, decay = 0.0, sustain = 1.0, release = 0.0;
    // 区間ごとの曲がり具合（D-077）。LFO の区間と同じ式（LfoShape::curve）。0 で直線
    double attackCurve = 0.0, decayCurve = 0.0, releaseCurve = 0.0;
};

// 区間：0 = ATTACK、1 = DECAY、2 = RELEASE（サステインの平らな区間は曲げない）
inline constexpr int numCurves = 3;

inline double& curveOf(Adsr& env, int segment)
{
    return segment == 0 ? env.attackCurve : (segment == 1 ? env.decayCurve : env.releaseCurve);
}

inline double curveOf(const Adsr& env, int segment)
{
    return curveOf(const_cast<Adsr&>(env), segment);
}

// 区間の始まりと終わりの高さ
inline std::pair<double, double> segmentLevels(const Adsr& env, int segment)
{
    if (segment == 0)
        return { 0.0, 1.0 };
    if (segment == 1)
        return { 1.0, env.sustain };
    return { env.sustain, 0.0 };
}

// 区間の中の位置 t（0〜1）の高さ
inline double segmentValue(const Adsr& env, int segment, double t)
{
    const auto [from, to] = segmentLevels(env, segment);
    return from + (to - from) * LfoShape::curve(juce::jlimit(0.0, 1.0, t), curveOf(env, segment));
}

inline void setCurve(Adsr& env, int segment, double power)
{
    curveOf(env, segment) = juce::jlimit(-LfoShape::maxPower, LfoShape::maxPower, power);
}

inline constexpr double minVisible = 50.0;
inline constexpr double maxVisible = 20000.0;

// 目盛りの間隔：1・2・5 × 10 のべき乗のうち、目盛りが maxTicks 本以下になる一番細かいもの。
// maxTicks が 10 なら 4〜10 本になる。グラフが狭いときは maxTicks を減らし、数字が重ならないようにする
inline double tickStep(double visibleMs, int maxTicks = 10)
{
    const double limit = (double) juce::jmax(2, maxTicks);
    for (double power = 0.1;; power *= 10.0)
        for (double m : { 1.0, 2.0, 5.0 })
            if (visibleMs / (m * power) <= limit + 1e-9)
                return m * power;
}

inline juce::String formatTime(double ms)
{
    const auto number = [](double v, int decimals) {
        auto s = juce::String(v, decimals);
        if (s.containsChar('.'))
            s = s.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
        return s;
    };
    if (ms <= 0.0)
        return "0";
    if (ms < 1000.0)
        return number(ms, 1) + " ms";
    return number(ms / 1000.0, 2) + " s";
}

inline double clampVisible(double ms)
{
    return juce::jlimit(minVisible, maxVisible, ms);
}

// サステインの区間（ノートを押している間）を描く幅
inline double sustainWidth(bool locked, double visibleMs, const Adsr& env)
{
    if (locked)
        return juce::jmax(50.0, 0.25 * (env.attack + env.decay + env.release));
    return 0.2 * visibleMs;
}

// Lock をかけたとき：ENV 全体が収まる表示の長さ（少し余白を付ける）
inline double fitVisible(const Adsr& env)
{
    const double whole = env.attack + env.decay + sustainWidth(true, 0.0, env) + env.release;
    return juce::jmax(minVisible, whole * 1.08);
}
} // namespace madizer::gui::envscale
