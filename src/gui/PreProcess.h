#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

// PRE ページの見本で中身を作る 2 つの処理（設計書：docs/superpowers/specs/2026-12-08-pre-page-design.md）。
// 音は処理しない。画面に出す曲線と、つまみ・棒の値だけを持つ。
namespace madizer::gui
{
// ピッチ平滑化（03 §3.3。Melodyne の Pitch Center・Pitch Drift と同じ考え方）
namespace pitchflatten
{
// 見本のピッチ曲線（半音）。t は素材の中の位置（0〜1）。
// ゆっくりしたずれ（1 周期が素材の 1/3、±0.6）と、ビブラート（1 周期が 1/60、±0.25）を足したもの
inline float samplePitch(float t)
{
    const float twoPi = juce::MathConstants<float>::twoPi;
    return 0.6f * std::sin(twoPi * t * 3.0f + 0.7f) + 0.25f * std::sin(twoPi * t * 60.0f);
}

namespace detail
{
// [a, b] の平均（決まった数の点で数える）
inline float meanOver(float a, float b)
{
    constexpr int n = 96;
    if (b <= a)
        return samplePitch(a);
    float sum = 0.0f;
    for (int i = 0; i < n; ++i)
        sum += samplePitch(a + (b - a) * ((float) i + 0.5f) / (float) n);
    return sum / (float) n;
}
} // namespace detail

// 範囲 [from, to] のピッチを寄せた値。center・drift は 0〜1。代表ピッチは範囲の平均。
// 元 = ゆっくりした成分（範囲内の移動平均。幅は範囲の 1/4）＋細かい成分。
// drift でゆっくりした成分を代表ピッチへ寄せ、center で全体を代表ピッチへ寄せる
inline float smoothed(float t, float from, float to, float center, float drift)
{
    const float original = samplePitch(t);
    if (to <= from)
        return original;
    t = juce::jlimit(from, to, t);
    const float mean = detail::meanOver(from, to);
    const float half = (to - from) / 8.0f;
    const float slow = detail::meanOver(std::max(from, t - half), std::min(to, t + half));
    const float fine = samplePitch(t) - slow;
    const float slowMoved = juce::jmap(juce::jlimit(0.0f, 1.0f, drift), slow, mean);
    return juce::jmap(juce::jlimit(0.0f, 1.0f, center), slowMoved + fine, mean);
}

// 初期値 80% は Melodyne の使い方の目安（設計書の調査）
struct Params
{
    float center = 0.8f, drift = 0.8f;

    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("center", center);
        o->setProperty("drift", drift);
        return juce::var(o);
    }

    void fromVar(const juce::var& v)
    {
        if (! v.isObject())
            return;
        center = juce::jlimit(0.0f, 1.0f, (float) v.getProperty("center", center));
        drift = juce::jlimit(0.0f, 1.0f, (float) v.getProperty("drift", drift));
    }
};
} // namespace pitchflatten

// 倍音 EQ（06 §3.3。Serum の倍音の棒と同じ考え方）。倍音の数の上限は Q-202 で未定なので、見本は 32
namespace harmoniceq
{
constexpr int count = 32;
constexpr float minDb = -24.0f, maxDb = 12.0f;

struct Gains
{
    std::array<float, count> db {};

    // 番号は 0〜31（外なら何もしない）、値は minDb〜maxDb に押さえる
    void set(int index, float value)
    {
        if (index >= 0 && index < count)
            db[(size_t) index] = juce::jlimit(minDb, maxDb, value);
    }
    void reset(int index) { set(index, 0.0f); }
    void resetAll() { db.fill(0.0f); }

    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (float v : db)
            list.add(v);
        return list;
    }

    void fromVar(const juce::var& v)
    {
        resetAll();
        if (auto* list = v.getArray())
            for (int i = 0; i < juce::jmin(count, list->size()); ++i)
                set(i, (float) (*list)[i]);
    }
};
} // namespace harmoniceq
} // namespace madizer::gui
