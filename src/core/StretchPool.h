#pragma once

#include "core/Stretcher.h"

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace madizer
{
// タイムストレッチの置き場（2026-12-12）。STRETCH のボイスは鳴らし始めに 1 つ借り、止まると返す。
// 数（size）が STRETCH で同時に鳴らせるボイスの上限になる（1 つで実時間の約 2〜3%。09 §3.6.1）。
// 鳴らし始めの計算（outputSeek：出力の遅れのぶんを先に計算する。1 つ約 2〜3 ms）は、async のとき裏のスレッドで行う
// （HISE と同じ考え方：research/time-stretch-oss/sources/hise-signalsmith-87979.md）。そのあいだボイスは無音で待つ。
// 書き出し（ホストが非実時間）とテストの初期値は同期（その場で計算し、サンプル単位でそろう）。
//
// 置き場ごとの状態は atomic で持ち、オーディオスレッドはロック・確保・待ちをしない：
//   free → owned（acquire、オーディオ）→ queued（requestStart、オーディオ）→ computing（裏が CAS で取る）→ ready（裏）
//   → owned（takeReady、オーディオ）→ free（release、オーディオ）
//   計算中に返したら orphaned にし、裏が終わったところで free にする（計算中の Stretcher は使い回さない）
class StretchPool
{
public:
    static constexpr int size = 16;
    StretchPool();
    ~StretchPool();

    void prepare(double hostRate);    // メッセージスレッド。裏の計算が終わるのを待ってから作り直す
    void startWorkers(int count);     // メッセージスレッド（プロセッサの prepareToPlay）。2 回目からは何もしない
    bool hasWorkers() const { return ! workers.empty(); }
    void setAsync(bool on) { asyncStart.store(on && hasWorkers(), std::memory_order_relaxed); }   // オーディオスレッド
    bool isAsync() const { return asyncStart.load(std::memory_order_relaxed); }

    // 以下はオーディオスレッド
    int acquire();                       // 空きを 1 つ借りる。なければ -1
    Stretcher& at(int slot) { return slots[(size_t) slot]->stretcher; }
    // async なら裏に頼んで true（takeReady で終わりを待つ）。そうでなければその場で計算して false
    bool requestStart(int slot, int inputCount);
    bool takeReady(int slot);            // 頼んだ計算が終わっていれば true（そのあとはボイスが使ってよい）
    bool isBusy(int slot) const;         // 計算を待っている・計算中（奪っても置き場はすぐには空かない）
    void release(int slot);
    int inUse() const;                   // 借りられている数（テスト・計測用）

private:
    enum State : int { stateFree, stateOwned, stateQueued, stateComputing, stateReady, stateOrphaned };
    struct Slot
    {
        Stretcher stretcher;
        std::atomic<int> state { stateFree };
        int inputCount = 0;   // queued にする前にオーディオスレッドが書き、裏が読む
    };
    std::array<std::unique_ptr<Slot>, size> slots;
    std::atomic<bool> asyncStart { false };

    class Worker;
    std::vector<std::unique_ptr<Worker>> workers;
    bool runOneJob();   // 裏のスレッド：頼まれた計算を 1 つ行う。なければ false
    bool anyClaimed() const;
};
} // namespace madizer
