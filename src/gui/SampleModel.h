#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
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
    int candidate = 0;     // 使っているループ候補の番号（0 が一番よいもの）。-1 は両端を手で動かしたループ
    // ループを探す範囲（D-067）。人が Ctrl ＋ドラッグで引く。引くまではリージョン全体
    float searchStart = 0.0f, searchEnd = 0.0f;
};

// ループ候補（02 §3.1、04 §3.2.5.1）：周期の区切りに合わせた開始と終了。長さは周期の整数倍
struct LoopCandidate
{
    float start = 0.0f, end = 0.0f;
    int cycles = 1;        // 何周期ぶんか（1 ならシングルサイクル、2 以上はマルチサイクル）
    float score = 0.0f;    // つなぎ目の目立たなさ（1 が一番よい）
};

// 伸び縮みの区間（ストレッチ。D-076）：素材の中の from〜to を factor 倍の長さで鳴らす。オフライン（R-1）
struct StretchSegment
{
    float from = 0.0f, to = 0.0f, factor = 1.0f;
};

struct Region
{
    float start = 0.0f, end = 1.0f;
    float playStart = 0.0f;   // 再生の開始位置（Q-419。範囲の開始とは別に持つ）
    SliceSettings settings;
    std::vector<StretchSegment> stretches;   // from の順。重ならない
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
        ++generation;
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
            r.settings.searchStart = r.start;
            r.settings.searchEnd = r.end;
            regions.push_back(r);
            useCandidate((int) i, 0, SliceSettings::loopAuto);
        }
        selected = juce::jlimit(0, size() - 1, selected);
    }

    // 見本の波形：言葉が並んだようなかたまりを、決まった式で作る（MAIN の SAMPLE と PRE の ANALYSIS で使う）
    static std::vector<float> demoPeaks()
    {
        const int n = 900;
        std::vector<float> peaks((size_t) n);
        const float words[][3] = { { 0.02f, 0.14f, 0.9f }, { 0.17f, 0.27f, 0.7f }, { 0.30f, 0.46f, 1.0f },
                                   { 0.49f, 0.58f, 0.6f }, { 0.61f, 0.78f, 0.85f }, { 0.81f, 0.95f, 0.55f } };
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / (float) n;
            float env = 0.02f;
            for (auto& w : words)
                if (t >= w[0] && t <= w[1])
                {
                    const float u = (t - w[0]) / (w[1] - w[0]);
                    env = juce::jmax(env, w[2] * std::pow(std::sin(juce::MathConstants<float>::pi * u), 0.6f));
                }
            const float ripple = 0.75f + 0.25f * std::sin((float) i * 0.37f) * std::sin((float) i * 0.051f);
            peaks[(size_t) i] = env * ripple;
        }
        return peaks;
    }

    // 見本の素材の 1 周期の長さ（素材の長さに対する割合）：220 Hz の声が 2.4 秒続く想定
    static constexpr float period = 1.0f / (220.0f * 2.4f);

    // 探す範囲の中のループ候補を、よい順に返す。本番では解析（02）が計算する。見本では決まった式で作る
    std::vector<LoopCandidate> loopCandidates(int i) const
    {
        const auto& s = region(i).settings;
        const float from = s.searchStart, to = s.searchEnd;
        const float length = to - from;
        const int cycles[] = { 8, 16, 4, 32, 2, 12, 24, 1, 6, 48, 3, 64 };
        const float place[] = { 0.45f, 0.20f, 0.70f, 0.35f, 0.55f, 0.10f, 0.85f, 0.60f, 0.25f, 0.40f, 0.75f, 0.05f };
        std::vector<LoopCandidate> out;
        for (int k = 0; k < 12; ++k)
        {
            const float loopLength = (float) cycles[k] * period;
            float start = from + length * place[k];
            start = juce::jmin(start, to - loopLength);
            if (start < from)
                continue; // 探す範囲に収まらない長さ
            // 終わりは丸めの誤差で範囲を越えないよう、範囲の端で押さえる
            out.push_back({ start, juce::jmin(start + loopLength, to), cycles[k], 0.97f - 0.03f * (float) out.size() });
        }
        return out;
    }

    // ループを探す範囲を決める（Ctrl ＋ドラッグ。D-067）。範囲の中の候補を並べ直し、一番よい候補を使う
    void setSearchRange(int i, float a, float b)
    {
        auto& r = region(i);
        auto& s = r.settings;
        s.searchStart = juce::jlimit(r.start, r.end, juce::jmin(a, b));
        s.searchEnd = juce::jlimit(r.start, r.end, juce::jmax(a, b));
        if (loopCandidates(i).empty())
        {
            // 1 周期も入らない短い範囲：候補がないので、範囲をそのままループにする
            s.loopStart = s.searchStart;
            s.loopEnd = s.searchEnd;
            s.loop = SliceSettings::loopManual;
            s.candidate = -1;
            return;
        }
        useCandidate(i, 0, SliceSettings::loopAuto);
    }

    // 候補の番号 k を使う。0（一番よいもの）は自動、それ以外は「手で決める」（04 §3.2.5）
    void useCandidate(int i, int k, int loopMode)
    {
        const auto list = loopCandidates(i);
        auto& s = region(i).settings;
        if (list.empty())
            return;
        k = juce::jlimit(0, (int) list.size() - 1, k);
        s.candidate = k;
        s.loopStart = list[(size_t) k].start;
        s.loopEnd = list[(size_t) k].end;
        s.loop = loopMode;
    }

    int size() const { return (int) regions.size(); }
    bool isWhole() const { return method == none; }
    int getMethod() const { return method; }
    // 分け直した回数。PRE のスライスごとのチェーンを、分け直したら消すために使う（D-024）。
    // A/B では区切りと一緒に出し入れする（片方で分け直しても、もう片方のチェーンは消えない）
    int getSliceGeneration() const { return generation; }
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

    // ループの両端を手で動かす（下の帯の印のドラッグ）。手で決めたループになる
    void setLoop(int i, float a, float b)
    {
        auto& r = region(i);
        r.settings.loopStart = juce::jlimit(r.start, r.end, juce::jmin(a, b));
        r.settings.loopEnd = juce::jlimit(r.start, r.end, juce::jmax(a, b));
        r.settings.loop = SliceSettings::loopManual;
        r.settings.candidate = -1;
    }

    // ---- 伸び縮みの区間（D-076。設計書 2026-12-09-slice-apply-stretch-design.md §2） ----
    static constexpr float minStretch = 0.25f, maxStretch = 4.0f;

    // リージョンに収めて区間を入れる。重なる区間は消す。幅が 0 なら何もしない
    void addStretch(int i, float a, float b, float factor)
    {
        auto& r = region(i);
        const float from = juce::jlimit(r.start, r.end, juce::jmin(a, b));
        const float to = juce::jlimit(r.start, r.end, juce::jmax(a, b));
        if (to <= from)
            return;
        removeStretches(i, from, to);
        auto& list = r.stretches;
        const auto at = std::find_if(list.begin(), list.end(), [from](const StretchSegment& s) { return s.from > from; });
        list.insert(at, { from, to, juce::jlimit(minStretch, maxStretch, factor) });
    }

    void setStretchFactor(int i, int segment, float factor)
    {
        auto& list = region(i).stretches;
        if (segment >= 0 && segment < (int) list.size())
            list[(size_t) segment].factor = juce::jlimit(minStretch, maxStretch, factor);
    }

    // a〜b に重なる区間を消す
    void removeStretches(int i, float a, float b)
    {
        const float lo = juce::jmin(a, b), hi = juce::jmax(a, b);
        auto& list = region(i).stretches;
        list.erase(std::remove_if(list.begin(), list.end(), [lo, hi](const StretchSegment& s) { return s.from < hi && s.to > lo; }),
                   list.end());
    }

    int stretchAt(int i, float t) const
    {
        const auto& list = region(i).stretches;
        for (int k = 0; k < (int) list.size(); ++k)
            if (t >= list[(size_t) k].from && t < list[(size_t) k].to)
                return k;
        return -1;
    }

    // 伸び縮みのあとの長さ ÷ 元の長さ
    float stretchedLength(int i) const
    {
        const auto& r = region(i);
        const float length = r.end - r.start;
        if (length <= 0.0f)
            return 1.0f;
        float extra = 0.0f;
        for (auto& s : r.stretches)
            extra += (s.to - s.from) * (s.factor - 1.0f);
        return (length + extra) / length;
    }

    // A/B の切り替えで使う（見本の中だけの形）
    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (auto& r : regions)
        {
            const auto& s = r.settings;
            juce::Array<juce::var> stretches;   // from, to, factor を平らに並べる
            for (auto& st : r.stretches)
                stretches.addArray(juce::Array<juce::var> { st.from, st.to, st.factor });
            list.add(juce::Array<juce::var> { r.start, r.end, r.playStart, s.envSet, s.end, s.loop, s.loopDir,
                                              s.noteOff, s.key, s.loopStart, s.loopEnd, s.candidate,
                                              s.searchStart, s.searchEnd, stretches });
        }
        auto* o = new juce::DynamicObject();
        o->setProperty("method", method);
        o->setProperty("selected", selected);
        o->setProperty("generation", generation);
        o->setProperty("regions", list);
        return juce::var(o);
    }

    void fromVar(const juce::var& v)
    {
        auto* list = v["regions"].getArray();
        if (list == nullptr || list->isEmpty())
            return;
        method = (int) v["method"];
        generation = (int) v.getProperty("generation", generation);
        regions.clear();
        for (auto& item : *list)
        {
            Region r;
            r.start = (float) item[0];
            r.end = (float) item[1];
            r.playStart = (float) item[2];
            auto& s = r.settings;
            s.envSet = item[3];
            s.end = item[4];
            s.loop = item[5];
            s.loopDir = item[6];
            s.noteOff = item[7];
            s.key = item[8];
            s.loopStart = (float) item[9];
            s.loopEnd = (float) item[10];
            s.candidate = item[11];
            s.searchStart = (float) item[12];
            s.searchEnd = (float) item[13];
            if (auto* stretches = item.size() > 14 ? item[14].getArray() : nullptr)   // 前の保存データにはない
                for (int k = 0; k + 2 < stretches->size(); k += 3)
                    r.stretches.push_back({ (float) (*stretches)[k], (float) (*stretches)[k + 1], (float) (*stretches)[k + 2] });
            regions.push_back(r);
        }
        selected = juce::jlimit(0, size() - 1, (int) v["selected"]);
    }

private:
    std::vector<Region> regions;
    int method = transient;
    int selected = 2;
    int generation = 0;
};
} // namespace madizer::gui
