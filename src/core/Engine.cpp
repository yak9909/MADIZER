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

bool unisonIsCenter(int count, float position)
{
    if (count <= 2)
        return true;
    const float inner = (count % 2 == 1) ? 0.0f : 1.0f / (float) (count - 1);
    return std::abs(std::abs(position) - inner) < 1e-4f;
}

// BLEND（0〜1）：Serum 2 を測った形（research/plugin-analysis.md §4。UNI 7・DET 最大・WIDTH 0 で各ボイスの大きさを測った）。
// 中央（奇数なら 1 つ、偶数なら真ん中の 2 つ）は 1 − 0.555·B²、脇は 0.585 × (0.076 + 0.924·sin²(πB/2))（脇は BLEND 0 でもわずかに鳴る。
// 脇 ÷ 中央は BLEND 0 で 0.044、50% で 0.37、75% で 0.74、100% で 1.31。測った値は 0.044・0.371・0.766・1.31）。
// 全体の大きさは 2 乗和の平方根でそろえる（UNI 1 と同じ大きさ）
float unisonGain(int count, bool center, float blend)
{
    if (count <= 1)
        return 1.0f;
    if (count == 2)
        return 1.0f / std::sqrt(2.0f);
    const float b = juce::jlimit(0.0f, 1.0f, blend);
    const float c = 1.0f - 0.555f * b * b;
    const float s = std::sin(juce::MathConstants<float>::halfPi * b);
    const float d = 0.585f * (0.076f + 0.924f * s * s);
    const int centers = count % 2 == 1 ? 1 : 2;
    const float squares = (float) centers * c * c + (float) (count - centers) * d * d;
    return (center ? c : d) / std::sqrt(juce::jmax(1e-6f, squares));
}

// WIDTH の左右：Serum 2 を測った順。低い方から 右・左・右…、上半分は下半分の鏡（高さが ±同じボイスは反対の側）。
// 奇数の真ん中は中央。偶数では真ん中の 2 つも左右に分かれる
float unisonSide(int count, float position)
{
    if (count <= 1)
        return 0.0f;
    const int k = (int) std::lround((position + 1.0f) * 0.5f * (float) (count - 1));   // 低い方から 0, 1, …
    if (count % 2 == 1 && k == (count - 1) / 2)
        return 0.0f;
    const auto lower = [](int i) { return i % 2 == 0 ? 1.0f : -1.0f; };   // 右 +1、左 −1
    return k <= (count - 1) / 2 ? lower(k) : -lower(count - 1 - k);
}

// デチューン（DET 0〜1）：一番外のボイスのずれ（半音）。Serum 2 の Linear を測った形：RANGE 2 半音 × 位置^2.5
// （位置 0.5 で 35.4 セント、0.25 で 6.25 セント、1 で 200 セント）。内側はセントで等間隔
float unisonOuterSemitones(float detune)
{
    return 2.0f * std::pow(juce::jlimit(0.0f, 1.0f, detune), 2.5f);
}

void Engine::prepare(double hostSampleRate, int)
{
    hostRate = hostSampleRate;
    for (auto& v : voices)
    {
        v.kill();
        v.setSampleRate(hostSampleRate);
    }
    stretchPool.prepare(hostSampleRate);
    fadeScratch.setSize(2, 2048);
    masterGain.reset(hostSampleRate, 0.02);
    masterGain.setCurrentAndTargetValue(masterGain.getTargetValue());
}

void Engine::setMaterial(MaterialPtr material, int layer)
{
    at(layer).material.store(std::move(material));
}

void Engine::startPreview(juce::int64 from, juce::int64 to, int layer)
{
    previewLayer = juce::jlimit(0, numLayers - 1, layer);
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
        previewMaterial = at(previewLayer.load()).material.load();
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

int Engine::activeVoiceCount() const
{
    int n = 0;
    for (auto& v : voices)
        n += v.isActive() && ! v.isFading() ? 1 : 0;
    return n;
}

// 同時発音数はノートの数（ユニゾンのボイスは数えない。Serum と同じ）。超えるなら一番古いノートのボイスを全部、5 ms で消し始める。
// 置き場（kMaxVoices）が足りないときも、古いノートから消して空ける
void Engine::limitNotes(int incomingVoices)
{
    const auto fade = (int) (stealFadeMs * 0.001 * hostRate);
    for (int guard = 0; guard < kMaxVoices; ++guard)
    {
        std::array<std::uint64_t, kMaxVoices> serials {};
        int notes = 0, free = 0;
        std::uint64_t oldest = 0;
        for (auto& v : voices)
        {
            if (! v.isActive())
            {
                ++free;
                continue;
            }
            if (v.isFading() || v.noteSerial() == currentNoteSerial)   // 今鳴らし始めるノート（ほかのレイヤー）は数えない
                continue;
            bool seen = false;
            for (int i = 0; i < notes && ! seen; ++i)
                seen = serials[(size_t) i] == v.noteSerial();
            if (! seen)
                serials[(size_t) notes++] = v.noteSerial();
            if (oldest == 0 || v.noteSerial() < oldest)
                oldest = v.noteSerial();
        }
        if (notes < maxVoices && free >= incomingVoices)
            return;
        if (oldest == 0)
            return;
        for (auto& v : voices)
            if (v.isActive() && ! v.isFading() && v.noteSerial() == oldest)
                v.beginFadeOut(fade);
        if (notes < maxVoices)   // 置き場が足りないだけなら、消し始めたボイスを claimVoice が使う
            return;
    }
}

SamplerVoice* Engine::claimVoice()
{
    for (auto& v : voices)
        if (! v.isActive())
            return &v;
    // 空きがなければ、消している途中のボイスのうち残りが一番短いもの、それもなければ一番古いボイスを止めて使う
    SamplerVoice* target = nullptr;
    for (auto& v : voices)
        if (v.isFading() && (target == nullptr || v.fadeRemaining() < target->fadeRemaining()))
            target = &v;
    if (target == nullptr)
        for (auto& v : voices)
            if (target == nullptr || v.order() < target->order())
                target = &v;
    if (target != nullptr)
        target->kill();
    return target;
}

void Engine::process(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi)
{
    out.clear();
    for (auto& l : layers)
    {
        l.blockMap = l.regionMap.load();
        l.blockAnalysis = l.analysis.load();
    }
    blockModMap = modMap.load();
    // つなぎが使うソース（使わない ENV 2〜4 は進めない、解析は読まない）
    usedSources.fill(false);
    if (blockModMap != nullptr)
        for (const auto& l : blockModMap->links)
            usedSources[(size_t) l.source] = true;
    // マスターの音量：グローバルのつなぐ先は、最後に鳴らし始めたボイスの値を使う（D-047）。ブロックの頭で 1 回
    {
        SamplerVoice* latest = nullptr;
        for (auto& v : voices)
            if (v.isActive() && (latest == nullptr || v.order() > latest->order()))
                latest = &v;
        float offset = 0.0f;
        if (latest != nullptr)
            offset = modulateVoice(*latest)[(size_t) ModTarget::master];
        else if (blockModMap != nullptr)
        {
            ModSourceValues values;
            fillGlobalSources(values);
            offset = modOffsets(*blockModMap, values)[(size_t) ModTarget::master];
        }
        masterGain.setTargetValue(juce::Decibels::decibelsToGain(modulatedValue(ModTarget::master, masterDb, offset), -60.0f));
    }
    int position = 0;
    const int total = out.getNumSamples();
    for (const auto meta : midi)
    {
        const int when = juce::jlimit(0, total, meta.samplePosition);
        if (when > position)
        {
            render(out, position, when - position);
            position = when;
        }
        eventTime = blockTime + when;
        handle(meta.getMessage());
    }
    if (position < total)
        render(out, position, total - position);
    blockTime += total;
    renderPreview(out);
    // 鳴っている位置（SAMPLE のカーソル。2026-12-13 の指摘「再生中の場所にカーソルを置いて」）：レイヤーごとに一番新しいボイス
    for (int l = 0; l < numLayers; ++l)
    {
        const SamplerVoice* latest = nullptr;
        for (const auto& v : voices)
            if (v.isActive() && ! v.isFading() && v.layer() == l && (latest == nullptr || v.order() > latest->order()))
                latest = &v;
        playheads[(size_t) l].store(latest != nullptr ? (float) latest->playFraction() : -1.0f, std::memory_order_relaxed);
    }

    // マスターの音量（ブロックの中でなめらかに）
    for (int s = 0; s < total; ++s)
    {
        const float g = masterGain.getNextValue();
        for (int c = 0; c < out.getNumChannels(); ++c)
            out.getWritePointer(c)[s] *= g;
    }
}

// modulationStep ごとに区切り、区切りの頭で変調を当てはめてから描く
void Engine::render(juce::AudioBuffer<float>& out, int start, int count)
{
    // つなぎがなければ値は動かないので、区切らずに描く（M4 までと同じ重さ）
    const bool modulated = blockModMap != nullptr && !blockModMap->links.empty();
    while (count > 0)
    {
        const int n = modulated ? juce::jmin(count, modulationStep) : count;
        modulateVoices(n);
        // 粒の全体の上限（Serum 2 の Max Grains と同じ）：区切りの頭で残りを数え、ボイスが粒を作るたびに減らす。
        // 配列の前のボイスが残りを先に取り続けないよう、ボイスごとの取り分（256 ÷ GRAIN で鳴っているボイスの数）も決める
        grainBudget = juce::jmax(0, maxGrainsTotal - activeGrainCount());
        int granular = 0;
        for (auto& v : voices)
            granular += v.isActive() && v.isGranular() ? 1 : 0;
        const int share = juce::jmax(1, maxGrainsTotal / juce::jmax(1, granular));
        for (auto& v : voices)
            v.setGrainShare(share);
        for (auto& v : voices)
        {
            if (! v.isFading())
            {
                v.renderAdd(out, start, n);
                continue;
            }
            // 奪われて消している途中：別の場所に描き、直線で 0 まで下げて足す
            for (int done = 0; done < n && v.isActive();)
            {
                const int m = juce::jmin(n - done, fadeScratch.getNumSamples(), v.fadeRemaining());
                fadeScratch.clear(0, m);
                v.renderAdd(fadeScratch, 0, m);
                for (int c = 0; c < juce::jmin(out.getNumChannels(), fadeScratch.getNumChannels()); ++c)
                {
                    const float* src = fadeScratch.getReadPointer(c);
                    float* dst = out.getWritePointer(c, start + done);
                    for (int i = 0; i < m; ++i)
                        dst[i] += src[i] * v.fadeGain(i);
                }
                v.advanceFade(m);
                done += m;
            }
        }
        start += n;
        count -= n;
    }
}

void Engine::modulateVoices(int samples)
{
    const double seconds = (double) samples / hostRate;
    const auto& map = blockModMap != nullptr ? *blockModMap : emptyModMap;
    for (auto& v : voices)
    {
        if (!v.isActive())
            continue;
        modulateVoice(v);   // ENV 2〜4 の設定と LFO の速さ・FADE IN・DELAY（変調したもの）もここで決まる
        // 求めたあとで、このボイスの LFO と時間を区切りのぶん進める（DELAY のあいだは進めない）
        auto& state = v.modState();
        for (size_t i = 0; i < map.lfos.size(); ++i)
            if (state.elapsedSec * 1000.0 >= state.lfoDelayMs[i])
                state.lfoPhase[i] += state.lfoHz[i] * seconds;
        state.elapsedSec += seconds;
        v.advanceModEnvelopes(samples, usedSources[(size_t) ModSource::env1 + 1], usedSources[(size_t) ModSource::env1 + 2],
                              usedSources[(size_t) ModSource::env1 + 3]);
    }
    // Sync の LFO は全ボイスで 1 つ。速さは変調しない（つまみの値）
    for (size_t i = 0; i < map.lfos.size(); ++i)
    {
        syncPhase[i] += map.lfos[i].frequency(tempo) * seconds;
        syncPhase[i] -= std::floor(syncPhase[i]);
    }
}

float Engine::lfoGain(double fadeMs, double delayMs, double elapsedSec)
{
    const double ms = elapsedSec * 1000.0 - delayMs;
    if (ms < 0.0)
        return 0.0f;
    if (fadeMs <= 0.0)
        return 1.0f;
    return (float) juce::jmin(1.0, ms / fadeMs);
}

// LFO の速さを変調する。Hz ならつまみの範囲で、拍に合わせるときは長さの番号（0〜8）の割合で動かす
double Engine::modulatedLfoHz(const LfoSpec& lfo, float offset, double bpm)
{
    if (offset == 0.0f)
        return lfo.frequency(bpm);
    if (lfo.timing == LfoSpec::hz)
        return LfoSpec::frequencyOf(lfo.timing, modulatedValue(lfoTarget(0, 0), lfo.rateHz, offset), lfo.division, bpm);
    const int division = juce::roundToInt(juce::jlimit(0.0f, 1.0f, (float) lfo.division / 8.0f + offset) * 8.0f);
    return LfoSpec::frequencyOf(lfo.timing, lfo.rateHz, division, bpm);
}

AdsrSettings Engine::modulatedEnvelope(AdsrSettings e, int env, const std::array<float, modTargetCount>& offsets)
{
    const auto off = [&](int stage) { return offsets[(size_t) envTarget(env, stage)]; };
    e.attackSec = modulatedValue(envTarget(env, 0), e.attackSec * 1000.0f, off(0)) / 1000.0f;
    e.decaySec = modulatedValue(envTarget(env, 1), e.decaySec * 1000.0f, off(1)) / 1000.0f;
    e.sustainLevel = modulatedValue(envTarget(env, 2), e.sustainLevel, off(2));
    e.releaseSec = modulatedValue(envTarget(env, 3), e.releaseSec * 1000.0f, off(3)) / 1000.0f;
    return e;
}

ModSourceValues Engine::voiceSources(SamplerVoice& v) const
{
    ModSourceValues values;
    fillGlobalSources(values);
    const auto& state = v.modState();
    values.set(ModSource::env1, v.ampLevel());
    for (int i = 0; i < 3; ++i)
        values.set((ModSource) ((int) ModSource::env1 + 1 + i), v.modEnvLevel(i));
    values.set(ModSource::velocity, v.noteVelocity());
    values.set(ModSource::note, juce::jlimit(0.0f, 1.0f, (float) v.note() / 127.0f));
    values.set(ModSource::random, state.random);
    for (size_t i = 0; i < blockModMap->lfos.size(); ++i)
    {
        const auto& lfo = blockModMap->lfos[i];
        const auto source = (ModSource) ((int) ModSource::lfo1 + (int) i);
        if (!usedSources[(size_t) source])
            continue;   // どのつなぎも使わない LFO は求めない（位相は進める）
        const float gain = lfoGain(state.lfoFadeMs[i], state.lfoDelayMs[i], state.elapsedSec);
        const float y = lfo.mode == LfoSpec::sync ? values.uni[(size_t) source]
                                                  : lfo.valueAt(state.lfoPhase[i], lfo.mode == LfoSpec::envelope);
        values.setScaled(source, y, gain);
    }
    // 解析のソース（D-044）：今読んでいる所の音量（−60〜0 dB を 0〜1）、有声か、代表ピッチからのずれ（±1 半音を 0〜1）
    const bool wantsAnalysis = usedSources[(size_t) ModSource::loudness] || usedSources[(size_t) ModSource::voiced]
                               || usedSources[(size_t) ModSource::pitchDrift];
    if (const auto* a = wantsAnalysis ? v.matchingAnalysis() : nullptr; a != nullptr && a->frameCount() > 0)
    {
        const int frame = a->frameAt((int) v.playPosition());
        values.set(ModSource::loudness, juce::jlimit(0.0f, 1.0f, (a->loudnessDb[(size_t) frame] + 60.0f) / 60.0f));
        const float hz = a->f0[(size_t) frame];
        values.set(ModSource::voiced, hz > 0.0f ? 1.0f : 0.0f);
        const float centre = v.region().pitchHz;
        const float drift = hz > 0.0f && centre > 0.0f ? 12.0f * std::log2(hz / centre) : 0.0f;
        values.set(ModSource::pitchDrift, juce::jlimit(0.0f, 1.0f, 0.5f + 0.5f * drift));
    }
    else
        values.set(ModSource::pitchDrift, 0.5f);
    return values;
}

void Engine::fillGlobalSources(ModSourceValues& values) const
{
    for (int i = 0; i < 8; ++i)
        values.set((ModSource) ((int) ModSource::macro1 + i), juce::jlimit(0.0f, 1.0f, macros[(size_t) i]));
    values.set(ModSource::modWheel, modWheel);
    values.set(ModSource::aftertouch, aftertouch);
    values.uni[(size_t) ModSource::pitchBend] = (pitchBend + 1.0f) * 0.5f;   // 両側はそのまま -1〜1
    values.bi[(size_t) ModSource::pitchBend] = pitchBend;
    if (blockModMap != nullptr)
        for (size_t i = 0; i < blockModMap->lfos.size(); ++i)
            if (const auto& lfo = blockModMap->lfos[i]; lfo.mode == LfoSpec::sync)
                values.set((ModSource) ((int) ModSource::lfo1 + (int) i), lfo.valueAt(syncPhase[i], false));
}

std::array<float, modTargetCount> Engine::modulateVoice(SamplerVoice& v)
{
    std::array<float, modTargetCount> offsets {};
    if (blockModMap != nullptr && !blockModMap->links.empty())
        offsets = modOffsets(*blockModMap, voiceSources(v));
    const int layer = v.layer();
    const auto& l = at(layer);
    // つなぐ先は、ボイスのレイヤーのつまみ（M6）
    const auto knob = [&offsets, layer](ModTarget t) { return offsets[(size_t) layerTarget(layer, t)]; };
    const auto& map = blockModMap != nullptr ? *blockModMap : emptyModMap;
    auto& state = v.modState();

    // 高さ（FIN・CRS、ユニゾンの DET：位置 × ±50 セント）
    PitchSettings p = l.pitch;
    p.fineCents = modulatedValue(ModTarget::fin, l.pitch.fineCents, knob(ModTarget::fin));
    p.coarseSemitones = modulatedValue(ModTarget::crs, l.pitch.coarseSemitones, knob(ModTarget::crs));
    const float detune = modulatedValue(ModTarget::detune, l.unison.detune * 100.0f, knob(ModTarget::detune)) / 100.0f;
    v.setRatio(playbackRatio(computeSemitoneOffset(p, v.pitchNote(), pitchBend) + v.region().tuneSemitones
                                 + state.unisonPosition * unisonOuterSemitones(detune),   // Serum 2 の Linear（RANGE 2 半音）
                             v.materialSampleRate(), hostRate));
    // 音量・PAN（スライスの VOL・PAN は全体のつまみに足す。04 §3.1）、ユニゾンの SPREAD：位置 × 左右いっぱい
    const float spread = modulatedValue(ModTarget::spread, l.unison.spread * 100.0f, knob(ModTarget::spread)) / 100.0f;
    // ユニゾンの大きさ（BLEND）と左右（WIDTH）。Vital の形（§1-1）
    const float blend = modulatedValue(ModTarget::blend, l.unison.blend * 100.0f, knob(ModTarget::blend)) / 100.0f;
    const float unisonDb = juce::Decibels::gainToDecibels(unisonGain(state.unisonCount, state.unisonCenter, blend), -100.0f);
    LayerMix mix { modulatedValue(ModTarget::vol, l.mix.volumeDb, knob(ModTarget::vol)) + unisonDb,
                   modulatedValue(ModTarget::pan, l.mix.pan, knob(ModTarget::pan))
                       + unisonSide(state.unisonCount, state.unisonPosition) * spread * 100.0f };
    applyMix(v, v.region(), mix);
    // ENV 1 の時間（鳴らしているセットのもの）と ENV 2〜4
    v.setEnvelope(modulatedEnvelope(envelopeFor(v.region()), 0, offsets));
    std::array<AdsrSettings, 3> envs;
    for (int i = 0; i < 3; ++i)
        envs[(size_t) i] = modulatedEnvelope(map.envs[(size_t) i], i + 1, offsets);
    v.setModEnvelopes(envs);
    // LFO の速さ・FADE IN・DELAY（ボイスごと）
    for (int i = 0; i < (int) map.lfos.size(); ++i)
    {
        const auto& lfo = map.lfos[(size_t) i];
        state.lfoHz[(size_t) i] = modulatedLfoHz(lfo, offsets[(size_t) lfoTarget(i, 0)], tempo);
        state.lfoFadeMs[(size_t) i] = modulatedValue(lfoTarget(i, 1), lfo.fadeMs, offsets[(size_t) lfoTarget(i, 1)]);
        state.lfoDelayMs[(size_t) i] = modulatedValue(lfoTarget(i, 2), lfo.delayMs, offsets[(size_t) lfoTarget(i, 2)]);
    }
    // 再生のしかた（SPEED・KEEP・SHIFT・FRAME。パラメータは %、ボイスは 0〜1 の倍率）
    PlaybackSettings s = l.playback;
    s.speed = modulatedValue(ModTarget::speed, l.playback.speed * 100.0f, knob(ModTarget::speed)) / 100.0f;
    s.formantKeep = modulatedValue(ModTarget::keep, l.playback.formantKeep * 100.0f, knob(ModTarget::keep)) / 100.0f;
    s.formantShift = modulatedValue(ModTarget::shift, l.playback.formantShift, knob(ModTarget::shift));
    // 波形テーブルの位置：素材から作ったテーブルは START（開始位置）の時刻で決め、WT POS（frame）のつまみと変調を足す（2026-12-12）
    s.frame = modulatedValue(ModTarget::frame, l.playback.frame * 100.0f, knob(ModTarget::frame)) / 100.0f;
    // グラニュラーのつまみ（ボイスごとに変調できる）
    const auto& g = l.playback.grain;
    s.grain.sizeMs = modulatedValue(ModTarget::grainSize, g.sizeMs, knob(ModTarget::grainSize));
    s.grain.density = modulatedValue(ModTarget::grainDensity, g.density, knob(ModTarget::grainDensity));
    s.grain.sprayMs = modulatedValue(ModTarget::grainSpray, g.sprayMs, knob(ModTarget::grainSpray));
    s.grain.pitchCents = modulatedValue(ModTarget::grainPitch, g.pitchCents, knob(ModTarget::grainPitch));
    s.grain.pan = modulatedValue(ModTarget::grainPan, g.pan * 100.0f, knob(ModTarget::grainPan)) / 100.0f;
    if (const auto* table = v.getWavetable(); table != nullptr && ! table->frameSources.empty())
        s.frame = (float) juce::jlimit(0.0, 1.0, table->positionForSample(v.playPosition()) + (double) s.frame);
    v.setPlayback(s);
    return offsets;
}

// スライスごとの VOL・PAN は全体のつまみに足す（04 §3.1）
void Engine::applyMix(SamplerVoice& v, const RegionSpec& r, LayerMix mix) const
{
    mix.volumeDb += r.volumeDb;
    mix.pan = juce::jlimit(-100.0f, 100.0f, mix.pan + r.pan);
    const auto [left, right] = layerGains(mix);
    v.setGain(left, right);
}

// ENV 1 のセット B は全レイヤーで共通。モジュレーションと一緒に送る（M6b）。M6a までの保存ではレイヤー 1 のリージョンの並びのもの
const AdsrSettings& Engine::envelopeFor(const RegionSpec& r) const
{
    if (r.envSet != 1)
        return adsr;
    if (blockModMap != nullptr && blockModMap->hasEnvB)
        return blockModMap->envB;
    const auto& map = layers[0].blockMap;
    return map != nullptr ? map->envB : adsr;
}

// 高さはボイスが鳴らしている素材のサンプルレートで決まる（途中で素材を差し替えても、鳴っているボイスは古い素材のまま）。
// 高さ・ベンドは modulateVoices が区切りごとに当てはめる
void Engine::handle(const juce::MidiMessage& m)
{
    if (m.isNoteOn())
    {
        currentNoteSerial = nextNoteSerial++;   // レイヤーをまたいで、このノートのボイスは同じ番号
        noteOn(m.getNoteNumber(), m.getFloatVelocity());
    }
    else if (m.isNoteOff())
        noteOff(m.getNoteNumber());
    else if (m.isPitchWheel())
        pitchBend = normalizePitchWheel(m.getPitchWheelValue());
    else if (m.isControllerOfType(1))
        modWheel = (float) m.getControllerValue() / 127.0f;
    else if (m.isChannelPressure())
        aftertouch = (float) m.getChannelPressureValue() / 127.0f;
    else if (m.isAftertouch())
        aftertouch = (float) m.getAfterTouchValue() / 127.0f;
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

// 鳴らし方のモードは全体で 1 つ（D-054）。モジュレーションと一緒に届く。M6b までの保存ではレイヤー 1 の並びのもの
PlayMode Engine::playMode() const
{
    if (blockModMap != nullptr && blockModMap->hasPlayMode)
        return blockModMap->mode;
    const auto& first = layers[0].blockMap;
    return first != nullptr ? first->mode : PlayMode::keyMap;
}

// オンのレイヤーがそれぞれ鳴らす（M6）。順番のモードはステップ列が決める（各レイヤーの選び方は使わない。D-038）
void Engine::noteOn(int note, float velocity)
{
    noteRandom = random.nextFloat();   // ソース RANDOM（ノートごと。全レイヤー・ユニゾンのボイスで同じ）
    const auto mode = playMode();
    if (mode == PlayMode::sequence)
    {
        sequenceNoteOn(note, velocity);
        return;
    }
    for (int l = 0; l < numLayers; ++l)
        if (layers[(size_t) l].enabled)
            noteOnLayer(l, note, velocity, mode);
}

void Engine::noteOnLayer(int layer, int note, float velocity, PlayMode mode)
{
    const auto& l = at(layer);
    auto material = l.material.load();
    if (material == nullptr || material->audio.getNumSamples() == 0)
    {
        // 素材がなくても、内蔵波形の波形テーブルは鳴らせる（無音の 1 サンプルの素材を代わりに渡す）
        if (l.playback.method != PlaybackMethod::wavetable || l.playback.wave <= 0 || wavetableFor(l) == nullptr)
            return;
        startVoice(layer, note, velocity, silentMaterial, RegionSpec {}, note);
        return;
    }
    // 並びがなければ素材全体
    const auto& map = l.blockMap;
    if (map == nullptr || map->regions.empty())
    {
        startVoice(layer, note, velocity, material, RegionSpec {}, note);
        return;
    }
    if (mode == PlayMode::nearestPitch)
    {
        // 一番近い高さのスライスを、押したキーの高さで鳴らす（D-055。TUNE は判断に含め、鳴らす高さはキーに合わせる）
        if (const auto* found = map->nearest(note))
            startVoice(layer, note, velocity, material, toKeyPitch(*found, 0.0f), note);
        return;
    }
    // キー割り当て：分けたときはキーが合うものだけ（なければ鳴らさない）。スライスは元の高さ（Slicex と同じ）
    if (const auto* found = map->find(note))
        startVoice(layer, note, velocity, material, *found, map->sliced ? l.pitch.rootNote : note);
}

// 順番（04 §3.4）。C0〜B0 は位置を 1〜12 にするキースイッチ（音は鳴らさない）。
// 30 ms 以内に押したノートは同じステップを鳴らす（和音の「同じステップ」。D-032）。最後のステップのあとは先頭へ。
// ステップに書いた（レイヤー, スライス）を鳴らす。オフのレイヤー、素材のないレイヤー、数を超えた番号は鳴らさない（D-035）
void Engine::sequenceNoteOn(int note, float velocity)
{
    // ステップ列：全体のもの（M6c）。なければ M6b までの保存のレイヤー 1 のもの（スライスの番号だけ）
    const bool global = blockModMap != nullptr && blockModMap->hasPlayMode;
    const auto& legacy = layers[0].blockMap;
    const int count = global ? (int) blockModMap->steps.size() : (legacy != nullptr ? (int) legacy->steps.size() : 0);
    if (note >= keySwitchLow && note <= keySwitchHigh)
    {
        if (note - keySwitchLow < count)
            sequencePosition = note - keySwitchLow;
        return;
    }
    if (count == 0)
        return;
    const auto chordWindow = (std::int64_t) (0.03 * hostRate);
    int step = lastStep;
    if (lastStep < 0 || eventTime - lastStepTime > chordWindow || lastStep >= count)
    {
        step = juce::jlimit(0, count - 1, sequencePosition.load() % count);
        sequencePosition = (step + 1) % count;
    }
    lastStep = step;
    lastStepTime = eventTime;
    const auto play = [&](const StepSlice& item) {
        if (item.layer < 0 || item.layer >= numLayers)
            return;
        const auto& l = layers[(size_t) item.layer];
        auto material = l.material.load();
        if (! l.enabled || material == nullptr || material->audio.getNumSamples() == 0 || l.blockMap == nullptr)
            return;
        if (item.slice < 0 || item.slice >= (int) l.blockMap->regions.size())
            return;
        const auto& r = l.blockMap->regions[(size_t) item.slice];
        // 高さ（D-112）：初期は C3 で元の高さ（分けないとき・キー割り当てと同じ。キーとの差だけ動かす）。
        // TO KEY のときは、声のあるスライスの代表ピッチを押したキーに合わせる（セリフ歌わせ）
        // （2026-12-13 の指摘「Sequence でスライスを登録すると、スライスせずに鳴らす時と音が全然違う」：前はいつも代表ピッチに合わせていた）
        if (global && blockModMap->sequenceToKey)
            startVoice(item.layer, note, velocity, material, toKeyPitch(r, r.tuneSemitones), note);
        else
            startVoice(item.layer, note, velocity, material, r, note);
    };
    if (global)
        for (const auto& item : blockModMap->steps[(size_t) step])
            play(item);
    else
        for (const int slice : legacy->steps[(size_t) step])
            play({ slice, 0 });
}

// ユニゾン（M3）：音量はリージョンの写しに入れる。ずれ（DET・SPREAD・RAND）はボイスの位置と乱数として持ち、
// 変調した値を modulateVoice と鳴らし始め（RAND）で掛ける（M5）
void Engine::startVoice(int layer, int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote)
{
    const int count = juce::jlimit(1, 16, at(layer).unison.voices);
    limitNotes(count);
    if (count == 1)
    {
        startOneVoice(layer, note, velocity, material, region, pitchNote, 0.0f, random.nextFloat());   // RAND は 1 つでも効く
        return;
    }
    for (int k = 0; k < count; ++k)   // 大きさ（BLEND）と左右（WIDTH）は modulateVoice が位置から決める
    {
        const float position = 2.0f * (float) k / (float) (count - 1) - 1.0f;   // −1〜1
        startOneVoice(layer, note, velocity, material, region, pitchNote, position, random.nextFloat());
    }
}

void Engine::startOneVoice(int layer, int note, float velocity, MaterialPtr material, const RegionSpec& region, int pitchNote,
                           float unisonPosition, float startDraw)
{
    // 同時発音数（ノートの数）は startVoice が limitNotes で守る。ここは置き場から 1 つ取るだけ
    SamplerVoice* target = claimVoice();
    if (target == nullptr)
        return;
    target->setNoteSerial(currentNoteSerial);
    const auto& l = at(layer);
    if (l.playback.method == PlaybackMethod::resample && l.playback.stretch && ! l.playback.grain.on)
    {
        // タイムストレッチの置き場を借りる。空きがなければ、計算を待っていない STRETCH のボイスのうち一番古いものを奪う
        int slot = stretchPool.acquire();
        if (slot < 0)
        {
            SamplerVoice* oldest = nullptr;
            for (auto& v : voices)
                if (&v != target && v.isActive() && v.stretchSlotIndex() >= 0 && ! stretchPool.isBusy(v.stretchSlotIndex())
                    && (oldest == nullptr || v.order() < oldest->order()))
                    oldest = &v;
            if (oldest != nullptr)
            {
                oldest->kill();
                slot = stretchPool.acquire();
            }
        }
        if (slot < 0)
            return;   // 全部が鳴らし始めの計算を待っている：このボイスは鳴らさない
        target->attachStretchSlot(slot);
    }
    PitchSettings p = l.pitch;
    const double ratio = playbackRatio(computeSemitoneOffset(p, pitchNote, pitchBend) + region.tuneSemitones,
                                       material->sampleRate, hostRate);
    target->setLayer(layer);
    // 粒の上限：ノート 1 つで maxGrains（ユニゾンでは数で割る。UNI 16 なら 1 ボイス 2 粒）
    target->setGrainCap(SamplerVoice::maxGrains / juce::jlimit(1, 16, l.unison.voices));
    applyMix(*target, region, l.mix);   // 鳴らし始めから、このリージョンの VOL・PAN で（noteOn が今の値を目標の値にそろえる）
    target->setPlayback(l.playback);
    target->setAnalysis(l.blockAnalysis);   // 古い解析の参照はプロセッサも持っているので、ここで解放は起きない
    target->setWavetable(wavetableFor(l));  // 同じく、古い波形テーブルはプロセッサが預かる
    target->setStretch(l.blockMap);         // 古い並びもプロセッサが預かる
    target->noteOn(note, velocity, std::move(material), ratio, envelopeFor(region), nextOrder++, region, pitchNote);
    // モジュレーション（M5）：LFO は最初から、時間は 0 から。乱数はノートごと（ユニゾンのボイスで同じ）
    const auto& map = blockModMap != nullptr ? *blockModMap : emptyModMap;
    auto& state = target->modState();
    state = {};
    state.random = noteRandom;
    state.unisonPosition = unisonPosition;
    state.unisonCount = juce::jlimit(1, 16, l.unison.voices);
    state.unisonCenter = unisonIsCenter(state.unisonCount, unisonPosition);
    state.startDraw = startDraw;
    for (size_t i = 0; i < map.lfos.size(); ++i)   // 最初の区切りまではつまみの値（modulateVoice が変調した値に替える）
    {
        state.lfoHz[i] = map.lfos[i].frequency(tempo);
        state.lfoFadeMs[i] = map.lfos[i].fadeMs;
        state.lfoDelayMs[i] = map.lfos[i].delayMs;
    }
    target->startModEnvelopes(map.envs);
    // 鳴らし始めの値から変調を当てはめ、左右の倍率はなめらかにせずにそろえる
    const auto offsets = modulateVoice(*target);
    target->snapGain();
    // 鳴らし始めの位置：開始位置のばらつき（RAND。最大 50 ms 後ろへ）と、再合成の SCAN（リージョンの中の割合。0 なら開始位置）
    const auto knob = [&offsets, layer](ModTarget t) { return offsets[(size_t) layerTarget(layer, t)]; };
    const float rand = modulatedValue(ModTarget::rand, l.unison.randomStart * 100.0f, knob(ModTarget::rand)) / 100.0f;
    const float scan = modulatedValue(ModTarget::scan, l.playback.scan * 100.0f, knob(ModTarget::scan)) / 100.0f;
    const double from = target->regionStartPosition(), to = target->regionEndPosition();
    double startAt = juce::jmax(from, (double) region.playStart) + startDraw * rand * 0.05 * target->materialSampleRate();
    if (l.playback.method == PlaybackMethod::resynth && scan > 0.0f)
        startAt = from + scan * (to - from);
    if (startDraw > 0.0f || knob(ModTarget::scan) != 0.0f)
        target->moveStart(startAt);
}

void Engine::noteOff(int note)
{
    for (auto& v : voices)
        if (v.isActive() && v.note() == note)
            v.noteOff();
}
} // namespace madizer
