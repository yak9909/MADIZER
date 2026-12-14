#pragma once

#include "core/RegionMap.h"   // StepSlice（順番のステップ）

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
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
    int loop = loopOff;    // 探す範囲を人が引くまではループしない（D-067。2026-12-11 の指摘）
    int loopDir = 0;       // 0:Forward 1:Ping pong（Q-420）
    int noteOff = 0;       // 0:ループを抜けない 1:離したら抜ける
    int key = 0;           // C3 からの半音
    float loopStart = 0.0f, loopEnd = 0.0f;
    int candidate = 0;     // 使っているループ候補の番号（0 が一番よいもの）。-1 は両端を手で動かしたループ
    float loopFade = 0.0f; // ループのクロスフェード（ループの長さに対する 0〜1。0 で切れ目をそのままつなぐ。2026-12-13）
    // ループ候補の周期の数の絞り込み（2026-12-13 の要望「マルチサイクルループも」）：0 ANY、1 は 1 周期、2 は 2〜3、3 は 4〜6、4 は 8〜12、5 は 16 以上
    int cycleGroup = 0;
    static juce::StringArray cycleGroupNames() { return { "ANY", "1", "2-3", "4-6", "8-12", "16+" }; }
    static bool inCycleGroup(int cycles, int group)
    {
        switch (group)
        {
            case 1: return cycles == 1;
            case 2: return cycles >= 2 && cycles <= 3;
            case 3: return cycles >= 4 && cycles <= 6;
            case 4: return cycles >= 8 && cycles <= 12;
            case 5: return cycles >= 16;
            default: return true;
        }
    }
    // ループを探す範囲（D-067）。人が Ctrl ＋ドラッグで引く。引くまでは空（候補を出さない。最初から解析しない）
    float searchStart = 0.0f, searchEnd = 0.0f;
    bool hasSearchRange() const { return searchEnd > searchStart; }
    // スライスごとの音（04 §3.1。全体のつまみに足す）：TUNE（半音）、VOL（dB）、PAN（−100〜100）
    float tune = 0.0f, volume = 0.0f, pan = 0.0f;
};

// ループ候補（02 §3.1、04 §3.2.5.1）：周期の区切りに合わせた開始と終了。長さは周期の整数倍
struct LoopCandidate
{
    float start = 0.0f, end = 0.0f;
    int cycles = 1;        // 何周期ぶんか（1 ならシングルサイクル、2 以上はマルチサイクル）
    float score = 0.0f;    // つなぎ目の目立たなさ（1 が一番よい）
};

// 伸び縮みの印（ストレッチマーカー。D-076）：素材の位置 source（0〜1）を、鳴らすときの位置 position に置く。
// position は伸び縮みのあとの時間（元の素材の長さを 1 として）。素材全体で持つ。オフライン（R-1）
struct StretchMarker
{
    float source = 0.0f, position = 0.0f;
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

    // 描く波形（区間ごとの絶対値の最大。0〜1）と素材の名前。素材を読み込むまでは見本の波形（D-080）。
    // 素材はプロセッサが持つので、A/B と見本の中身の写し（toVar）には入れない
    std::vector<float> peaks = demoPeaks();
    juce::String sourceName { "NO FILE - CLICK TO LOAD" };

    // 本物の区切り（解析。M1）：分け方と SENS（0〜1）を受け取り、スライスの範囲（割合）を返す関数。空の関数なら見本の区切り
    using SliceSource = std::function<std::vector<std::pair<float, float>>(int method, float sensitivity)>;
    void setSliceSource(SliceSource source) { sliceSource = std::move(source); }
    bool hasSliceSource() const { return sliceSource != nullptr; }
    float sensitivity = 0.6f;   // SENS（0〜1）。分け直すときに使う

    // 分け直す。手で直した内容（区切り、ループ、開始位置）は残さない（D-024）
    void reslice(int newMethod)
    {
        method = newMethod;
        ++generation;
        std::vector<std::pair<float, float>> ranges;
        if (sliceSource)
            ranges = sliceSource(method, sensitivity);
        if (ranges.empty())
        {
            std::vector<float> starts;
            if (method == none || (sliceSource && method == manual))
                starts = { 0.0f };
            else if (method == equal || method == beat)
                for (int i = 0; i < 8; ++i)
                    starts.push_back((float) i / 8.0f);
            else
                starts = { 0.0f, 0.16f, 0.29f, 0.48f, 0.60f, 0.80f }; // 見本の波形の言葉の頭
            for (size_t i = 0; i < starts.size(); ++i)
                ranges.push_back({ starts[i], i + 1 < starts.size() ? starts[i + 1] : 1.0f });
        }

        regions.clear();
        for (size_t i = 0; i < ranges.size(); ++i)
        {
            Region r;
            r.start = ranges[i].first;
            r.end = ranges[i].second;
            r.playStart = r.start;
            r.settings.key = (int) i;
            r.settings.envSet = (! sliceSource && i % 3 == 2) ? 1 : 0;   // 見本だけ B を混ぜる（本物は初期状態の A。04 §3.4.1）
            regions.push_back(r);   // ループと探す範囲はなし（人が Ctrl ＋ドラッグで引くまで）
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

    // 本物のループ候補（解析。02 §3.6、段階 2）：探す範囲（割合）を受け取り、よい順の候補を返す関数。
    // 空の関数なら見本の式を使う。描画とクリックの当たり判定からも呼ばれるので、結果は「版・範囲」を鍵に覚えておく。
    // 版が変わったら覚えた結果を捨て、自動（loopAuto）のリージョンは一番よい候補を選び直す
    using CandidateSource = std::function<std::vector<LoopCandidate>(float from, float to)>;
    void setCandidateSource(CandidateSource source, int version)
    {
        candidateSource = std::move(source);
        candidateVersion = version;
        candidateCache.clear();
        for (int i = 0; i < size(); ++i)
            if (region(i).settings.loop == SliceSettings::loopAuto && region(i).settings.hasSearchRange())
                useCandidate(i, 0, SliceSettings::loopAuto);
    }
    int getCandidateVersion() const { return candidateVersion; }

    // 探す範囲の中のループ候補を、よい順に返す。本番では解析（02）が計算する。見本では決まった式で作る
    // CYCLES で絞り込んだあとの候補（番号はこの並びの番号）
    std::vector<LoopCandidate> loopCandidates(int i) const
    {
        const int group = region(i).settings.cycleGroup;
        auto all = allLoopCandidates(i);
        if (group == 0)
            return all;
        std::vector<LoopCandidate> out;
        for (const auto& c : all)
            if (SliceSettings::inCycleGroup(c.cycles, group))
                out.push_back(c);
        return out;
    }

    // CYCLES を替える：その組の一番よい候補を自動で使う
    void setCycleGroup(int i, int group)
    {
        auto& s = region(i).settings;
        s.cycleGroup = juce::jlimit(0, 5, group);
        if (s.hasSearchRange() && ! loopCandidates(i).empty())
            useCandidate(i, 0, SliceSettings::loopAuto);
    }

    std::vector<LoopCandidate> allLoopCandidates(int i) const
    {
        const auto& s = region(i).settings;
        const float from = s.searchStart, to = s.searchEnd;
        if (! s.hasSearchRange())
            return {};   // 人が範囲を引くまでは候補を出さない（D-067）
        if (candidateSource)
        {
            const auto key = std::make_pair(from, to);
            if (const auto it = candidateCache.find(key); it != candidateCache.end())
                return it->second;
            return candidateCache[key] = candidateSource(from, to);
        }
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
        // CYCLES の組に候補がなければ、絞り込みをやめる（範囲そのものをループにしない）
        if (loopCandidates(i).empty() && ! allLoopCandidates(i).empty())
            s.cycleGroup = 0;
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

    // ◀ ▶（2026-12-13 の指摘「番号で選ぶのではなく、選択中のループから一番近い部分を選択していくように」）：
    // 候補を位置（開始、同じなら終わり）の順に見て、今のループの右（delta > 0）・左（delta < 0）で一番近い候補の番号を返す。
    // 手で動かしたループからも、その開始の位置で選ぶ。その向きになければ -1（端で折り返さない）。候補の番号（よい順）は変えない
    int neighbourCandidate(int i, int delta) const
    {
        const auto list = loopCandidates(i);
        const auto& s = region(i).settings;
        if (list.empty() || delta == 0)
            return -1;
        // 並べる基準は候補の真ん中（波形の下の青い点）。真ん中が同じなら短い方が先（D-114。2026-12-15 の指摘
        // 「範囲の中間（青い丸）を基準に近い部分を選んで」。前は開始の位置で並べ、長さの違う候補が混ざると点の並びと食い違った）
        const auto before = [](float aStart, float aEnd, float bStart, float bEnd) {
            const float ma = aStart + aEnd, mb = bStart + bEnd;
            return ma < mb || (ma == mb && aEnd - aStart < bEnd - bStart);
        };
        int best = -1;
        for (int k = 0; k < (int) list.size(); ++k)
        {
            const auto& c = list[(size_t) k];
            if (k == s.candidate)
                continue;
            const bool ahead = delta > 0 ? before(s.loopStart, s.loopEnd, c.start, c.end)
                                         : before(c.start, c.end, s.loopStart, s.loopEnd);
            if (! ahead)
                continue;
            if (best < 0)
            {
                best = k;
                continue;
            }
            const auto& b = list[(size_t) best];
            // 右へは「一番手前」（位置の順で一番小さい）、左へは「一番手前」（位置の順で一番大きい）
            if (delta > 0 ? before(c.start, c.end, b.start, b.end) : before(b.start, b.end, c.start, c.end))
                best = k;
        }
        return best;
    }

    // ---- 手で区切る（04 §3.2.1「手で分ける」、§3.2.4。M1） ----
    static constexpr float minSliceLength = 0.002f;   // これより短いスライスは作らない（素材の長さに対する割合）
    static constexpr int maxSlices = 64;              // キーの数（SLICE の KEY は C3 から 64 個）

    // t の位置にあるスライスの区切りの番号（1〜size−1：スライス i の始まり）。tolerance より離れていれば −1
    int boundaryNear(float t, float tolerance) const
    {
        int best = -1;
        for (int i = 1; i < size(); ++i)
            if (const float d = std::abs(regions[(size_t) i].start - t); d <= tolerance && (best < 0 || d < std::abs(regions[(size_t) best].start - t)))
                best = i;
        return best;
    }

    // t でスライスを 2 つに分ける。分けないとき（None）は手で分ける（Manual）にする。
    // スライスの番号がずれるので、分け直しと同じく版を進める（PRE のスライスのチェーンを作り直す）
    bool addSplit(float t)
    {
        if (size() >= maxSlices)
            return false;
        const int i = regionAt(t);
        auto& r = regions[(size_t) i];
        if (t - r.start < minSliceLength || r.end - t < minSliceLength)
            return false;
        Region next = r;
        next.start = next.playStart = t;
        next.settings = SliceSettings {};
        r.end = t;
        clampInside(r);
        regions.insert(regions.begin() + i + 1, next);
        if (method == none)
            method = manual;
        renumberKeys();
        ++generation;
        selected = i + 1;
        return true;
    }

    // 区切り i（スライス i の始まり）を消し、スライス i を前のスライスにつなげる
    bool removeBoundary(int i)
    {
        if (i <= 0 || i >= size())
            return false;
        regions[(size_t) i - 1].end = regions[(size_t) i].end;
        regions.erase(regions.begin() + i);
        renumberKeys();
        ++generation;
        selected = juce::jlimit(0, size() - 1, i - 1);
        return true;
    }

    // 区切り i を t へ動かす（前のスライスの終わりとスライス i の始まりを一緒に。短くなりすぎない所で止める）
    void moveBoundary(int i, float t)
    {
        if (i <= 0 || i >= size())
            return;
        auto& before = regions[(size_t) i - 1];
        auto& after = regions[(size_t) i];
        t = juce::jlimit(before.start + minSliceLength, after.end - minSliceLength, t);
        if (std::abs(before.end - after.start) < 1e-6f)
            before.end = t;
        after.start = t;
        clampInside(before);
        clampInside(after);
    }

    // ---- 順番のステップ列（04 §3.4.0。M2、M6c）：ステップごとに鳴らす（レイヤー, スライス）。分け直しても残す（D-035）。
    // 全体で 1 本（D-038）なので、レイヤーを替えてもモデルから外さない（MainPage::selectLayer） ----
    madizer::StepList steps;
    // 順番の高さ（D-112）：false は C3 で元の高さ（分けないときと同じ）、true は声のあるスライスの代表ピッチを押したキーに合わせる。
    // ステップ列と同じく全体で 1 つ
    bool sequenceToKey = false;
    void makeStepsFromSlices(int layer = 0)   // AUTO：ステップ N ＝ そのレイヤーのスライス N（D-040。手で直したステップ列は残さない）
    {
        steps.clear();
        for (int i = 0; i < size(); ++i)
            steps.push_back({ madizer::StepSlice { i, layer } });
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

    // ---- 伸び縮みの印（D-076。設計書 2026-12-09-stretch-push-design.md） ----
    // 印は素材全体で持ち、スライスの区切りとは関係しない。印をドラッグすると隣の区間の 1 つだけが伸び縮みし、
    // ほかの区間（スライスの区切り・素材の終わり）はそのぶん押される（引かれる）。素材全体の長さが変わる。
    // どちらの区間を伸ばすかは stretchSegmentFor（左から 2 つずつ組にする）。
    // 区切りは素材の位置で持つので、描くときに伸び縮みに合わせて動く。分け直しても印は残る（素材のものなので）
    static constexpr float minRate = 0.25f;   // 区間の倍率（鳴らすときの長さ ÷ 素材の長さ）の下限。上限はない（2026-12-10 の指摘）
    static constexpr float minMarkerGap = 0.002f;             // ほかの印・素材の両端にこれより近い位置には付けない

    const std::vector<StretchMarker>& getStretchMarkers() const { return stretchMarkers; }

    // 素材の位置 source に印を付けられるか（素材の中で、両端とほかの印から minMarkerGap 以上離れている）
    bool canAddStretchMarker(float source) const
    {
        if (source <= minMarkerGap || source >= 1.0f - minMarkerGap)
            return false;
        return std::none_of(stretchMarkers.begin(), stretchMarkers.end(),
                            [source](const StretchMarker& m) { return std::abs(m.source - source) < minMarkerGap; });
    }

    // 素材の位置 source に印を付ける（その位置の対応をそのまま印にするので、付けただけでは何も変わらない）。
    // 付けた印の番号を返す。付けられないときは -1
    int addStretchMarker(float source)
    {
        if (! canAddStretchMarker(source))
            return -1;
        const float position = warp(source);
        const auto at = std::find_if(stretchMarkers.begin(), stretchMarkers.end(),
                                     [source](const StretchMarker& m) { return m.source > source; });
        return (int) std::distance(stretchMarkers.begin(), stretchMarkers.insert(at, { source, position }));
    }

    // 範囲の両端に印を付ける
    void addStretchMarkers(float a, float b)
    {
        addStretchMarker(juce::jmin(a, b));
        addStretchMarker(juce::jmax(a, b));
    }

    // 印 k を鳴らすときの位置 position へ動かす。左の区間だけが伸び縮みし（倍率は minRate 以上。上限はない）、
    // うしろの印は同じだけずらす（右の区間の倍率は変わらない）
    void moveStretchMarker(int k, float position)
    {
        if (k >= 0 && k < (int) stretchMarkers.size())
            setSegmentDuration(k, position - anchor(k).position);
    }

    // 区間 segment（印 segment - 1 と印 segment の間。0 は素材の頭から最初の印まで）を、鳴らすときの長さ duration にする。
    // 倍率は minRate 以上（上限はない）。区間より前は動かさず、うしろの印・素材の終わりを同じだけずらす。
    // 最後の印のうしろの区間は変えられない（いつも 1 倍）
    void setSegmentDuration(int segment, float duration)
    {
        if (segment < 0 || segment >= (int) stretchMarkers.size())
            return;
        const auto a = anchor(segment), b = anchor(segment + 1);
        const float d = juce::jmax(minRate * (b.source - a.source), duration);
        const float delta = d - (b.position - a.position);
        for (size_t j = (size_t) segment; j < stretchMarkers.size(); ++j)
            stretchMarkers[j].position += delta;
    }

    // 区間 segment の、鳴らすときの長さ
    float segmentDuration(int segment) const
    {
        return anchor(segment + 1).position - anchor(segment).position;
    }

    // 印を消す。印が端になっていた区間（左右）の伸び縮みを 1 倍に戻してから消す（2026-12-10 の指摘「消すとその範囲の伸縮は RESET」）。
    // ほかの区間の伸び縮みは残り、うしろはそのぶん引かれる（押される）
    void removeStretchMarker(int k)
    {
        if (k < 0 || k >= (int) stretchMarkers.size())
            return;
        for (const int segment : { k + 1, k })   // 最後の印のうしろの区間は、setSegmentDuration が触らない（いつも 1 倍）
            setSegmentDuration(segment, anchor(segment + 1).source - anchor(segment).source);
        stretchMarkers.erase(stretchMarkers.begin() + k);
    }

    // 印が 1 つのとき、その印を素材の位置 source へ動かすだけ（伸び縮みはしない。2026-12-10 の指摘）。
    // 素材の両端から minMarkerGap 以内には寄せない
    void moveLoneStretchMarker(float source)
    {
        if (stretchMarkers.size() != 1)
            return;
        const float s = juce::jlimit(minMarkerGap, 1.0f - minMarkerGap, source);
        stretchMarkers[0] = { s, s };
    }

    // 印 k をドラッグしたときに伸び縮みさせる区間（左の区間は k、右の区間は k + 1）。印が 1 つなら -1（印が動くだけ）。
    // 左から 1・2 番目、3・4 番目…を組（範囲）にする：奇数番目の印は右隣との間、偶数番目の印は左隣との間。
    // 奇数個のとき、一番右の印（奇数番目）は左隣との間（2026-12-10 の指摘）
    int stretchSegmentFor(int k) const
    {
        const int count = (int) stretchMarkers.size();
        if (count <= 1 || k < 0 || k >= count)
            return -1;
        return k % 2 == 0 && k + 1 < count ? k + 1 : k;   // k は 0 から数えるので、k が偶数なら奇数番目
    }

    // 区間 segment の倍率（0 は素材の頭から最初の印まで。印の数のときは最後の印から終わりまでで、いつも 1）
    float stretchRate(int segment) const
    {
        if (segment < 0 || segment >= (int) stretchMarkers.size())
            return 1.0f;
        const auto a = anchor(segment), b = anchor(segment + 1);
        return b.source > a.source ? (b.position - a.position) / (b.source - a.source) : 1.0f;
    }

    // 伸び縮みのあとの素材全体の長さ（元の長さを 1 として）
    float stretchedLength() const { return warp(1.0f); }

    // 素材の位置（0〜1）→ 鳴らすときの位置（0〜stretchedLength）
    float warp(float source) const { return mapThrough(juce::jlimit(0.0f, 1.0f, source), true); }
    // 鳴らすときの位置 → 素材の位置
    float unwarp(float position) const { return juce::jlimit(0.0f, 1.0f, mapThrough(position, false)); }

    // A/B の切り替えで使う（見本の中だけの形）
    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (auto& r : regions)
        {
            const auto& s = r.settings;
            list.add(juce::Array<juce::var> { r.start, r.end, r.playStart, s.envSet, s.end, s.loop, s.loopDir,
                                              s.noteOff, s.key, s.loopStart, s.loopEnd, s.candidate,
                                              s.searchStart, s.searchEnd, s.tune, s.volume, s.pan, s.loopFade, s.cycleGroup });
        }
        juce::Array<juce::var> stretches;   // 印の source, position を平らに並べる
        for (auto& m : stretchMarkers)
            stretches.addArray(juce::Array<juce::var> { m.source, m.position });
        auto* o = new juce::DynamicObject();
        o->setProperty("stretch", stretches);
        if (hasGrainZone())
            o->setProperty("grainZone", juce::Array<juce::var> { grainZoneStart, grainZoneEnd });
        o->setProperty("method", method);
        o->setProperty("sensitivity", sensitivity);
        juce::Array<juce::var> stepList;
        for (const auto& step : steps)
        {
            juce::Array<juce::var> slices;
            for (const auto& s : step)   // [レイヤー, スライス]（M6c）
                slices.add(juce::Array<juce::var> { s.layer, s.slice });
            stepList.add(slices);
        }
        o->setProperty("steps", stepList);
        o->setProperty("sequenceToKey", sequenceToKey);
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
        sensitivity = (float) v.getProperty("sensitivity", sensitivity);   // M1 より前の保存データにはない
        steps.clear();
        if (const auto* stepList = v["steps"].getArray())   // M2 より前の保存データにはない
            for (const auto& step : *stepList)
            {
                std::vector<madizer::StepSlice> slices;
                if (const auto* list = step.getArray())
                    for (const auto& s : *list)   // M6b まではスライスの番号だけ（レイヤー 1）
                        slices.push_back(s.isArray() ? madizer::StepSlice { (int) s[1], juce::jlimit(0, 3, (int) s[0]) }
                                                     : madizer::StepSlice { (int) s, 0 });
                steps.push_back(slices);
            }
        // D-112 より前の保存にはない。前は代表ピッチをキーに合わせていたが、初期値は元の高さ（2026-12-13 の指摘）
        sequenceToKey = (bool) v.getProperty("sequenceToKey", false);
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
            if (item.size() > 16)   // M1 より前の保存データにはない
            {
                s.tune = (float) item[14];
                s.volume = (float) item[15];
                s.pan = (float) item[16];
            }
            if (item.size() > 17)   // 2026-12-13 より前の保存データにはない
                s.loopFade = juce::jlimit(0.0f, 1.0f, (float) item[17]);
            if (item.size() > 18)
                s.cycleGroup = juce::jlimit(0, 5, (int) item[18]);
            regions.push_back(r);
        }
        stretchMarkers.clear();
        if (auto* stretches = v["stretch"].getArray())   // 前の保存データにはない
            for (int k = 0; k + 1 < stretches->size(); k += 2)
                stretchMarkers.push_back({ (float) (*stretches)[k], (float) (*stretches)[k + 1] });
        grainZoneStart = grainZoneEnd = 0.0f;
        if (auto* zone = v["grainZone"].getArray(); zone != nullptr && zone->size() == 2)   // 前の保存データにはない
            setGrainZone((float) (*zone)[0], (float) (*zone)[1]);
        selected = juce::jlimit(0, size() - 1, (int) v["selected"]);
    }

    // GRAIN の PERIOD のゾーン（GRAIN IN〜OUT。素材の長さに対する割合。2026-12-12 夜）。決めていなければ、鳴らすときに一番長い有声の区間
    bool hasGrainZone() const { return grainZoneEnd > grainZoneStart; }
    float getGrainZoneStart() const { return grainZoneStart; }
    float getGrainZoneEnd() const { return grainZoneEnd; }
    void setGrainZone(float from, float to)
    {
        grainZoneStart = juce::jlimit(0.0f, 1.0f, juce::jmin(from, to));
        grainZoneEnd = juce::jlimit(0.0f, 1.0f, juce::jmax(from, to));
    }
    void clearGrainZone() { grainZoneStart = grainZoneEnd = 0.0f; }

private:
    // スライスの範囲が変わったあと：開始位置・ループ・探す範囲を範囲の中に収める（04 §3.2.5：手で決めたループは収める）
    static void clampInside(Region& r)
    {
        auto& s = r.settings;
        r.playStart = juce::jlimit(r.start, r.end - 0.001f, r.playStart);
        s.loopStart = juce::jlimit(r.start, r.end, s.loopStart);
        s.loopEnd = juce::jlimit(r.start, r.end, s.loopEnd);
        if (s.hasSearchRange())
        {
            s.searchStart = juce::jlimit(r.start, r.end, s.searchStart);
            s.searchEnd = juce::jlimit(r.start, r.end, s.searchEnd);
        }
        if (s.loopEnd <= s.loopStart)
            s.loop = SliceSettings::loopOff;
    }

    void renumberKeys()
    {
        for (int i = 0; i < size(); ++i)
            regions[(size_t) i].settings.key = i;
    }

    // 対応の点 j（0 は素材の頭 (0, 0)。それより先は印。最後の印のうしろは速さ 1 で続く）
    StretchMarker anchor(int j) const
    {
        if (j <= 0)
            return { 0.0f, 0.0f };
        if (j > (int) stretchMarkers.size())
        {
            const auto last = stretchMarkers.empty() ? StretchMarker {} : stretchMarkers.back();
            return { 1.0f, last.position + (1.0f - last.source) };
        }
        return stretchMarkers[(size_t) j - 1];
    }

    // 点の間を直線で読み替える。forward なら source → position、でなければ position → source。
    // 最後の印のうしろは速さ 1。波形を描くたびに山の数だけ呼ぶので、配列を作らない
    float mapThrough(float x, bool forward) const
    {
        const int n = (int) stretchMarkers.size();
        if (n == 0)
            return x;
        const auto from = [forward](const StretchMarker& m) { return forward ? m.source : m.position; };
        const auto to = [forward](const StretchMarker& m) { return forward ? m.position : m.source; };
        for (int j = 0; j < n; ++j)
        {
            const auto a = anchor(j), b = anchor(j + 1);
            if (x <= from(b))
            {
                const float span = from(b) - from(a);
                return span > 0.0f ? to(a) + (x - from(a)) / span * (to(b) - to(a)) : to(a);
            }
        }
        const auto& last = stretchMarkers.back();
        return to(last) + (x - from(last));
    }

    std::vector<StretchMarker> stretchMarkers;   // 素材全体で持つ。source の順（position も同じ順）
    float grainZoneStart = 0.0f, grainZoneEnd = 0.0f;   // GRAIN の PERIOD のゾーン（素材の割合）

    std::vector<Region> regions;
    int method = transient;
    int selected = 2;
    int generation = 0;

    CandidateSource candidateSource;
    SliceSource sliceSource;
    int candidateVersion = 0;
    mutable std::map<std::pair<float, float>, std::vector<LoopCandidate>> candidateCache;
};
} // namespace madizer::gui
