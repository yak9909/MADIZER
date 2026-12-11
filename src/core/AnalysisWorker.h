#pragma once

#include "core/Analysis.h"
#include "core/Material.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <functional>

namespace madizer
{
// 素材の解析を裏のスレッド 1 本で走らせる（02 §3.2、設計書 2026-12-11-phase2-analysis-design.md §3-6・§6）。
// 先に YIN で全部を解析して done（isFinal = false）、そのあと Harvest でピッチを求め直して done（isFinal = true）。
// done は裏のスレッドで呼ぶ（受け取る側がメッセージスレッドに送る）。
// 新しい頼みが来たら、走っている解析は段の間（Harvest は 2 秒の区切りの間）で止めて捨てる
class AnalysisWorker : private juce::Thread
{
public:
    using Done = std::function<void(MaterialId id, int version, AnalysisPtr analysis, bool isFinal)>;

    AnalysisWorker();
    ~AnalysisWorker() override;   // 止める印を立て、終わるまで待つ（強制終了しない）

    void request(MaterialPtr material, AnalysisSettings settings, Done done);
    void cancel();                // 頼んだものを取り消す（走っている解析も止める）
    bool isBusy() const;          // 頼んだものが終わっていない
    bool waitUntilIdle(int timeoutMs);   // テスト用

private:
    void run() override;

    juce::CriticalSection lock;
    MaterialPtr pending;
    AnalysisSettings pendingSettings;
    Done pendingDone;
    std::atomic<int> generation { 0 };   // 頼むたびに増やす。走っている解析は自分の番号と違えば止める
    std::atomic<bool> busy { false };
    juce::WaitableEvent wake;
};
} // namespace madizer
