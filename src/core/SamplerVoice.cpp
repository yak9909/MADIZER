#include "core/SamplerVoice.h"

namespace madizer
{
void SamplerVoice::setSampleRate(double hostSampleRate)
{
    hostRate = hostSampleRate;
    adsr.setSampleRate(hostSampleRate);
    gainLeft.reset(hostSampleRate, 0.02);
    gainRight.reset(hostSampleRate, 0.02);
}

void SamplerVoice::noteOn(int note, float vel, MaterialPtr m, double r, const AdsrSettings& env, std::uint64_t order)
{
    material = std::move(m);   // 前の素材の参照はプールも持っているので、ここで解放は起きない
    midiNote = note;
    velocity = vel;
    ratio = r;
    position = 0.0;
    startOrder = order;
    adsr.reset();
    adsr.setSettings(env);
    adsr.noteOn();
    gainLeft.setCurrentAndTargetValue(gainLeft.getTargetValue());
    gainRight.setCurrentAndTargetValue(gainRight.getTargetValue());
    active = material != nullptr && material->audio.getNumSamples() > 0;
}

void SamplerVoice::noteOff()
{
    adsr.noteOff();
}

void SamplerVoice::kill()
{
    active = false;
    adsr.reset();
}

void SamplerVoice::setGain(float linearLeft, float linearRight)
{
    gainLeft.setTargetValue(linearLeft);
    gainRight.setTargetValue(linearRight);
}

float SamplerVoice::readChannel(int channel, double pos) const
{
    const auto& audio = material->audio;
    const int n = audio.getNumSamples();
    const float* data = audio.getReadPointer(channel);
    const int i = (int) std::floor(pos);
    const float t = (float) (pos - (double) i);
    const auto at = [data, n](int k) { return k >= 0 && k < n ? data[k] : 0.0f; };
    const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    // 4 点のエルミート補間（Catmull-Rom）
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

void SamplerVoice::renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    if (!active)
        return;
    const int sourceChannels = material->audio.getNumChannels();
    const int outChannels = out.getNumChannels();
    const double last = (double) (material->audio.getNumSamples() - 1);

    for (int s = startSample; s < startSample + numSamples; ++s)
    {
        if (position > last)
        {
            kill();
            return;
        }
        const float level = velocity * adsr.next();
        const float gl = gainLeft.getNextValue(), gr = gainRight.getNextValue();
        const float left = readChannel(0, position);
        const float right = sourceChannels > 1 ? readChannel(1, position) : left;
        if (outChannels > 0)
            out.addSample(0, s, left * level * gl);
        if (outChannels > 1)
            out.addSample(1, s, right * level * gr);
        position += ratio;
        if (!adsr.isActive())
        {
            kill();
            return;
        }
    }
}
} // namespace madizer
