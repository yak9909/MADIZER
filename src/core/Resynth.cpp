#include "core/Resynth.h"

#include <cmath>

namespace madizer
{
void Resynth::prepare()
{
    for (auto* v : { &re, &im, &stepRe, &stepIm })
        v->assign((size_t) maxHarmonics, 0.0);
    amplitude.assign((size_t) maxHarmonics, 0.0f);
    target.assign((size_t) maxHarmonics, 0.0f);
}

void Resynth::reset()
{
    for (int k = 0; k < maxHarmonics; ++k)
    {
        re[(size_t) k] = 1.0;
        im[(size_t) k] = 0.0;
        amplitude[(size_t) k] = target[(size_t) k] = 0.0f;
    }
    harmonics = 0;
    counter = 0;
    voiced = false;
}

void Resynth::update(const Source& source, double sourcePosition, double pitchScale, double formantFactor)
{
    const auto& a = *source.analysis;
    const int sample = (int) sourcePosition;
    const float hz = a.f0At(sample);
    voiced = hz > 0.0f;
    if (! voiced)
        return;
    const double out = hz * pitchScale;
    const double nyquist = 0.5 * source.hostRate;
    const int count = juce::jlimit(0, maxHarmonics, (int) (nyquist / out));
    const float* env = a.envelopeFrame(a.frameAt(sample));
    const double binHz = a.sampleRate / (2.0 * juce::jmax(1, a.envelopeBins - 1));
    double power = 0.0;
    for (int k = 0; k < count; ++k)
    {
        // 包絡を読む周波数：フォルマントを保つなら出す倍音の周波数のまま、動かすなら formantFactor で割る
        const double f = (k + 1) * out / formantFactor;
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
        const float amp = (float) std::pow(10.0, db / 20.0);
        target[(size_t) k] = amp;
        power += 0.5 * amp * amp;
        const double w = 2.0 * juce::MathConstants<double>::pi * (k + 1) * out / source.hostRate;
        stepRe[(size_t) k] = std::cos(w);
        stepIm[(size_t) k] = std::sin(w);
    }
    for (int k = count; k < harmonics; ++k)
        target[(size_t) k] = 0.0f;
    harmonics = juce::jmax(harmonics, count);
    // 全体の大きさを解析の RMS にそろえる
    const double rms = std::pow(10.0, a.loudnessDb[(size_t) a.frameAt(sample)] / 20.0);
    const float scale = power > 0.0 ? (float) (rms / std::sqrt(power)) : 0.0f;
    for (int k = 0; k < count; ++k)
        target[(size_t) k] *= scale;
}

float Resynth::next(const Source& source, double sourcePosition, double pitchScale, double formantFactor)
{
    if (counter-- <= 0)
    {
        update(source, sourcePosition, pitchScale, formantFactor);
        counter = blockSize - 1;
    }
    if (! voiced)
    {
        // 無声：元の音をそのまま
        const auto& audio = *source.audio;
        const int i = (int) sourcePosition;
        return i >= 0 && i < audio.getNumSamples() ? audio.getSample(0, i) : 0.0f;
    }
    double sum = 0.0;
    const float glide = 1.0f / blockSize;   // 大きさは 64 サンプルでなめらかに変える
    for (int k = 0; k < harmonics; ++k)
    {
        const size_t i = (size_t) k;
        amplitude[i] += (target[i] - amplitude[i]) * glide;
        const double r = re[i] * stepRe[i] - im[i] * stepIm[i];
        im[i] = re[i] * stepIm[i] + im[i] * stepRe[i];
        re[i] = r;
        sum += amplitude[i] * im[i];
    }
    if (counter == 0)
        for (int k = 0; k < harmonics; ++k)
        {
            // 回転の誤差で大きさがずれないよう、ときどき長さを 1 に戻す
            const size_t i = (size_t) k;
            const double length = std::sqrt(re[i] * re[i] + im[i] * im[i]);
            if (length > 0.0)
            {
                re[i] /= length;
                im[i] /= length;
            }
        }
    return (float) sum;
}
} // namespace madizer
