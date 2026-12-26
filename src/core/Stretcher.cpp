#include "core/VoiceDsp.h"
#include "core/Stretcher.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <array>
#include <vector>

namespace madizer
{
struct Stretcher::Impl
{
    // モノラルの素材用（1 チャンネル）とステレオ用。鳴らし始めに素材で選ぶ（1 チャンネルで約 3 割軽い。2026-12-12 の計測）。
    // 乱数の種を決める（テストで結果をそろえる）
    signalsmith::stretch::SignalsmithStretch<float> mono { 0x4d41 }, stereo { 0x4d41 };
    bool useStereo = true;
    std::array<std::vector<float>, 2> in, out;
    signalsmith::stretch::SignalsmithStretch<float>& active() { return useStereo ? stereo : mono; }
    const signalsmith::stretch::SignalsmithStretch<float>& active() const { return useStereo ? stereo : mono; }
};

Stretcher::Stretcher() : impl(std::make_unique<Impl>()) {}
Stretcher::~Stretcher() = default;
Stretcher::Stretcher(Stretcher&&) noexcept = default;
Stretcher& Stretcher::operator=(Stretcher&&) noexcept = default;

void Stretcher::prepare(double hostRate)
{
    configureVoiceStretch(impl->mono, 1, hostRate, true);
    configureVoiceStretch(impl->stereo, 2, hostRate, true);
    for (auto& v : impl->in)
        v.assign((size_t) maxInput, 0.0f);
    for (auto& v : impl->out)
        v.assign((size_t) maxOutput, 0.0f);
}

void Stretcher::setStereo(bool stereo) { impl->useStereo = stereo; }
bool Stretcher::isStereo() const { return impl->useStereo; }

float* Stretcher::input(int channel) { return impl->in[(size_t) (channel & 1)].data(); }
const float* Stretcher::output(int channel) const
{
    // モノラルのときは右も左と同じ
    return impl->out[(size_t) (impl->useStereo ? (channel & 1) : 0)].data();
}

int Stretcher::startLength(double playbackRate) const
{
    const int n = impl->active().outputSeekLength((float) playbackRate);
    return n < maxInput ? n : maxInput;
}

void Stretcher::start(int inputCount)
{
    float* inputs[2] = { impl->in[0].data(), impl->in[1].data() };
    impl->active().outputSeek(inputs, inputCount);
}

void Stretcher::process(int inputCount, int outputCount)
{
    float* inputs[2] = { impl->in[0].data(), impl->in[1].data() };
    float* outputs[2] = { impl->out[0].data(), impl->out[1].data() };
    impl->active().process(inputs, inputCount, outputs, outputCount);
}

int Stretcher::outputLatency() const { return impl->active().outputLatency(); }
int Stretcher::inputLatency() const { return impl->active().inputLatency(); }

void Stretcher::setTranspose(double factor, float tonalityLimit)
{
    impl->active().setTransposeFactor((float) factor, tonalityLimit);
}

void Stretcher::setFormant(double factor, bool compensate, double base)
{
    impl->active().setFormantFactor((float) factor, compensate);
    impl->active().setFormantBase((float) base);
}
} // namespace madizer
