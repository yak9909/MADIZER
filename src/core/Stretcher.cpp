#include "core/Stretcher.h"

#include <signalsmith-stretch/signalsmith-stretch.h>

#include <array>
#include <vector>

namespace madizer
{
struct Stretcher::Impl
{
    signalsmith::stretch::SignalsmithStretch<float> stretch { 0x4d41 };   // 乱数の種を決める（テストで結果をそろえる）
    std::array<std::vector<float>, 2> in, out;
};

Stretcher::Stretcher() : impl(std::make_unique<Impl>()) {}
Stretcher::~Stretcher() = default;
Stretcher::Stretcher(Stretcher&&) noexcept = default;
Stretcher& Stretcher::operator=(Stretcher&&) noexcept = default;

void Stretcher::prepare(double hostRate)
{
    // ブロック 80 ms、間隔 20 ms（presetCheaper の 100 ms・40 ms より短くし、鳴らし始めの計算と遅れを減らす）。
    // splitComputation で計算を均す（サンプラーのボイスで一度に計算すると CPU が跳ねる：research/time-stretch-oss の HISE の実測）
    impl->stretch.configure(2, (int) (hostRate * 0.08), (int) (hostRate * 0.02), true);
    for (auto& v : impl->in)
        v.assign((size_t) maxInput, 0.0f);
    for (auto& v : impl->out)
        v.assign((size_t) maxOutput, 0.0f);
}

float* Stretcher::input(int channel) { return impl->in[(size_t) (channel & 1)].data(); }
const float* Stretcher::output(int channel) const { return impl->out[(size_t) (channel & 1)].data(); }

int Stretcher::startLength(double playbackRate) const
{
    const int n = impl->stretch.outputSeekLength((float) playbackRate);
    return n < maxInput ? n : maxInput;
}

void Stretcher::start(int inputCount)
{
    float* inputs[2] = { impl->in[0].data(), impl->in[1].data() };
    impl->stretch.outputSeek(inputs, inputCount);
}

void Stretcher::process(int inputCount, int outputCount)
{
    float* inputs[2] = { impl->in[0].data(), impl->in[1].data() };
    float* outputs[2] = { impl->out[0].data(), impl->out[1].data() };
    impl->stretch.process(inputs, inputCount, outputs, outputCount);
}

int Stretcher::outputLatency() const { return impl->stretch.outputLatency(); }

void Stretcher::setTranspose(double factor) { impl->stretch.setTransposeFactor((float) factor); }

void Stretcher::setFormant(double factor, bool compensate, double base)
{
    impl->stretch.setFormantFactor((float) factor, compensate);
    impl->stretch.setFormantBase((float) base);
}
} // namespace madizer
