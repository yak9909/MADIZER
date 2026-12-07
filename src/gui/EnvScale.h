#pragma once

#include <juce_core/juce_core.h>

// ENV の表示の縮尺と時間の目盛り（10 §3.8、D-062）。時間はすべて ms。
namespace madizer::gui::envscale
{
struct Adsr
{
    double attack = 0.0, decay = 0.0, sustain = 1.0, release = 0.0;
};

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
