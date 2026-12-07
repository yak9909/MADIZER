#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// 見本の画面で使う、素材のリージョン（スライス）の並び。位置は素材の長さを 1 とした割合。
// 本番では 04 のリージョンのデータに置き換える。
namespace madizer::gui
{
// 1 つのリージョン（スライス）の設定（04 §3.1、§3.4.1、§3.4.2、§3.2.5）
struct SliceSettings
{
    enum Loop { loopOff = 0, loopAuto = 1, loopManual = 2 };
    int envSet = 0;        // 0:A 1:B
    int end = 0;           // 0:Gate 1:Trigger
    int loop = loopAuto;
    int loopDir = 0;       // 0:Forward 1:Ping pong（Q-420）
    int noteOff = 0;       // 0:ループを抜けない 1:離したら抜ける
    int key = 0;           // C3 からの半音
    float loopStart = 0.0f, loopEnd = 0.0f;
};

struct Region
{
    float start = 0.0f, end = 1.0f;
    float playStart = 0.0f;   // 再生の開始位置（Q-419。範囲の開始とは別に持つ）
    SliceSettings settings;
};

class SampleModel
{
public:
    // SLICE BY の項目の順
    enum Method { none = 0, transient, beat, equal, silence, pitch, manual };
    static juce::StringArray methodNames()
    {
        return { "None (whole)", "Transient", "Beat", "Equal", "Silence", "Pitch", "Manual" };
    }

    SampleModel() { reslice(transient); }

    // 分け直す。手で直した内容（区切り、ループ、開始位置）は残さない（D-024）
    void reslice(int newMethod)
    {
        method = newMethod;
        std::vector<float> starts;
        if (method == none)
            starts = { 0.0f };
        else if (method == equal || method == beat)
            for (int i = 0; i < 8; ++i)
                starts.push_back((float) i / 8.0f);
        else
            starts = { 0.0f, 0.16f, 0.29f, 0.48f, 0.60f, 0.80f }; // 見本の波形の言葉の頭

        regions.clear();
        for (size_t i = 0; i < starts.size(); ++i)
        {
            Region r;
            r.start = starts[i];
            r.end = i + 1 < starts.size() ? starts[i + 1] : 1.0f;
            r.playStart = r.start;
            r.settings.key = (int) i;
            r.settings.envSet = (i % 3 == 2) ? 1 : 0;
            r.settings.loopStart = r.start + (r.end - r.start) * 0.45f;
            r.settings.loopEnd = r.start + (r.end - r.start) * 0.75f;
            regions.push_back(r);
        }
        selected = juce::jlimit(0, size() - 1, selected);
    }

    int size() const { return (int) regions.size(); }
    bool isWhole() const { return method == none; }
    int getMethod() const { return method; }
    Region& region(int i) { return regions[(size_t) i]; }
    const Region& region(int i) const { return regions[(size_t) i]; }
    int getSelected() const { return selected; }
    void select(int i) { selected = juce::jlimit(0, size() - 1, i); }

    int regionAt(float t) const
    {
        for (int i = size() - 1; i >= 0; --i)
            if (t >= regions[(size_t) i].start)
                return i;
        return 0;
    }

    void setPlayStart(int i, float t)
    {
        auto& r = region(i);
        r.playStart = juce::jlimit(r.start, r.end - 0.001f, t);
    }

    // ループの範囲を決める（Ctrl ＋ドラッグ、両端の印のドラッグ）。手で決めたループになる
    void setLoop(int i, float a, float b)
    {
        auto& r = region(i);
        r.settings.loopStart = juce::jlimit(r.start, r.end, juce::jmin(a, b));
        r.settings.loopEnd = juce::jlimit(r.start, r.end, juce::jmax(a, b));
        r.settings.loop = SliceSettings::loopManual;
    }

private:
    std::vector<Region> regions;
    int method = transient;
    int selected = 2;
};
} // namespace madizer::gui
