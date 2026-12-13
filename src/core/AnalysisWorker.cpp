#include "core/AnalysisWorker.h"

namespace madizer
{
AnalysisWorker::AnalysisWorker() : juce::Thread("MADIZER analysis") {}

AnalysisWorker::~AnalysisWorker()
{
    signalThreadShouldExit();
    wake.signal();
    // 時間切れにしない：時間切れでスレッドを強制終了すると、DAW が落ちる原因になる。
    // 待つのは長くても、解析の 1 段ぶん（Harvest の 1 区切り、包絡の 400 刻み）
    stopThread(-1);
}

void AnalysisWorker::request(MaterialPtr material, AnalysisSettings settings, Done done)
{
    {
        const juce::ScopedLock sl(lock);
        pending = std::move(material);
        pendingSettings = settings;
        pendingDone = std::move(done);
        ++generation;
        busy = true;
    }
    if (! isThreadRunning())
        startThread(juce::Thread::Priority::low);
    wake.signal();
}

void AnalysisWorker::cancel()
{
    const juce::ScopedLock sl(lock);
    pending = nullptr;
    pendingDone = nullptr;
    ++generation;
    if (! isThreadRunning())
        busy = false;
    wake.signal();
}

bool AnalysisWorker::isBusy() const
{
    return busy;
}

bool AnalysisWorker::waitUntilIdle(int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (busy)
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep(5);
    }
    return true;
}

void AnalysisWorker::run()
{
    while (! threadShouldExit())
    {
        MaterialPtr material;
        AnalysisSettings settings;
        Done done;
        int mine = 0;
        {
            const juce::ScopedLock sl(lock);
            material = std::move(pending);
            pending = nullptr;
            settings = pendingSettings;
            done = std::move(pendingDone);
            pendingDone = nullptr;
            mine = generation;
            if (material == nullptr)
                busy = false;
        }
        if (material == nullptr)
        {
            wake.wait(-1);
            continue;
        }

        const auto shouldStop = [this, mine] { return threadShouldExit() || generation != mine; };
        settings.pitch = PitchMethod::yin;
        // 解析に素材の版を書く（まだほかに渡していないので書き換えてよい。D-110）
        const auto stamp = [&material](const AnalysisPtr& a) { const_cast<Analysis&>(*a).materialVersion = material->version; };
        if (auto quick = analyse(material->audio, material->sampleRate, settings, shouldStop))
        {
            stamp(quick);
            if (done && ! shouldStop())
                done(material->id, material->version, quick, false);
            if (auto fine = refinePitch(*quick, PitchMethod::harvest, settings, shouldStop, &material->audio);
                fine != nullptr && done && ! shouldStop())
            {
                stamp(fine);
                done(material->id, material->version, fine, true);
            }
        }
        // 次の頼みがなければ、上の取り出しで busy を下ろして眠る
    }
    busy = false;
}
} // namespace madizer
