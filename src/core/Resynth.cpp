#include "core/Resynth.h"

#include <cmath>
#include <complex>

namespace madizer
{
void Resynth::prepare()
{
    fft = std::make_unique<juce::dsp::FFT>(11);   // 2048
    for (auto& t : tables)
        t.assign((size_t) tableSize, 0.0f);
    work.assign((size_t) tableSize * 2, 0.0f);
}

void Resynth::reset()
{
    for (auto& t : tables)
        std::fill(t.begin(), t.end(), 0.0f);
    current = 0;
    counter = 0;
    phase = 0.0;
    voiced = previousVoiced = false;
}

void Resynth::update(const Source& source, double sourcePosition, double pitchScale, double formantFactor)
{
    const auto& a = *source.analysis;
    const int sample = (int) sourcePosition;
    const float hz = a.f0At(sample);
    previousVoiced = voiced;
    voiced = hz > 0.0f;
    current = 1 - current;   // 今の波形を「前」にし、新しい波形を作る
    auto& table = tables[(size_t) current];
    if (! voiced)
    {
        std::fill(table.begin(), table.end(), 0.0f);
        return;
    }
    frequency = hz * pitchScale;
    const int count = juce::jlimit(0, juce::jmin(maxHarmonics, tableSize / 2 - 1), (int) (0.5 * source.hostRate / frequency));
    const float* env = a.envelopeFrame(a.frameAt(sample));
    const double binHz = a.sampleRate / (2.0 * juce::jmax(1, a.envelopeBins - 1));

    std::fill(work.begin(), work.end(), 0.0f);
    auto* bins = reinterpret_cast<std::complex<float>*>(work.data());
    for (int k = 1; k <= count; ++k)
    {
        // 包絡を読む周波数：フォルマントを保つなら出す倍音の周波数のまま、動かすなら formantFactor で割る
        const double f = k * frequency / formantFactor;
        double db = -120.0;
        if (env != nullptr)
        {
            const double bin = f / binHz;
            if (bin < a.envelopeBins - 1)
            {
                const int b = (int) bin;
                db = env[b] + (env[b + 1] - env[b]) * (bin - b);
            }
        }
        const float amp = std::exp2((float) db * 0.16609640474f);   // 10^(db/20)
        bins[k] = std::complex<float>(0.0f, -amp);   // sin の向き
        bins[tableSize - k] = std::conj(bins[k]);
    }
    fft->performRealOnlyInverseTransform(work.data());

    // 大きさを解析の RMS にそろえる
    double power = 0.0;
    for (int i = 0; i < tableSize; ++i)
        power += (double) work[(size_t) i] * work[(size_t) i];
    const double rms = std::pow(10.0, a.loudnessDb[(size_t) a.frameAt(sample)] / 20.0);
    const float scale = power > 0.0 ? (float) (rms / std::sqrt(power / tableSize)) : 0.0f;
    for (int i = 0; i < tableSize; ++i)
        table[(size_t) i] = work[(size_t) i] * scale;
}

float Resynth::next(const Source& source, double sourcePosition, double pitchScale, double formantFactor)
{
    if (counter-- <= 0)
    {
        update(source, sourcePosition, pitchScale, formantFactor);
        counter = blockSize - 1;
    }
    // 前の波形から今の波形へ、blockSize サンプルで混ぜる
    const float fade = 1.0f - (float) counter / (float) blockSize;
    const double p = phase * tableSize;
    const int i0 = (int) p, i1 = (i0 + 1) & (tableSize - 1);
    const float t = (float) (p - i0);
    const auto read = [&](const std::vector<float>& table) {
        return table[(size_t) i0] + (table[(size_t) i1] - table[(size_t) i0]) * t;
    };
    float out = read(tables[(size_t) (1 - current)]) * (1.0f - fade) + read(tables[(size_t) current]) * fade;
    if (voiced || previousVoiced)
    {
        phase += frequency / source.hostRate;
        phase -= std::floor(phase);
    }
    if (! voiced)
    {
        // 無声：元の音をそのまま（有声から無声へ変わる所は、前の波形を消しながら足す）
        const auto& audio = *source.audio;
        const int i = (int) sourcePosition;
        const float raw = i >= 0 && i < audio.getNumSamples() ? audio.getSample(0, i) : 0.0f;
        out += raw * (previousVoiced ? fade : 1.0f);
    }
    return out;
}
} // namespace madizer
