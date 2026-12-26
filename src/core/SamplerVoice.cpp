#include "core/VoiceDsp.h"
#include "core/SamplerVoice.h"

#include <cmath>
#include <limits>

namespace madizer
{
void SamplerVoice::setSampleRate(double hostSampleRate)
{
    hostRate = hostSampleRate;
    adsr.setSampleRate(hostSampleRate);
    resynth.prepare(hostSampleRate);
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
    fadeExitLeft = 0;
    prepareLoopFade();
    psola.reset();
    resynth.reset();
    resynthStarted = false;
    periodStarted = false;
    stretchStarted = sourceEnded = stretchWaiting = false;
    for (auto& g : grains)
        g.active = false;
    nextOnset = 0.0;   // 最初の粒は鳴らし始めにすぐ作る
    streamWritten = 0;   // CLOUD の流れ（PSOLA・Resynth）は空から
    cloudPrimed = false;
    playheadEnded = false;
    grainRandom.setSeed((juce::int64) order * 7919 + note);   // ボイスごとに種を決める（テストの結果をそろえる）
    stretchDebt = 0.0;
    stretchFed = 0;
    stretchLag = 0;
    stretchHistory[0] = position;
    tailLeft = 0;
    wavePhase = 0.0;
    // 再合成の SCAN：読み始める位置をリージョンの中でずらす
    if (playback.method == PlaybackMethod::resynth && playback.scan > 0.0f && end > start)
        position = juce::jlimit((double) start, (double) end - 1.0, (double) start + playback.scan * (double) (end - start));
    startOrder = order;
    fadeLeft = 0;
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
            beginLoopFadeExit();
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
            beginLoopFadeExit();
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
    fadeLeft = 0;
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

// ---- ループのクロスフェード（2026-12-13 の要望「LOOP はフェードを設定できるように。フェードアウトに入ったら、先にまた再生を
// フェードインから重ねて、切れ目なく自然に」） ----
// SFZ の loop_crossfade（sfizz・OpenMPT）と同じく、ループの終わりの手前 F で、ループの開始の F 手前から読んだ音を重ねる。
// 入ってくる側はループの終わりでちょうど開始に着くので、そこで今まで通り開始へ戻ると切れ目がない（ループの長さは変わらない）。
// 曲線は 2 つの音の相関 r に合わせる（Fink・Holters・Zölzer, DAFx 2016「Signal-matched power-complementary cross-fading」と
// music-dsp のスレッド「Algorithms for finding seamless loops in audio」の式）：入る側 gIn、出る側 gOut を偶の部分 e と奇の部分 o に分け、
// gIn = e + o、gOut = e − o、gIn² + gOut² + 2r·gIn·gOut = 1 になるよう e を決める。r = 1（周期に合わせた候補）なら和が 1 の線形に近く、
// r = 0（無関係）なら等パワー。o は 0.5·sin(π(t − 0.5))（両端で傾き 0）
void SamplerVoice::prepareLoopFade()
{
    loopFadeLength = 0.0;
    loopFadeCorrelation = 1.0f;
    if (material == nullptr || spec.loop != RegionSpec::Loop::forward || spec.loopFade <= 0.0f)
        return;
    const double length = loopEnd - loopStart;
    const double fade = juce::jlimit(0.0f, 1.0f, spec.loopFade) * length;
    if (fade < 2.0)
        return;
    loopFadeLength = fade;
    loopFadeCorrelation = (float) fadeCorrelation(loopEnd, length, fade, startPosition, material->audio.getNumChannels(),
                                                  [this](int c, double pos) { return readChannel(c, pos); });
}

bool SamplerVoice::loopFadeGains(double pos, float& out, float& in) const
{
    if (loopFadeLength <= 0.0 || ! looping || direction < 0 || pos < loopEnd - loopFadeLength || pos >= loopEnd)
        return false;
    const double t = (pos - (loopEnd - loopFadeLength)) / loopFadeLength;
    const double r = (double) loopFadeCorrelation;
    const double o = 0.5 * std::sin(juce::MathConstants<double>::pi * (t - 0.5));
    const double e = std::sqrt(juce::jmax(0.0, (1.0 - 2.0 * o * o * (1.0 - r)) / (2.0 * (1.0 + r))));
    out = (float) (e - o);
    in = (float) (e + o);
    return true;
}

void SamplerVoice::beginLoopFadeExit()
{
    float out = 1.0f, in = 0.0f;
    if (! loopFadeGains(position, out, in))
        return;
    fadeExitOut = out;
    fadeExitIn = in;
    fadeExitOffset = loopEnd - loopStart;
    fadeExitTotal = fadeExitLeft = juce::jmax(1, (int) (0.005 * (material != nullptr ? material->sampleRate : hostRate)));
}

void SamplerVoice::readSource(double pos, float& left, float& right)
{
    const int channels = material->audio.getNumChannels();
    left = readChannel(0, pos);
    right = channels > 1 ? readChannel(1, pos) : left;
    float out = 1.0f, in = 0.0f;
    double offset = loopEnd - loopStart;
    if (fadeExitLeft > 0)
    {
        // ループを抜けた：入ってくる側を 5 ms で消し、出ていく側を 1 へ戻す
        const float k = (float) fadeExitLeft / (float) fadeExitTotal;
        out = 1.0f + (fadeExitOut - 1.0f) * k;
        in = fadeExitIn * k;
        offset = fadeExitOffset;
        --fadeExitLeft;
    }
    else if (! loopFadeGains(pos, out, in))
        return;
    const double incoming = fadeSource(pos, offset, startPosition);
    const float l2 = readChannel(0, incoming);
    const float r2 = channels > 1 ? readChannel(1, incoming) : l2;
    left = out * left + in * l2;
    right = out * right + in * r2;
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
    if (usesAnalysis() || usesStretch() || usesGrain())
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
        else
        {
            // A region's end is exclusive. Fold large advances over both
            // turns, including the case where the loop ends at the file edge.
            const double high = juce::jmin(loopEnd, endPosition - 1.0);
            const double span = high - loopStart;
            if ((direction > 0 && position >= high) || (direction < 0 && position <= loopStart))
            {
                const double phase = std::fmod(direction > 0 ? position - loopStart : 2 * span + loopStart - position, 2 * span);
                direction = phase < span ? 1 : -1;
                position = loopStart + (direction > 0 ? phase : 2 * span - phase);
            }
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
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    for (int i = 0; i < count; ++i)
    {
        if (stretchFed % stretchHistoryStep == 0)
            stretchHistory[(size_t) ((stretchFed / stretchHistoryStep) % stretchHistorySize)] = position;
        ++stretchFed;
        if (sourceEnded || position > last || position < 0.0)
        {
            sourceEnded = true;
            left[i] = right[i] = 0.0f;
            continue;
        }
        readSource(position, left[i], right[i]);   // ループのクロスフェードを含む
        // Keep the input at its native pitch. Markers change the number of frames
        // consumed by the stretcher, never the sample-rate conversion ratio.
        position += material->sampleRate / hostRate * direction;
        advanceLoop();
    }
    return count;
}

// タイムストレッチ（§1-3）：高さはキー（pitchScale。サンプルレートの違いは入力を読み直して済ませる）、長さは SPEED、
// フォルマントは KEEP（高さを変えても保つ割合）と SHIFT（半音）。鳴らし始めは出力の頭を素材の頭にそろえる
void SamplerVoice::renderStretch(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    const double sourcePerHost = material->sampleRate / hostRate;
    // 出力 1 に対する入力の数。入力はホストのサンプルレートに読み直してあるので、SPEED そのもの（100% で元の長さ）
    const double speed = juce::jmax(0.0, (double) playback.speed);
    const bool mapped = stretchMap != nullptr && ! stretchMap->stretch.empty();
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
    stretcher.setTranspose(pitchScale, voiceTonalityLimit(hostRate, playback.formantKeep));
    // compensate で高さを変えてもフォルマントを保ち、そこから (高さ)^(1 − KEEP) と SHIFT だけ動かす
    const double formant = std::pow(2.0, (double) playback.formantShift / 12.0)
                           * std::pow(pitchScale, 1.0 - (double) playback.formantKeep);
    // フォルマントが高さと一緒に動くだけ（KEEP 0%・SHIFT 0）なら、包絡の補正を回さない（補正は音を濁らせ、重い）
    const bool moveWithPitch = playback.formantKeep <= 0.0f && std::abs(playback.formantShift) < 1e-3f;
    if (moveWithPitch)
        stretcher.setFormant(1.0, false, 0.0);
    else
        stretcher.setFormant(formant, true, spec.pitchHz > 0.0f ? (double) spec.pitchHz / hostRate : 0.0);   // 入力はホストのレート
    // The input head runs ahead of the analysis frame by inputLatency().
    // Look up the marker at the frame centre, including across loop wraps.
    const auto frameRate = [&]() {
        if (! mapped)
            return speed;
        const auto centre = juce::jmax<std::int64_t>(0, stretchFed - stretcher.inputLatency());
        const double at = stretchFed == 0 ? position : stretchHistory[(size_t) ((centre / stretchHistoryStep) % stretchHistorySize)];
        return juce::jlimit(0.0, 8.0, speed / stretchMap->stretchRate(at));
    };
    if (! stretchStarted)
    {
        stretchStarted = true;
        const int n = stretchLag = stretcher.startLength(juce::jmax(0.01, frameRate()));
        if (stretchPool->requestStart(stretchSlot, gatherStretchInput(stretcher, n)))
        {
            stretchWaiting = true;   // 次のブロックから、計算が終わっていれば鳴らす
            return;
        }
    }
    const int outputChannels = out.getNumChannels();
    // フォルマントを保って高くすると、包絡の下の倍音が減って小さく聞こえる。PSOLA・再合成と同じく √(高さの倍率) を KEEP の割合だけ掛ける（D-094）
    const float keepGain = moveWithPitch ? 1.0f
                                         : (float) std::pow(juce::jlimit(0.25, 4.0, pitchScale), 0.5 * (double) playback.formantKeep);
    int done = 0;
    while (done < numSamples)
    {
        const double rate = frameRate();
        stretchLag = stretcher.startLength(juce::jmax(0.01, rate));
        const int n = juce::jmin(numSamples - done, mapped ? 64 : Stretcher::maxOutput);
        stretchDebt += rate * (double) n;
        const int inputs = juce::jmin(Stretcher::maxInput, (int) stretchDebt);
        stretchDebt -= inputs;
        stretcher.process(gatherStretchInput(stretcher, inputs), n);
        if (sourceEnded && tailLeft == 0)
            // 素材の終わりが出てくるまで：出力側の遅れ ＋ 入力側の遅れ（入力のサンプル ÷ 速さ）＋ 50 ms
            tailLeft = stretcher.outputLatency() + (int) (stretcher.inputLatency() / juce::jmax(0.05, rate)) + (int) (0.05 * hostRate);
        const float* l = stretcher.output(0);
        const float* r = stretcher.output(1);
        for (int i = 0; i < n; ++i)
        {
            const float level = velocity * adsr.next() * keepGain;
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

void SamplerVoice::methodSample(double advance, double pitchScale, double formant, float& left, float& right)
{
    const double sourcePerHost = material->sampleRate / hostRate;
    if (playback.method == PlaybackMethod::psola)
    {
        const Psola::Source source { &material->audio, analysis.get(), 1.0 / sourcePerHost };
        float dryLeft = 0.0f, dryRight = 0.0f;
        readSource(position, dryLeft, dryRight);   // D-115
        psola.next(source, position, advance, pitchScale, formant, dryLeft, dryRight, left, right);
        return;
    }
    const HarmonicModel* model = analysis->harmonic.get();
    if (model == nullptr)   // 倍音のモデルがまだない（解析中）：元の音を読む（renderAdd と同じ）
    {
        readSource(position, left, right);
        return;
    }
    if (! resynthStarted)
    {
        resynth.start(*model, position, advance >= 0.0 ? 1 : -1);
        resynthStarted = true;
    }
    Resynth::Settings s;
    s.pitchScale = pitchScale;
    s.formant = formant;
    s.sourcePerHost = sourcePerHost;
    s.harmonics = playback.harmonics;
    s.noise = playback.noise;
    resynth.next(*model, position, advance, s, left, right);
}

float SamplerVoice::readStream(int channel, double at) const
{
    // 書いた所より前（リングに残っている所）だけを読む（4 点のエルミート補間）
    const auto& ring = streamRing[(size_t) channel];
    const auto i = (std::int64_t) std::floor(at);
    if (i - 1 < 0 || i + 2 >= streamWritten || streamWritten - (i - 1) > streamRingSize)
        return 0.0f;
    const float t = (float) (at - (double) i);
    constexpr std::int64_t mask = streamRingSize - 1;
    const float y0 = ring[(size_t) ((i - 1) & mask)], y1 = ring[(size_t) (i & mask)], y2 = ring[(size_t) ((i + 1) & mask)],
                y3 = ring[(size_t) ((i + 2) & mask)];
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

int SamplerVoice::activeGrainCount() const
{
    int n = 0;
    for (auto& g : grains)
        n += g.active ? 1 : 0;
    return n;
}

SamplerVoice::Grain* SamplerVoice::spawnGrain(int cap)
{
    if (activeGrainCount() >= cap || (grainBudget != nullptr && *grainBudget <= 0))
        return nullptr;   // 上限なら作らない（鳴っている粒は止めない。Bencina 2006 の Limiting Grain Polyphony）
    if (grainBudget != nullptr)
        --*grainBudget;
    for (auto& g : grains)
    {
        if (g.active)
            continue;
        const auto& s = playback.grain;
        const double sourceRate = material->sampleRate;
        g.length = juce::jmax(2, (int) std::lround((double) s.sizeMs * 0.001 * hostRate));
        if (grainUsesMethod())
        {
            const double cents = (double) s.pitchCents * (2.0 * grainRandom.nextDouble() - 1.0);
            // PSOLA・Resynth（2026-12-13）：粒は、ボイスが鳴らした流れ（高さ・フォルマントは方式が決めたもの）から読む。
            // 流れはまだ先が書かれていないので、SPRAY は過去の側だけ（0〜SPRAY 前）。PITCH は流れを読む速さ。
            // 速く読む粒は書く所に追いつかないよう、その分だけ前から読み始める。リングに収まらなければ粒を短くする
            g.rate = std::pow(2.0, cents / 1200.0);
            const double room = (double) streamRingSize - 16.0;
            double delay = (double) s.sprayMs * 0.001 * hostRate * grainRandom.nextDouble();
            const auto need = [&g](double d) { return d + 4.0 + (double) g.length * std::abs(g.rate - 1.0); };
            if (need(delay) > room)
                delay = juce::jmax(0.0, room - need(0.0));
            if (need(delay) > room)
                g.length = juce::jmax(2, (int) ((room - 4.0) / juce::jmax(1e-6, std::abs(g.rate - 1.0))));
            if (g.rate > 1.0)
                delay += (double) g.length * (g.rate - 1.0);
            g.position = (double) streamWritten - 4.0 - delay;
        }
        else
        {
            // 乱数を引く順番は前と同じ（SPRAY、PITCH）。同じ種で同じ粒になる
            const double spray = (double) s.sprayMs * 0.001 * sourceRate * (2.0 * grainRandom.nextDouble() - 1.0);
            g.position = juce::jlimit(startPosition, juce::jmax(startPosition, endPosition - 1.0), position + spray);
            const double cents = (double) s.pitchCents * (2.0 * grainRandom.nextDouble() - 1.0);
            g.rate = ratio * std::pow(2.0, cents / 1200.0);
        }
        g.age = 0;
        const double step = juce::MathConstants<double>::twoPi / (double) g.length;
        g.cosStep = std::cos(step);
        g.sinStep = std::sin(step);
        g.cosPhase = std::cos(0.5 * step);   // 窓は (age + 0.5) / length の位置
        g.sinPhase = std::sin(0.5 * step);
        // 左右のばらつき（等パワー。0 で中央）
        const double side = (double) s.pan * (2.0 * grainRandom.nextDouble() - 1.0);
        const double angle = (side + 1.0) * juce::MathConstants<double>::pi * 0.25;
        g.left = (float) (std::cos(angle) * juce::MathConstants<double>::sqrt2);
        g.right = (float) (std::sin(angle) * juce::MathConstants<double>::sqrt2);
        g.gain = 1.0f;
        g.active = true;
        return &g;
    }
    return nullptr;
}

// グラニュラー（設計書 2026-12-12-granular-design.md）：再生位置は SPEED で進み、粒は再生位置（＋SPRAY）から高さの倍率で読む
void SamplerVoice::renderGrain(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    const auto& s = playback.grain;
    const int sourceChannels = material->audio.getNumChannels();
    const int outChannels = out.getNumChannels();
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    const double step = stepPerSample();
    const double density = juce::jmax(0.1, (double) s.density);
    const double interval = hostRate / density;   // 粒の間隔の平均（出力のサンプル数）
    // 粒の重なりの数（平均）で割る：粒どうしは位相がそろわないので、大きさは √(重なり) で増える（Beads と同じ考え方）。
    // ハン窓の 2 乗の平均 3/8 も割り、GRAIN のオン・オフで大きさをそろえる。重なりが 1 より少ないまばらな粒は、それ以上は上げない
    const float norm = (float) (1.0 / std::sqrt(0.375 * juce::jmax(1.0, density * (double) s.sizeMs * 0.001)));
    // PSOLA・Resynth（2026-12-13）：再生位置をその方式で鳴らして流れに書き、粒は流れから読む
    const bool stream = grainUsesMethod();
    const double sourcePerHost = material->sampleRate / hostRate;
    const double pitchScale = ratio / sourcePerHost;
    const double formant = std::pow(2.0, ((double) playback.formantShift
                                          + (1.0 - (double) playback.formantKeep) * 12.0 * std::log2(juce::jmax(1e-6, pitchScale))) / 12.0);
    constexpr std::int64_t ringMask = streamRingSize - 1;
    for (int t = startSample; t < startSample + numSamples; ++t)
    {
        if (! playheadEnded && (position > last || position < 0.0))
            playheadEnded = true;
        // 再生位置の進み：伸び縮みの印は今いる区間の倍率で割る（長さが伸びる。D-076）
        double advance = step;
        if (stretchMap != nullptr && ! stretchMap->stretch.empty())
            advance = step / juce::jmax(1e-3, stretchMap->stretchRate(position));
        if (stream)
        {
            float sl = 0.0f, sr = 0.0f;
            if (! playheadEnded)
                methodSample(advance * direction, pitchScale, formant, sl, sr);
            streamRing[0][(size_t) (streamWritten & ringMask)] = sl;
            streamRing[1][(size_t) (streamWritten & ringMask)] = sr;
            ++streamWritten;
        }
        // 鳴らし始めの粒（2026-12-13 の指摘「アタックが不安定」「再生位置からズレた所から」：前は最初の粒もハン窓の 0 から立ち上がり、
        // SPRAY で START からずれ、粒の間隔も乱数なので、頭 10 ms が元の音より −25 dB 小さく、押すたびに違った）。
        // 1 つ目は SPRAY なしでちょうど START から、窓の真ん中（一番大きい所）から始め、重なりがそろうまでの分を倍率で補う
        if (! cloudPrimed && ! playheadEnded)
        {
            cloudPrimed = true;
            if (auto* g = spawnGrain(juce::jmin(grainCap, grainShare)))
            {
                g->position = stream ? (double) streamWritten - 4.0 : position;
                g->rate = stream ? 1.0 : ratio;
                const int full = g->length, skip = full / 2;
                g->length = full - skip;   // 残りは窓の後半（1 サンプルの回し方 cosStep・sinStep は窓全体のまま）
                const double angle = juce::MathConstants<double>::twoPi * ((double) skip + 0.5) / (double) full;
                g->cosPhase = std::cos(angle);
                g->sinPhase = std::sin(angle);
                g->left = g->right = 1.0f;
                g->gain = juce::jmin(3.0f, 1.0f / norm);
            }
        }
        if (! playheadEnded)
        {
            nextOnset -= 1.0;
            while (nextOnset <= 0.0)
            {
                spawnGrain(juce::jmin(grainCap, grainShare));
                // SYNC：一定の間隔。オフ：平均 interval の指数分布の乱数（Bencina：-log(random) / D）
                nextOnset += s.sync ? interval : -std::log(juce::jmax(1e-6, 1.0 - grainRandom.nextDouble())) * interval;
                if (nextOnset < 1.0 && ! s.sync && interval >= 1.0)
                    nextOnset = juce::jmax(nextOnset, 0.5);   // 同じサンプルにいくつも作りすぎない
            }
        }
        float left = 0.0f, right = 0.0f;
        int alive = 0;
        for (auto& g : grains)
        {
            if (! g.active)
                continue;
            const float w = 0.5f * (1.0f - (float) g.cosPhase);
            const double c = g.cosPhase * g.cosStep - g.sinPhase * g.sinStep;
            g.sinPhase = g.sinPhase * g.cosStep + g.cosPhase * g.sinStep;
            g.cosPhase = c;
            const float wg = w * g.gain;
            if (stream)
            {
                left += wg * g.left * readStream(0, g.position);
                right += wg * g.right * readStream(1, g.position);
            }
            else if (g.position >= startPosition && g.position < endPosition)
            {
                const float l = readChannel(0, g.position);
                const float r = sourceChannels > 1 ? readChannel(1, g.position) : l;
                left += wg * g.left * l;
                right += wg * g.right * r;
            }
            g.position += g.rate;
            if (++g.age >= g.length)
                g.active = false;
            else
                ++alive;
        }
        const float level = velocity * adsr.next() * norm;
        const float gl = gainLeft.getNextValue(), gr = gainRight.getNextValue();
        if (outChannels > 0)
            out.addSample(0, t, left * level * gl);
        if (outChannels > 1)
            out.addSample(1, t, right * level * gr);
        if (! playheadEnded)
        {
            position += advance * direction;
            advanceLoop();
        }
        if (! adsr.isActive() || (playheadEnded && alive == 0))
        {
            kill();
            return;
        }
    }
}

void SamplerVoice::renderPeriodGrain(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    // GRAIN の PERIOD：ゾーンの中の 1 周期の粒を、キーを押している間ずっと並べる（SPEED・ループ・範囲の終わりは関係しない）
    PeriodGrain::Source source;
    source.audio = &material->audio;
    source.analysis = analysis.get();
    source.hostRate = hostRate;
    // Resynth：粒の 1 周期を倍音の表から作る（HARM が効く。2026-12-13）
    source.harmonic = playback.method == PlaybackMethod::resynth;
    source.harmonics = playback.harmonics;
    if (stretchMap != nullptr)
    {
        source.zoneStart = stretchMap->grainZoneStart;
        source.zoneEnd = stretchMap->grainZoneEnd;
    }
    if (! periodStarted)
    {
        // 種はボイスごとに変える（ユニゾンのボイスが違う粒を選ぶ）
        const bool ok = periodGrain.start(source, position,
                                          (std::uint32_t) (startOrder * 2654435761u) ^ (std::uint32_t) (mod.random * 1.0e6f) ^ 0x5bd1e995u);
        periodStarted = true;
        // LOOP と同じく、START から普通に再生し、ゾーンの最初の印（GRAIN IN）に着いたら粒に切り替える（2026-12-13 の指摘
        // 「GRAIN がオンだと再生位置から再生されない。GRAIN ゾーンの再生しかされない」）。START がゾーンの中・後ならすぐ粒。
        // ゾーンに鳴らせる周期がなければ、最後まで普通に再生する
        // START がゾーンの中でも、次の印までは普通に鳴らす（いきなり印へ跳ばない。2026-12-13）
        periodLeadIn = ! ok || position < periodGrain.firstGrainMark();
        periodLeadEnd = ok ? periodGrain.firstGrainMark() : std::numeric_limits<double>::max();
        periodCross = 0;
    }
    const double sourcePerHost = material->sampleRate / hostRate;
    const double pitchScale = ratio / sourcePerHost;
    const double formant = std::pow(2.0, ((double) playback.formantShift
                                          + (1.0 - (double) playback.formantKeep) * 12.0 * std::log2(juce::jmax(1e-6, pitchScale))) / 12.0);
    const int outChannels = out.getNumChannels();
    const int sourceChannels = material->audio.getNumChannels();
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    // ゾーンまでの再生：Resample は普通のリサンプル再生（高さの倍率で進む）。PSOLA・Resynth はその方式で、SPEED で進み、
    // 高さはキー、フォルマントは KEEP・SHIFT（ゾーンの粒と同じ。2026-12-13）
    const bool viaMethod = grainUsesMethod();
    const double methodStep = viaMethod ? juce::jmax(0.0, (double) playback.speed) * sourcePerHost : 0.0;
    const auto leadStep = [&] {
        if (! viaMethod)
            return ratio;
        if (stretchMap != nullptr && ! stretchMap->stretch.empty())
            return methodStep / juce::jmax(1e-3, stretchMap->stretchRate(position));
        return methodStep;
    };
    const auto leadSample = [&](double advance, float& l, float& r) {
        if (viaMethod)
            methodSample(advance, pitchScale, formant, l, r);
        else
        {
            l = readChannel(0, position);
            r = sourceChannels > 1 ? readChannel(1, position) : l;
        }
    };
    const int crossLength = juce::jmax(1, (int) (0.01 * hostRate));   // 普通の再生から粒へ 10 ms で入れ替える
    for (int t = startSample; t < startSample + numSamples; ++t)
    {
        float left = 0.0f, right = 0.0f;
        if (periodLeadIn)
        {
            if (position > last)
            {
                kill();
                return;
            }
            const double step = leadStep();
            leadSample(step, left, right);
            position += step;
            if (position >= periodLeadEnd)
            {
                periodLeadIn = false;
                periodCross = crossLength;
            }
        }
        else
        {
            periodGrain.next(source, playback.grain.periodSettings, pitchScale, formant, left, right);
            if (periodCross > 0)
            {
                // 粒の最初の周期はゾーンの最初の印から読むので、±0 では普通の再生とほぼ同じ波形。念のため 10 ms で入れ替える
                const float c = 1.0f - (float) periodCross / (float) crossLength;
                float l = 0.0f, r = 0.0f;
                const double step = leadStep();
                if (position <= last)
                    leadSample(step, l, r);
                left = c * left + (1.0f - c) * l;
                right = c * right + (1.0f - c) * r;
                position += step;
                --periodCross;
            }
            else
                position = periodGrain.playingPosition();   // カーソルは今の粒の位置
        }
        const float level = velocity * adsr.next();
        const float gl = gainLeft.getNextValue(), gr = gainRight.getNextValue();
        if (outChannels > 0)
            out.addSample(0, t, left * level * gl);
        if (outChannels > 1)
            out.addSample(1, t, right * level * gr);
        if (! adsr.isActive())
        {
            kill();
            return;
        }
    }
}

void SamplerVoice::renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples)
{
    if (!active)
        return;
    if (usesPeriodGrain())
    {
        renderPeriodGrain(out, startSample, numSamples);
        return;
    }
    if (usesGrain())
    {
        renderGrain(out, startSample, numSamples);
        return;
    }
    if (usesStretch())
    {
        renderStretch(out, startSample, numSamples);
        return;
    }
    const int outChannels = out.getNumChannels();
    const double last = juce::jmin((double) (material->audio.getNumSamples() - 1), endPosition - 1.0);
    const double sourcePerHost = material->sampleRate / hostRate;
    const bool usePsola = playback.method == PlaybackMethod::psola && usesAnalysis();
    const bool useResynth = playback.method == PlaybackMethod::resynth && usesAnalysis();
    Psola::Source source { &material->audio, analysis.get(), 1.0 / sourcePerHost };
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
    // 再合成：倍音と残りのモデル（解析が届くまではないので、そのときは元の音を読む）
    const HarmonicModel* harmonicModel = useResynth ? analysis->harmonic.get() : nullptr;
    Resynth::Settings resynthSettings;
    resynthSettings.pitchScale = pitchScale;
    resynthSettings.formant = formant;
    resynthSettings.sourcePerHost = sourcePerHost;
    resynthSettings.harmonics = playback.harmonics;
    resynthSettings.noise = playback.noise;
    if (harmonicModel != nullptr && ! resynthStarted)
    {
        resynth.start(*harmonicModel, position, direction);
        resynthStarted = true;
    }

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
        {
            // 元の音（Resample と同じ読み方）を渡す。高さそのまま・無声の所はこれを鳴らす（D-115）
            float dryLeft = 0.0f, dryRight = 0.0f;
            readSource(position, dryLeft, dryRight);
            source.loopStart = loopStart;
            source.loopEnd = looping && spec.loop == RegionSpec::Loop::forward ? loopEnd : 0.0;
            psola.next(source, position, advance * direction, pitchScale, formant, dryLeft, dryRight, left, right);
        }
        else if (harmonicModel != nullptr)
            resynth.next(*harmonicModel, position, advance * direction, resynthSettings, left, right);
        else
            readSource(position, left, right);   // ループのクロスフェードを含む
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
