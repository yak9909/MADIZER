#include "core/SamplerVoice.h"

#include <cmath>

namespace madizer
{
void SamplerVoice::setSampleRate(double hostSampleRate)
{
    hostRate = hostSampleRate;
    adsr.setSampleRate(hostSampleRate);
    gainLeft.reset(hostSampleRate, 0.02);
    gainRight.reset(hostSampleRate, 0.02);
}

void SamplerVoice::noteOn(int note, float vel, MaterialPtr m, double r, const AdsrSettings& env, std::uint64_t order,
                          const RegionSpec& region, int pitchNoteToUse)
{
    material = std::move(m);   // 前の素材の参照はプールも持っているので、ここで解放は起きない
    midiNote = note;
    pitchNoteNumber = pitchNoteToUse >= 0 ? pitchNoteToUse : note;
    velocity = vel;
    ratio = r;
    spec = region;
    // 範囲を素材の長さに収める（素材が切り直されて短くなっていても、外を読まない）
    const juce::int64 n = material != nullptr ? material->audio.getNumSamples() : 0;
    const auto start = juce::jlimit<juce::int64>(0, n, region.start);
    const auto end = region.end > start ? juce::jmin(n, region.end) : n;
    position = (double) juce::jlimit(start, juce::jmax(start, end - 1), juce::jmax(region.playStart, start));
    endPosition = (double) end;
    startPosition = (double) start;
    loopStart = (double) juce::jlimit(start, end, region.loopStart);
    loopEnd = (double) juce::jlimit(start, end, region.loopEnd);
    // 開始位置がループより後ろなら、ループには入らない
    looping = region.loop != RegionSpec::Loop::off && loopEnd - loopStart >= 2.0 && position < loopEnd;
    direction = 1;
    released = releaseAtLoop = skipLoop = false;
    psola.reset();
    resynth.reset();
    stretchStarted = sourceEnded = stretchWaiting = false;
    stretchDebt = 0.0;
    tailLeft = 0;
    wavePhase = 0.0;
    // 再合成の SCAN：読み始める位置をリージョンの中でずらす
    if (playback.method == PlaybackMethod::resynth && playback.scan > 0.0f && end > start)
        position = juce::jlimit((double) start, (double) end - 1.0, (double) start + playback.scan * (double) (end - start));
    startOrder = order;
    adsr.reset();
    setEnvelope(env);
    adsr.noteOn();
    gainLeft.setCurrentAndTargetValue(gainLeft.getTargetValue());
    gainRight.setCurrentAndTargetValue(gainRight.getTargetValue());
    active = material != nullptr && end > start;
    if (! active && stretchSlot >= 0 && stretchPool != nullptr)   // 鳴らせないなら借りた置き場を返す
    {
        stretchPool->release(stretchSlot);
        stretchSlot = -1;
    }
}

void SamplerVoice::moveStart(double newPosition)
{
    if (! active)
        return;
    position = juce::jlimit(startPosition, juce::jmax(startPosition, endPosition - 1.0), newPosition);
    looping = spec.loop != RegionSpec::Loop::off && loopEnd - loopStart >= 2.0 && position < loopEnd;
}

void SamplerVoice::setEnvelope(const AdsrSettings& env)
{
    envSettings = env;
    adsr.setSettings(env);
}

void SamplerVoice::release()
{
    if (! isReleasing())
    {
        adsr.noteOff();
        for (auto& e : modEnvs)   // ENV 2〜4 も一緒にリリース（M5）
            e.noteOff();
    }
}

// ノートを離したとき（04 §3.4.2 の表）
void SamplerVoice::noteOff()
{
    if (released || ! active)
        return;
    released = true;
    const bool inLoopPart = looping && position >= loopStart;
    // 波形テーブルや SPEED 0% では読む位置が進まず終わりが来ないので、Trigger でも離したらリリース（鳴りっぱなしにしない）
    if (! spec.trigger || usesWavetable() || stepPerSample() <= 0.0)
    {
        // Gate：すぐリリース。離したら抜けるなら、ループを抜けて残りを鳴らしながら
        release();
        if (spec.exitLoopOnRelease)
        {
            looping = false;
            direction = 1;
        }
        return;
    }
    if (! looping)
        return;   // Trigger でループなし：最後まで鳴らす（終わりから逆算してリリース）
    if (spec.exitLoopOnRelease)
    {
        // ループを抜けて（頭なら飛ばして）残りを最後まで
        if (inLoopPart)
        {
            looping = false;
            direction = 1;
        }
        else
            skipLoop = true;
    }
    else if (inLoopPart)
        release();              // ループを続けながらリリース
    else
        releaseAtLoop = true;   // 頭を最後まで鳴らし、ループに入ったらリリース
}

void SamplerVoice::kill()
{
    active = false;
    stretchWaiting = false;
    if (stretchSlot >= 0 && stretchPool != nullptr)   // 置き場を返す（計算中なら、裏が終わったところで空く）
        stretchPool->release(stretchSlot);
    stretchSlot = -1;
    adsr.reset();
    for (auto& e : modEnvs)
        e.reset();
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

double SamplerVoice::stepPerSample() const
{
    // PSOLA・再合成は長さを SPEED で決め、高さとは別に進む。リサンプル再生は高さの倍率で進む。波形テーブルは進まない
    if (usesWavetable())
        return 0.0;
    if (usesAnalysis() || usesStretch())
        return juce::jmax(0.0, (double) playback.speed) * material->sampleRate / hostRate;
    return ratio;
}

void SamplerVoice::advanceLoop()
{
    if (skipLoop && position >= loopStart)
    {
        position = loopEnd + (position - loopStart);
        skipLoop = false;
        looping = false;
    }
    if (releaseAtLoop && position >= loopStart)
    {
        releaseAtLoop = false;
        release();
    }
    if (looping)
    {
        const double length = loopEnd - loopStart;
        if (spec.loop == RegionSpec::Loop::forward)
        {
            // 進む量がループより長くても外へ抜けないよう、余りで戻す
            if (position >= loopEnd)
                position = loopStart + std::fmod(position - loopStart, length);
        }
        else if (direction > 0 && position >= loopEnd)
        {
            position = juce::jmax(loopStart, loopEnd - std::fmod(position - loopEnd, length));
            direction = -1;
        }
        else if (direction < 0 && position <= loopStart)
        {
            position = juce::jmin(loopEnd, loopStart + std::fmod(loopStart - position, length));
            direction = 1;
        }
    }
    // Trigger：ループしていないとき、範囲の終わりでちょうど 0 になるよう逆算してリリースに入る（D-022）
    if (spec.trigger && ! looping && ! skipLoop && ! isReleasing())
    {
        const double remaining = (endPosition - 1.0 - position) / juce::jmax(1e-9, stepPerSample());
        if (remaining <= (double) envSettings.releaseSec * hostRate)
            release();
    }
}

int SamplerVoice::gatherStretchInput(Stretcher& stretcher, int count)
{
    count = juce::jlimit(0, Stretcher::maxInput, count);
    float* left = stretcher.input(0);
    float* right = stretcher.input(1);
    const int channels = material->audio.getNumChannels();
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    for (int i = 0; i < count; ++i)
    {
        if (sourceEnded || position > last || position < 0.0)
        {
            sourceEnded = true;
            left[i] = right[i] = 0.0f;
            continue;
        }
        left[i] = readChannel(0, position);
        right[i] = channels > 1 ? readChannel(1, position) : left[i];
        // 伸び縮みの印：今いる区間の倍率で、素材を読む速さを割る（D-076。出力の長さが伸びる）
        double advance = 1.0;
        if (stretchMap != nullptr && ! stretchMap->stretch.empty())
            advance = 1.0 / juce::jmax(1e-3, stretchMap->stretchRate(position));
        position += advance * direction;
        advanceLoop();
    }
    return count;
}

// タイムストレッチ（§1-3）：高さは ratio（キー・ピッチ・素材とホストのサンプルレートの違い）、長さは SPEED、
// フォルマントは KEEP（高さを変えても保つ割合）と SHIFT（半音）。鳴らし始めは出力の頭を素材の頭にそろえる
void SamplerVoice::renderStretch(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    const double sourcePerHost = material->sampleRate / hostRate;
    // 出力 1 に対する入力（素材のサンプル）の数。素材とホストのサンプルレートが違っても、SPEED 100% で元の長さ
    const double rate = juce::jmax(0.0, (double) playback.speed) * sourcePerHost;
    auto& stretcher = stretchPool->at(stretchSlot);
    // 裏で鳴らし始めの計算を待っている間は、置き場に触らず無音（ENV も進めない。立ち上がりを削らないため）
    if (stretchWaiting)
    {
        if (! stretchPool->takeReady(stretchSlot))
            return;
        stretchWaiting = false;
    }
    const double pitchScale = ratio / sourcePerHost;
    if (! stretchStarted)
        stretcher.setStereo(material->audio.getNumChannels() > 1);   // モノラルの素材は 1 チャンネルで計算する
    stretcher.setTranspose(ratio);
    // compensate で高さを変えてもフォルマントを保ち、そこから (高さ)^(1 − KEEP) と SHIFT だけ動かす。
    // サンプルレートの違いの分（入力をホストのサンプルレートの音として扱う）も戻す
    const double formant = std::pow(2.0, (double) playback.formantShift / 12.0)
                           * std::pow(pitchScale, 1.0 - (double) playback.formantKeep) * sourcePerHost;
    stretcher.setFormant(formant, true, spec.pitchHz > 0.0f ? (double) spec.pitchHz / material->sampleRate : 0.0);
    if (! stretchStarted)
    {
        stretchStarted = true;
        const int n = stretcher.startLength(juce::jmax(0.01, rate));
        if (stretchPool->requestStart(stretchSlot, gatherStretchInput(stretcher, n)))
        {
            stretchWaiting = true;   // 次のブロックから、計算が終わっていれば鳴らす
            return;
        }
    }
    const int outputChannels = out.getNumChannels();
    int done = 0;
    while (done < numSamples)
    {
        const int n = juce::jmin(numSamples - done, Stretcher::maxOutput);
        stretchDebt += rate * (double) n;
        const int inputs = juce::jmin(Stretcher::maxInput, (int) stretchDebt);
        stretchDebt -= inputs;
        stretcher.process(gatherStretchInput(stretcher, inputs), n);
        if (sourceEnded && tailLeft == 0)
            tailLeft = stretcher.outputLatency() + (int) (0.05 * hostRate);
        const float* l = stretcher.output(0);
        const float* r = stretcher.output(1);
        for (int i = 0; i < n; ++i)
        {
            const float level = velocity * adsr.next();
            const float gl = gainLeft.getNextValue(), gr = gainRight.getNextValue();
            const int s = startSample + done + i;
            if (outputChannels > 0)
                out.addSample(0, s, l[i] * level * gl);
            if (outputChannels > 1)
                out.addSample(1, s, r[i] * level * gr);
            if (sourceEnded && --tailLeft <= 0)
            {
                kill();
                return;
            }
            if (! adsr.isActive())
            {
                kill();
                return;
            }
        }
        done += n;
    }
}

void SamplerVoice::renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    if (!active)
        return;
    if (usesStretch())
    {
        renderStretch(out, startSample, numSamples);
        return;
    }
    const int sourceChannels = material->audio.getNumChannels();
    const int outChannels = out.getNumChannels();
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    const double sourcePerHost = material->sampleRate / hostRate;
    const bool usePsola = playback.method == PlaybackMethod::psola && usesAnalysis();
    const bool useResynth = playback.method == PlaybackMethod::resynth && usesAnalysis();
    const Psola::Source source { &material->audio, analysis.get(), 1.0 / sourcePerHost };
    const bool useWavetable = usesWavetable();
    const double step = stepPerSample();
    // 高さはブロックの中で変わらない（retune はブロックの頭）ので、倍率・フォルマント・波形テーブルの段はここで 1 回だけ決める
    const double pitchScale = ratio / sourcePerHost;   // 高さの倍率（サンプルレートの違いを除く）
    const double formant = (usePsola || useResynth)
                               ? std::pow(2.0, ((double) playback.formantShift
                                                + (1.0 - (double) playback.formantKeep) * 12.0 * std::log2(pitchScale)) / 12.0)
                               : 1.0;
    const double waveFrequency = 261.6255653 * pitchScale;   // 波形テーブル：C3 を基準に、押したキー（と OCT など）の高さ
    const int waveLevel = useWavetable ? Wavetable::levelFor(waveFrequency, hostRate) : 0;
    const Resynth::Source resynthSource { &material->audio, analysis.get(), hostRate };

    for (int s = startSample; s < startSample + numSamples; ++s)
    {
        if (position > last || position < 0.0)
        {
            kill();
            return;
        }
        const float level = velocity * adsr.next();
        const float gl = gainLeft.getNextValue(), gr = gainRight.getNextValue();
        float left = 0.0f, right = 0.0f;
        // 伸び縮みの印：PSOLA・再合成は、今いる区間の倍率で読む速さを割る（高さは変えない。D-076）
        double advance = step;
        if ((usePsola || useResynth) && stretchMap != nullptr && ! stretchMap->stretch.empty())
            advance = step / stretchMap->stretchRate(position);
        if (useWavetable)
        {
            // 波形テーブル：素材の位置は進めない
            left = right = wavetable->readLevel(playback.frame, wavePhase, waveLevel);
            wavePhase += waveFrequency / hostRate;
            wavePhase -= std::floor(wavePhase);
        }
        else if (usePsola)
            psola.next(source, position, advance * direction, pitchScale, formant, left, right);
        else if (useResynth)
            left = right = resynth.next(resynthSource, position, pitchScale, formant);
        else
        {
            left = readChannel(0, position);
            right = sourceChannels > 1 ? readChannel(1, position) : left;
        }
        if (outChannels > 0)
            out.addSample(0, s, left * level * gl);
        if (outChannels > 1)
            out.addSample(1, s, right * level * gr);
        position += advance * direction;
        advanceLoop();
        if (!adsr.isActive())
        {
            kill();
            return;
        }
    }
}
} // namespace madizer
