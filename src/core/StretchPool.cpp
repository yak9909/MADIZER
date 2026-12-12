#include "core/StretchPool.h"

namespace madizer
{
// 裏のスレッド：頼まれた計算を探して行う。オーディオスレッドに起こしてもらわず、短く眠りながら見回る
// （オーディオスレッドで notify などを使わないため）。借りられている置き場がなければ長めに眠る
class StretchPool::Worker : public juce::Thread
{
public:
    Worker(StretchPool& p, int index) : juce::Thread("MADIZER stretch " + juce::String(index)), pool(p) {}
    ~Worker() override { stopThread(2000); }
    void run() override
    {
        while (! threadShouldExit())
        {
            if (pool.runOneJob())
                continue;
            wait(pool.anyClaimed() ? 1 : 10);
        }
    }

private:
    StretchPool& pool;
};

StretchPool::StretchPool()
{
    for (auto& s : slots)
        s = std::make_unique<Slot>();
}

StretchPool::~StretchPool()
{
    for (auto& w : workers)
        w->signalThreadShouldExit();
    workers.clear();   // 各 Worker のデストラクタが終わるのを待つ
}

void StretchPool::prepare(double hostRate)
{
    // 裏が計算している置き場は、終わるまで作り直さない（ボイスはすでに止めてある）
    for (auto& s : slots)
    {
        for (int tries = 0; tries < 2000; ++tries)
        {
            const int st = s->state.load(std::memory_order_acquire);
            if (st != stateComputing && st != stateOrphaned && st != stateQueued)
                break;
            if (st == stateQueued)
            {
                int expected = stateQueued;
                s->state.compare_exchange_strong(expected, stateFree, std::memory_order_acq_rel);
                continue;
            }
            juce::Thread::sleep(1);
        }
        s->state.store(stateFree, std::memory_order_release);
        s->stretcher.prepare(hostRate);
    }
}

void StretchPool::startWorkers(int count)
{
    if (! workers.empty())
        return;
    for (int i = 0; i < count; ++i)
    {
        workers.push_back(std::make_unique<Worker>(*this, i));
        workers.back()->startThread(juce::Thread::Priority::high);
    }
}

int StretchPool::acquire()
{
    for (int i = 0; i < size; ++i)
    {
        int expected = stateFree;
        if (slots[(size_t) i]->state.compare_exchange_strong(expected, stateOwned, std::memory_order_acq_rel))
            return i;
    }
    return -1;
}

bool StretchPool::requestStart(int slot, int inputCount)
{
    auto& s = *slots[(size_t) slot];
    if (! isAsync())
    {
        s.stretcher.start(inputCount);
        return false;   // owned のまま（takeReady は呼ばれない）
    }
    s.inputCount = inputCount;
    s.state.store(stateQueued, std::memory_order_release);
    return true;
}

bool StretchPool::takeReady(int slot)
{
    auto& s = *slots[(size_t) slot];
    int expected = stateReady;
    return s.state.compare_exchange_strong(expected, stateOwned, std::memory_order_acq_rel);
}

bool StretchPool::isBusy(int slot) const
{
    const int st = slots[(size_t) slot]->state.load(std::memory_order_acquire);
    return st == stateQueued || st == stateComputing;
}

void StretchPool::release(int slot)
{
    auto& state = slots[(size_t) slot]->state;
    for (;;)
    {
        int st = state.load(std::memory_order_acquire);
        if (st == stateFree || st == stateOrphaned)
            return;
        // 計算中なら orphaned にして、裏が終わったところで空ける。ほかはすぐ空ける
        const int next = st == stateComputing ? stateOrphaned : stateFree;
        if (state.compare_exchange_weak(st, next, std::memory_order_acq_rel))
            return;
    }
}

int StretchPool::inUse() const
{
    int n = 0;
    for (auto& s : slots)
        n += s->state.load(std::memory_order_relaxed) != stateFree ? 1 : 0;
    return n;
}

bool StretchPool::anyClaimed() const { return inUse() > 0; }

bool StretchPool::runOneJob()
{
    for (auto& s : slots)
    {
        int expected = stateQueued;
        if (! s->state.compare_exchange_strong(expected, stateComputing, std::memory_order_acq_rel))
            continue;
        s->stretcher.start(s->inputCount);
        expected = stateComputing;
        if (! s->state.compare_exchange_strong(expected, stateReady, std::memory_order_acq_rel))
            s->state.store(stateFree, std::memory_order_release);   // 計算中に返された（orphaned）
        return true;
    }
    return false;
}
} // namespace madizer
