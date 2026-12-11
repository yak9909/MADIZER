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
    blockMap = regionMap.load();
    blockAnalysis = analysisPtr.load();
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
        eventTime = blockTime + at;
        handle(meta.getMessage());
    }
    if (position < total)
        render(out, position, total - position);
    blockTime += total;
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
    for (auto& v : voices)
    {
        v.setPlayback(playback);
        applyMix(v, v.region());
        if (v.isActive())
            v.setEnvelope(envelopeFor(v.region()));
    }
    retune();
}

// スライスごとの VOL・PAN は全体のつまみに足す（04 §3.1）
void Engine::applyMix(SamplerVoice& v, const RegionSpec& r) const
{
    LayerMix mix = layerMix;
    mix.volumeDb += r.volumeDb;
    mix.pan = juce::jlimit(-100.0f, 100.0f, mix.pan + r.pan);
    const auto [left, right] = layerGains(mix);
    v.setGain(left, right);
}

const AdsrSettings& Engine::envelopeFor(const RegionSpec& r) const
{
    return r.envSet == 1 && blockMap != nullptr ? blockMap->envB : adsr;
}

// 高さはボイスが鳴らしている素材のサンプルレートで決まる（途中で素材を差し替えても、鳴っているボイスは古い素材のまま）
void Engine::retune()
{
    for (auto& v : voices)
        if (v.isActive())
            v.setRatio(playbackRatio(computeSemitoneOffset(pitch, v.pitchNote(), pitchBend) + v.region().tuneSemitones,
                                     v.materialSampleRate(), hostRate));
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

namespace
{
// 代表ピッチの音を、押したキーの高さで鳴らすための TUNE（pitchNote を押したキーにして使う）。無声ならそのまま（C3 が元の高さ）
RegionSpec toKeyPitch(RegionSpec region, float extraTune)
{
    if (region.pitchHz > 0.0f)
        region.tuneSemitones = extraTune + (float) (60.0 - (69.0 + 12.0 * std::log2(region.pitchHz / 440.0)));
    return region;
}
} // namespace

void Engine::noteOn(int note, float velocity)
{
    auto material = currentMaterial.load();
    if (material == nullptr || material->audio.getNumSamples() == 0)
    {
        // 素材がなくても、内蔵波形の波形テーブルは鳴らせる（無音の 1 サンプルの素材を代わりに渡す）
        if (playback.method != PlaybackMethod::wavetable || playback.wave <= 0 || wavetables[(size_t) waveSlot()].load() == nullptr)
            return;
        startVoice(note, velocity, silentMaterial, RegionSpec {}, note);
        return;
    }
    // 並びがなければ素材全体
    if (blockMap == nullptr || blockMap->regions.empty())
    {
        startVoice(note, velocity, material, RegionSpec {}, note);
        return;
    }
    switch (blockMap->mode)
    {
        case PlayMode::keyMap:
        {
            // 分けたときはキーが合うものだけ（なければ鳴らさない）。スライスは元の高さ（Slicex と同じ）
            const auto* found = blockMap->find(note);
            if (found != nullptr)
                startVoice(note, velocity, material, *found, blockMap->sliced ? pitch.rootNote : note);
            return;
        }
        case PlayMode::nearestPitch:
        {
            // 一番近い高さのスライスを、押したキーの高さで鳴らす（D-055。TUNE は判断に含め、鳴らす高さはキーに合わせる）
            if (const auto* found = blockMap->nearest(note))
                startVoice(note, velocity, material, toKeyPitch(*found, 0.0f), note);
            return;
        }
        case PlayMode::sequence: sequenceNoteOn(note, velocity, material); return;
    }
}

// 順番（04 §3.4）。C0〜B0 は位置を 1〜12 にするキースイッチ（音は鳴らさない）。
// 30 ms 以内に押したノートは同じステップを鳴らす（和音の「同じステップ」。D-032）。最後のステップのあとは先頭へ
void Engine::sequenceNoteOn(int note, float velocity, const MaterialPtr& material)
{
    const auto& steps = blockMap->steps;
    if (note >= keySwitchLow && note <= keySwitchHigh)
    {
        if (note - keySwitchLow < (int) steps.size())
            sequencePosition = note - keySwitchLow;
        return;
    }
    if (steps.empty())
        return;
    const auto chordWindow = (std::int64_t) (0.03 * hostRate);
    int step = lastStep;
    if (lastStep < 0 || eventTime - lastStepTime > chordWindow || lastStep >= (int) steps.size())
    {
        step = juce::jlimit(0, (int) steps.size() - 1, sequencePosition.load() % (int) steps.size());
        sequencePosition = (step + 1) % (int) steps.size();
    }
    lastStep = step;
    lastStepTime = eventTime;
    for (const int slice : steps[(size_t) step])
        if (slice >= 0 && slice < (int) blockMap->regions.size())   // 数を超えた番号は鳴らさない（D-035）
        {
            const auto& r = blockMap->regions[(size_t) slice];
            startVoice(note, velocity, material, toKeyPitch(r, r.tuneSemitones), note);
        }
}

// ユニゾン（M3）：ボイスごとのずれは、ボイスに渡すリージョンの写しに入れる（TUNE・PAN・VOL・開始位置）
void Engine::startVoice(int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote)
{
    const int count = juce::jlimit(1, 16, unison.voices);
    if (count == 1)
    {
        startOneVoice(note, velocity, material, region, pitchNote);
        return;
    }
    const float gainDb = -10.0f * std::log10((float) count);   // 1/√count
    const auto maxOffset = (juce::int64) (0.05 * (material != nullptr ? material->sampleRate : hostRate));
    for (int k = 0; k < count; ++k)
    {
        const float position = 2.0f * (float) k / (float) (count - 1) - 1.0f;   // −1〜1
        RegionSpec r = region;
        r.tuneSemitones += position * unison.detune * 0.5f;   // ±50 セント
        r.pan = juce::jlimit(-100.0f, 100.0f, r.pan + position * unison.spread * 100.0f);
        r.volumeDb += gainDb;
        r.playStart = juce::jmax(r.start, r.playStart)
                      + (juce::int64) (random.nextFloat() * unison.randomStart * (float) maxOffset);
        startOneVoice(note, velocity, material, r, pitchNote);
    }
}

void Engine::startOneVoice(int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote)
{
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
    const double ratio = playbackRatio(computeSemitoneOffset(pitch, pitchNote, pitchBend) + region.tuneSemitones,
                                       material->sampleRate, hostRate);
    applyMix(*target, region);   // 鳴らし始めから、このリージョンの VOL・PAN で（noteOn が今の値を目標の値にそろえる）
    target->setPlayback(playback);
    target->setAnalysis(blockAnalysis);   // 古い解析の参照はプロセッサも持っているので、ここで解放は起きない
    target->setWavetable(wavetables[(size_t) waveSlot()].load());   // 同じく、古い波形テーブルはプロセッサが預かる
    target->setStretch(blockMap);   // 古い並びもプロセッサが預かる
    target->noteOn(note, velocity, std::move(material), ratio, envelopeFor(region), nextOrder++, region, pitchNote);
}

void Engine::noteOff(int note)
{
    for (auto& v : voices)
        if (v.isActive() && v.note() == note)
            v.noteOff();
}
} // namespace madizer
