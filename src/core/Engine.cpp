#include "core/Engine.h"

#include <cmath>

namespace madizer
{
std::pair<float, float> layerGains(const LayerMix& mix)
{
    const float gain = juce::Decibels::decibelsToGain(mix.volumeDb, -60.0f);
    const float p = juce::jlimit(-1.0f, 1.0f, mix.pan / 100.0f);
    const float angle = (p + 1.0f) * juce::MathConstants<float>::pi / 4.0f;
    return { gain * std::cos(angle) * juce::MathConstants<float>::sqrt2, gain * std::sin(angle) * juce::MathConstants<float>::sqrt2 };
}

void Engine::prepare(double hostSampleRate, int)
{
    hostRate = hostSampleRate;
    for (auto& v : voices)
    {
        v.kill();
        v.setSampleRate(hostSampleRate);
    }
    masterGain.reset(hostSampleRate, 0.02);
    masterGain.setCurrentAndTargetValue(masterGain.getTargetValue());
}

void Engine::setMaterial(MaterialPtr material)
{
    currentMaterial.store(std::move(material));
}

void Engine::setPlaySpan(const PlaySpan& span)
{
    // 値ごとのアトミック。書き換えの途中で鳴らし始めても、ボイスが範囲を素材の中に収めるので外は読まない
    spanStart = span.start;
    spanEnd = span.end;
    spanPlayStart = span.playStart;
    spanLoopStart = span.loopStart;
    spanLoopEnd = span.loopEnd;
    spanLoop = span.loop;
    spanExitOnRelease = span.exitLoopOnRelease;
}

void Engine::startPreview(juce::int64 from, juce::int64 to)
{
    previewFrom = from;
    previewTo = to;
    ++previewRequest;
    previewOn = true;
}

void Engine::renderPreview(juce::AudioBuffer<float>& out)
{
    if (! previewOn)
        return;
    // 新しく頼まれたら、そのときの素材の元の音声の始まりから
    if (const int request = previewRequest.load(); request != previewSeen)
    {
        previewSeen = request;
        previewMaterial = currentMaterial.load();
        previewPosition = (double) previewFrom.load();
        previewEnd = previewTo.load();
    }
    if (previewMaterial == nullptr || previewMaterial->original == nullptr)
    {
        previewOn = false;
        return;
    }
    const auto& audio = *previewMaterial->original;
    const juce::int64 end = juce::jmin<juce::int64>(previewEnd, audio.getNumSamples());
    const double step = previewMaterial->sampleRate / hostRate;   // 元の高さで鳴らす
    for (int s = 0; s < out.getNumSamples(); ++s)
    {
        const auto i = (juce::int64) previewPosition;
        if (i + 1 >= end)
        {
            previewOn = false;
            return;
        }
        const float t = (float) (previewPosition - (double) i);
        for (int c = 0; c < out.getNumChannels(); ++c)
        {
            const int source = juce::jmin(c, audio.getNumChannels() - 1);
            const float a = audio.getSample(source, (int) i), b = audio.getSample(source, (int) i + 1);
            out.addSample(c, s, a + (b - a) * t);
        }
        previewPosition += step;
    }
}

void Engine::setMaxVoices(int n)
{
    maxVoices = juce::jlimit(1, kMaxVoices, n);
}

void Engine::setMasterGainDb(float db)
{
    masterGain.setTargetValue(juce::Decibels::decibelsToGain(db, -60.0f));
}

int Engine::activeVoiceCount() const
{
    int n = 0;
    for (auto& v : voices)
        n += v.isActive() ? 1 : 0;
    return n;
}

void Engine::process(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi)
{
    out.clear();
    updateVoices();
    int position = 0;
    const int total = out.getNumSamples();
    for (const auto meta : midi)
    {
        const int at = juce::jlimit(0, total, meta.samplePosition);
        if (at > position)
        {
            render(out, position, at - position);
            position = at;
        }
        handle(meta.getMessage());
    }
    if (position < total)
        render(out, position, total - position);
    renderPreview(out);

    // マスターの音量（ブロックの中でなめらかに）
    for (int s = 0; s < total; ++s)
    {
        const float g = masterGain.getNextValue();
        for (int c = 0; c < out.getNumChannels(); ++c)
            out.getWritePointer(c)[s] *= g;
    }
}

void Engine::render(juce::AudioBuffer<float>& out, int start, int count)
{
    for (auto& v : voices)
        v.renderAdd(out, start, count);
}

void Engine::updateVoices()
{
    const auto [left, right] = layerGains(layerMix);
    for (auto& v : voices)
    {
        v.setGain(left, right);
        if (v.isActive())
            v.setEnvelope(adsr);
    }
    retune();
}

// 高さはボイスが鳴らしている素材のサンプルレートで決まる（途中で素材を差し替えても、鳴っているボイスは古い素材のまま）
void Engine::retune()
{
    for (auto& v : voices)
        if (v.isActive())
            v.setRatio(playbackRatio(computeSemitoneOffset(pitch, v.note(), pitchBend), v.materialSampleRate(), hostRate));
}

void Engine::handle(const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        noteOn(m.getNoteNumber(), m.getFloatVelocity());
    else if (m.isNoteOff())
        noteOff(m.getNoteNumber());
    else if (m.isPitchWheel())
    {
        pitchBend = normalizePitchWheel(m.getPitchWheelValue());
        retune();
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        for (auto& v : voices)
            v.kill();
}

void Engine::noteOn(int note, float velocity)
{
    auto material = currentMaterial.load();
    if (material == nullptr || material->audio.getNumSamples() == 0)
        return;

    SamplerVoice* target = nullptr;
    if (activeVoiceCount() < maxVoices)
        for (auto& v : voices)
            if (!v.isActive())
            {
                target = &v;
                break;
            }
    if (target == nullptr)
    {
        // 上限に達していたら一番古いボイスを奪う（05 §3.4）
        for (auto& v : voices)
            if (v.isActive() && (target == nullptr || v.order() < target->order()))
                target = &v;
        if (target == nullptr)
            return;
        target->kill();
    }
    const double ratio = playbackRatio(computeSemitoneOffset(pitch, note, pitchBend), material->sampleRate, hostRate);
    PlaySpan span;
    span.start = spanStart.load();
    span.end = spanEnd.load();
    span.playStart = spanPlayStart.load();
    span.loopStart = spanLoopStart.load();
    span.loopEnd = spanLoopEnd.load();
    span.loop = spanLoop.load();
    span.exitLoopOnRelease = spanExitOnRelease.load();
    target->noteOn(note, velocity, std::move(material), ratio, adsr, nextOrder++, span);
}

void Engine::noteOff(int note)
{
    for (auto& v : voices)
        if (v.isActive() && v.note() == note)
            v.noteOff();
}
} // namespace madizer
