// 音を作る部分（src/core）のテスト。段階 1 の計画（2026-12-07-phase1-minimal-sampler.md）の Task 2〜6 と、
// 2026-12-11-phase1-engine.md の Task 1〜4 で足したもの
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "core/Adsr.h"
#include "core/AudioFileLoader.h"
#include "core/Crop.h"
#include "core/Engine.h"
#include "core/MaterialPool.h"
#include "core/Pitch.h"
#include "core/SamplerVoice.h"
#include "gui/LfoShape.h"

using namespace madizer;
using Catch::Approx;

// ---- 素材プール・読み込み ----
TEST_CASE("add returns unique ids and get returns the material", "[core]")
{
    MaterialPool pool;
    auto a = pool.add("a", {}, 48000.0, juce::AudioBuffer<float>(1, 10));
    auto b = pool.add("b", {}, 44100.0, juce::AudioBuffer<float>(2, 20));
    REQUIRE(a != b);
    REQUIRE(pool.get(b)->sampleRate == 44100.0);
    REQUIRE(pool.get(b)->audio.getNumChannels() == 2);
    REQUIRE(pool.get(999) == nullptr);
}

TEST_CASE("replace keeps the id and retires the old material until unused", "[core]")
{
    MaterialPool pool;
    auto id = pool.add("a", {}, 48000.0, juce::AudioBuffer<float>(1, 10));
    MaterialPtr held = pool.get(id);
    REQUIRE(pool.replace(id, {}, 48000.0, juce::AudioBuffer<float>(1, 30)));
    REQUIRE(pool.get(id)->audio.getNumSamples() == 30);
    pool.collectGarbage();
    REQUIRE(pool.retiredCount() == 1);
    held.reset();
    pool.collectGarbage();
    REQUIRE(pool.retiredCount() == 0);
}

// ---- 切り取り（段階 2 Task 3。D-048） ----
namespace
{
juce::AudioBuffer<float> counting(int samples)
{
    juce::AudioBuffer<float> b(1, samples);
    for (int i = 0; i < samples; ++i)
        b.setSample(0, i, (float) i);
    return b;
}
} // namespace

TEST_CASE("recrop keeps the original and replaces the audio", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(100));
    const auto first = pool.get(id);
    REQUIRE(first->cropStart == 0);
    REQUIRE(first->cropEnd == 100);
    REQUIRE(first->original->getNumSamples() == 100);

    REQUIRE(pool.recrop(id, 20, 50));
    const auto cut = pool.get(id);
    REQUIRE(cut->audio.getNumSamples() == 30);
    REQUIRE(cut->audio.getSample(0, 0) == 20.0f);
    REQUIRE(cut->original == first->original);
    REQUIRE(cut->version > first->version);
    REQUIRE(cut->name == first->name);

    REQUIRE(pool.recrop(id, 0, 100));
    REQUIRE(pool.get(id)->audio.getNumSamples() == 100);
    REQUIRE_FALSE(pool.recrop(999, 0, 10));
}

TEST_CASE("recrop clamps the range", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(100));
    const auto range = [&] { return std::pair(pool.get(id)->cropStart, pool.get(id)->cropEnd); };
    pool.recrop(id, 80, 30);
    REQUIRE(range() == std::pair<juce::int64, juce::int64>(30, 80));
    pool.recrop(id, -10, 500);
    REQUIRE(range() == std::pair<juce::int64, juce::int64>(0, 100));
    pool.recrop(id, 40, 40);
    REQUIRE(range() == std::pair<juce::int64, juce::int64>(40, 41));
    pool.recrop(id, 100, 100);
    REQUIRE(range() == std::pair<juce::int64, juce::int64>(99, 100));
}

TEST_CASE("nearest zero crossing and trim silence", "[core]")
{
    const auto wave = test::sine(100.0, 48000.0, 4800);   // 0 をまたぐのは 240 サンプルごと
    REQUIRE(std::abs(nearestZeroCrossing(wave, 250, 50) - 240) <= 1);
    juce::AudioBuffer<float> flat(1, 100);
    for (int i = 0; i < 100; ++i)
        flat.setSample(0, i, 0.5f);
    REQUIRE(nearestZeroCrossing(flat, 50, 20) == 50);

    juce::AudioBuffer<float> padded(1, 4000);
    padded.clear();
    padded.copyFrom(0, 1000, test::sine(100.0, 48000.0, 2000), 0, 0, 2000);
    const auto trimmed = trimSilence(padded, { 0, 4000 });
    REQUIRE(trimmed.getStart() >= 1000);
    REQUIRE(trimmed.getStart() <= 1005);
    REQUIRE(trimmed.getEnd() >= 2995);
    REQUIRE(trimmed.getEnd() <= 3000);
    juce::AudioBuffer<float> quiet(1, 100);
    quiet.clear();
    REQUIRE(trimSilence(quiet, { 10, 90 }) == juce::Range<juce::int64>(10, 90));

    const auto peaks = peaksOf(padded, 0, 4000, 4);
    REQUIRE(peaks.size() == 4);
    REQUIRE(peaks[0] == 0.0f);
    REQUIRE(peaks[1] > 0.9f);
}

TEST_CASE("voice plays from the start position, loops and stops at the span end", "[core]")
{
    // 値が位置と同じ素材：整数の位置ではエルミート補間がその値をそのまま返すので、出力から読んだ位置がわかる
    auto material = test::makeMaterial(counting(1000), 48000.0);
    AdsrSettings env;
    env.attackSec = 0.0f;
    env.decaySec = 0.0f;
    env.sustainLevel = 1.0f;
    env.releaseSec = 0.0f;
    SamplerVoice v;
    v.setSampleRate(48000.0);
    RegionSpec span;
    span.start = 100;
    span.end = 900;
    span.playStart = 120;
    span.loop = RegionSpec::Loop::forward;
    span.loopStart = 200;
    span.loopEnd = 300;
    v.noteOn(60, 1.0f, material, 1.0, env, 1, span);
    juce::AudioBuffer<float> out(1, 400);
    out.clear();
    v.renderAdd(out, 0, 400);
    REQUIRE(out.getSample(0, 0) == Approx(120.0f));
    REQUIRE(out.getSample(0, 179) == Approx(299.0f));
    REQUIRE(out.getSample(0, 180) == Approx(200.0f));   // ループの終わりで始まりに戻る
    REQUIRE(out.getSample(0, 280) == Approx(200.0f));
    REQUIRE(v.isActive());

    // ループなし：範囲の終わりで止まる
    span.loop = RegionSpec::Loop::off;
    v.noteOn(60, 1.0f, material, 1.0, env, 2, span);
    juce::AudioBuffer<float> rest(1, 1000);
    rest.clear();
    v.renderAdd(rest, 0, 1000);
    REQUIRE(rest.getSample(0, 779) == Approx(899.0f));
    REQUIRE(rest.getSample(0, 781) == 0.0f);
    REQUIRE_FALSE(v.isActive());
}

namespace
{
// 出力から読んだ位置（値が位置と同じ素材なので、ENV が 1 の間は出力がそのまま位置）
std::vector<float> voicePositions(SamplerVoice& v, int samples)
{
    juce::AudioBuffer<float> out(1, samples);
    out.clear();
    v.renderAdd(out, 0, samples);
    return std::vector<float>(out.getReadPointer(0), out.getReadPointer(0) + samples);
}

AdsrSettings flatEnv(float releaseSec = 0.0f)
{
    AdsrSettings env;
    env.attackSec = 0.0f;
    env.decaySec = 0.0f;
    env.sustainLevel = 1.0f;
    env.releaseSec = releaseSec;
    return env;
}
} // namespace

TEST_CASE("loop boundaries at the file edges remain playable", "[core][loop]")
{
    auto material = test::makeMaterial(counting(512), 48000.0);
    RegionSpec r;
    r.loopEnd = 512;
    SamplerVoice v;
    v.setSampleRate(48000.0);
    SECTION("forward fade has no pre-roll and keeps its period")
    {
        r.loop = RegionSpec::Loop::forward;
        r.loopFade = 0.25f;
        v.noteOn(60, 1.0f, material, 1.0, flatEnv(), 1, r);
        const auto y = voicePositions(v, 1050);
        REQUIRE(y[383] == Approx(383.0f));
        REQUIRE(std::abs(y[511] - y[512]) < 2.0f);
        REQUIRE(y[512] == Approx(0.0f));
        REQUIRE(y[1025] == Approx(1.0f));
    }
    SECTION("ping-pong turns at the last valid sample even for multi-turn steps")
    {
        r.loop = RegionSpec::Loop::pingPong;
        r.playStart = r.loopStart = 508;
        v.noteOn(60, 1.0f, material, 7.0, flatEnv(), 1, r);
        const auto y = voicePositions(v, 200);
        REQUIRE(v.isActive());
        REQUIRE(y[3] == Approx(511.0f));
        REQUIRE(y[4] == Approx(510.0f));
        REQUIRE(y[6] == Approx(508.0f));
    }
}

TEST_CASE("ping-pong loops turn around at both ends", "[core]")
{
    auto material = test::makeMaterial(counting(1000), 48000.0);
    RegionSpec r;
    r.loop = RegionSpec::Loop::pingPong;
    r.playStart = 190;
    r.loopStart = 200;
    r.loopEnd = 300;
    SamplerVoice v;
    v.setSampleRate(48000.0);
    v.noteOn(60, 1.0f, material, 1.0, flatEnv(), 1, r);
    const auto out = voicePositions(v, 400);
    REQUIRE(out[109] == Approx(299.0f));
    REQUIRE(out[110] == Approx(300.0f));
    REQUIRE(out[112] == Approx(298.0f));   // 終わりで向きを変えて戻る
    REQUIRE(out[210] == Approx(201.0f).margin(1.0f));
    REQUIRE(out[215] > out[212]);          // 始まりでまた向きを変える
}

TEST_CASE("note off follows the Gate / Trigger and loop exit table (04 section 3.4.2)", "[core]")
{
    auto material = test::makeMaterial(counting(1000), 48000.0);
    RegionSpec r;
    r.end = 1000;
    r.loop = RegionSpec::Loop::forward;
    r.loopStart = 200;
    r.loopEnd = 300;
    SamplerVoice v;
    v.setSampleRate(48000.0);

    SECTION("Gate + stay: release while looping")
    {
        v.noteOn(60, 1.0f, material, 1.0, flatEnv(0.01f), 1, r);
        voicePositions(v, 250);
        v.noteOff();
        REQUIRE(v.isReleasing());
    }
    SECTION("Trigger + stay, released in the head: release when the loop starts")
    {
        r.trigger = true;
        v.noteOn(60, 1.0f, material, 1.0, flatEnv(0.01f), 1, r);
        voicePositions(v, 50);
        v.noteOff();
        REQUIRE_FALSE(v.isReleasing());
        voicePositions(v, 160);
        REQUIRE(v.isReleasing());
    }
    SECTION("Trigger + exit, released in the head: skip the loop and play the rest")
    {
        r.trigger = true;
        r.exitLoopOnRelease = true;
        v.noteOn(60, 1.0f, material, 1.0, flatEnv(), 1, r);
        voicePositions(v, 50);
        v.noteOff();
        const auto out = voicePositions(v, 200);
        REQUIRE(out[149] == Approx(199.0f));
        REQUIRE(out[150] == Approx(300.0f));   // ループを飛ばす
        REQUIRE_FALSE(v.isReleasing());
    }
    SECTION("Trigger without a loop: note off does nothing, release ends at the region end")
    {
        r.trigger = true;
        r.loop = RegionSpec::Loop::off;
        v.noteOn(60, 1.0f, material, 1.0, flatEnv(0.001f), 1, r);   // リリース 48 サンプル
        voicePositions(v, 10);
        v.noteOff();
        REQUIRE_FALSE(v.isReleasing());
        voicePositions(v, 930);
        REQUIRE_FALSE(v.isReleasing());
        voicePositions(v, 20);
        REQUIRE(v.isReleasing());   // 残り 48 サンプルでリリースに入る
    }
}

// ---- PRE（事前処理。D-110） ----
#include "core/PreProcess.h"
namespace
{
PreStepSpec preStep(PreOpId op, std::initializer_list<std::pair<const char*, double>> values = {})
{
    auto* o = new juce::DynamicObject();
    for (auto [id, v] : values)
        o->setProperty(id, v);
    return { (int) op, juce::var(o) };
}
} // namespace

TEST_CASE("PRE: Normalize, Reverse, DC Remove and Fade keep the length and do what they say", "[core][pre]")
{
    const double fs = 48000.0;
    auto source = test::sine(100.0, fs, 48000);
    source.applyGain(0.25f);
    // Normalize：ピークが TARGET
    {
        auto a = source;
        applyPreStep(a, fs, preStep(PreOpId::normalize, { { "target", -6.0 } }), 0, a.getNumSamples());
        REQUIRE(a.getNumSamples() == 48000);
        REQUIRE(a.getMagnitude(0, 0, 48000) == Approx(juce::Decibels::decibelsToGain(-6.0f)).margin(1e-4));
    }
    // Reverse：2 回で元に戻る。1 回で並びが逆
    {
        auto a = source;
        applyPreStep(a, fs, preStep(PreOpId::reverse), 0, 48000);
        REQUIRE(a.getSample(0, 0) == source.getSample(0, 47999));
        applyPreStep(a, fs, preStep(PreOpId::reverse), 0, 48000);
        for (int i = 0; i < 48000; i += 997)
            REQUIRE(a.getSample(0, i) == source.getSample(0, i));
    }
    // DC Remove：直流が消え、100 Hz の大きさは残る（真ん中の 0.5 秒で見る）
    {
        auto a = source;
        for (int i = 0; i < 48000; ++i)
            a.setSample(0, i, a.getSample(0, i) + 0.3f);
        applyPreStep(a, fs, preStep(PreOpId::dcRemove), 0, 48000);
        double mean = 0.0, rms = 0.0, ref = 0.0;
        for (int i = 12000; i < 36000; ++i)
            mean += a.getSample(0, i), rms += (double) a.getSample(0, i) * a.getSample(0, i),
                ref += (double) source.getSample(0, i) * source.getSample(0, i);
        mean /= 24000.0;
        std::printf("DC Remove: mean %.5f, 100 Hz level %.3f dB\n", mean, 10.0 * std::log10(rms / ref));
        REQUIRE(std::abs(mean) < 0.002);
        REQUIRE(std::abs(10.0 * std::log10(rms / ref)) < 0.1);
    }
    // Fade：頭と終わりが 0 で、真ん中は変わらない
    {
        auto a = source;
        applyPreStep(a, fs, preStep(PreOpId::fade, { { "in", 50.0 }, { "out", 100.0 } }), 0, 48000);
        REQUIRE(a.getSample(0, 0) == 0.0f);
        REQUIRE(std::abs(a.getSample(0, 47999)) < 1e-6f);
        REQUIRE(a.getSample(0, 24000) == source.getSample(0, 24000));
        REQUIRE(std::abs(a.getSample(0, 1200)) <= std::abs(source.getSample(0, 1200)));
    }
}

TEST_CASE("PRE: slice chains only touch their slice, and an empty spec is empty", "[core][pre]")
{
    const double fs = 48000.0;
    auto source = test::sine(100.0, fs, 48000);
    PreSpec spec;
    REQUIRE(spec.empty());
    spec.slices[1] = { preStep(PreOpId::reverse), preStep(PreOpId::normalize, { { "target", 0.0 } }) };
    REQUIRE_FALSE(spec.empty());
    std::vector<RegionSpec> regions(3);
    regions[0].start = 0, regions[0].end = 16000;
    regions[1].start = 16000, regions[1].end = 32000;
    regions[2].start = 32000, regions[2].end = 48000;
    auto a = source;
    REQUIRE(renderPre(a, fs, spec, regions));
    for (int i : { 0, 15999, 32000, 47999 })
        REQUIRE(a.getSample(0, i) == source.getSample(0, i));
    REQUIRE(a.getSample(0, 16000) != source.getSample(0, 16000));
    // 保存して戻すと同じ
    REQUIRE(PreSpec::fromVar(spec.toVar()) == spec);
    // 途中でやめると false
    auto b = source;
    REQUIRE_FALSE(renderPre(b, fs, spec, regions, [] { return true; }));
}

// ---- Pitch Flatten（D-111） ----
#include "core/Analysis.h"
namespace
{
// 220 Hz のまわりで、ゆっくりしたずれ（0.7 Hz、±0.8 半音）とビブラート（5.5 Hz、±0.3 半音）を持つ倍音の多い音
juce::AudioBuffer<float> wanderingVoice(double fs, int samples)
{
    juce::AudioBuffer<float> b(1, samples);
    double phase = 0.0;
    const double twoPi = juce::MathConstants<double>::twoPi;
    for (int i = 0; i < samples; ++i)
    {
        const double t = i / fs;
        const double st = 0.8 * std::sin(twoPi * 0.7 * t) + 0.3 * std::sin(twoPi * 5.5 * t);
        phase += twoPi * 220.0 * std::pow(2.0, st / 12.0) / fs;
        double v = 0.0;
        for (int k = 1; k <= 12; ++k)
            v += std::sin(k * phase) / k;
        b.setSample(0, i, (float) (0.2 * v));
    }
    return b;
}

// [from, to) の有声の刻みの F0（半音）の中央値と標準偏差を Harvest で測る
std::pair<double, double> pitchStats(const juce::AudioBuffer<float>& audio, double fs, int from, int to)
{
    AnalysisSettings settings;
    settings.pitch = PitchMethod::harvest;
    const auto a = analysePitchMarks(audio, fs, settings);
    std::vector<double> semis;
    for (int f = a->frameAt(from); f <= a->frameAt(to - 1); ++f)
        if (a->f0[(size_t) f] > 0.0f)
            semis.push_back(12.0 * std::log2(a->f0[(size_t) f] / 440.0));
    double mean = 0.0, var = 0.0;
    for (double s : semis)
        mean += s;
    mean /= (double) semis.size();
    for (double s : semis)
        var += (s - mean) * (s - mean);
    std::nth_element(semis.begin(), semis.begin() + (long) semis.size() / 2, semis.end());
    return { semis[semis.size() / 2], std::sqrt(var / (double) semis.size()) };
}
} // namespace

TEST_CASE("PRE: Pitch Flatten pulls the pitch to the slice's median and leaves the rest alone", "[core][pre]")
{
    const double fs = 44100.0;
    const int n = 88200, from = 11025, to = 77175;   // 0.25〜1.75 秒をスライスに
    const auto source = wanderingVoice(fs, n);
    const auto flatten = [&](double center, double drift) {
        auto a = source;
        applyPreStep(a, fs, preStep(PreOpId::pitchFlatten, { { "center", center }, { "drift", drift } }), from, to);
        REQUIRE(a.getNumSamples() == n);
        return a;
    };
    // 測るのはスライスの中の端を除いた所（ガウスの端の影響を避ける）
    const int a0 = from + 4410, b0 = to - 4410;
    const double spread0 = pitchStats(source, fs, a0, b0).second;
    const double median0 = pitchStats(source, fs, from, to).first;   // 寄せる先はスライス全体の中央値

    // 量 0 はサンプル単位で同じ
    {
        const auto a = flatten(0.0, 0.0);
        for (int i = 0; i < n; ++i)
            REQUIRE(a.getSample(0, i) == source.getSample(0, i));
    }
    // CENTER 100%：ほぼ一定。代表ピッチは変わらない。スライスの外は同じ
    {
        const auto a = flatten(1.0, 1.0);
        const auto [median, spread] = pitchStats(a, fs, a0, b0);
        std::printf("Pitch Flatten 100/100: spread %.3f -> %.3f st, median %.3f -> %.3f\n", spread0, spread, median0, median);
        REQUIRE(spread < 0.3 * spread0);
        REQUIRE(std::abs(median - median0) < 0.1);
        for (int i = 0; i < from; i += 7)
            REQUIRE(a.getSample(0, i) == source.getSample(0, i));
        for (int i = to; i < n; i += 7)
            REQUIRE(a.getSample(0, i) == source.getSample(0, i));
    }
    // DRIFT だけ：ゆっくりしたずれは減り、ビブラート（±0.3 半音 → 標準偏差およそ 0.21）は残る
    {
        const auto a = flatten(0.0, 1.0);
        const auto [median, spread] = pitchStats(a, fs, a0, b0);
        std::printf("Pitch Flatten 0/100: spread %.3f -> %.3f st\n", spread0, spread);
        REQUIRE(spread < 0.7 * spread0);
        REQUIRE(spread > 0.12);
        REQUIRE(std::abs(median - median0) < 0.1);
    }
}

// 2026-12-13 の指摘「Pitch Flatten をかけると定期的に切り替わったりして変」：代表から離れた刻み（下がっていく語尾）や途切れで
// 元の音に戻していたため、高さが行き来していた。本物の声の有声の所が、語尾まで代表ピッチのまわりにそろうことを確かめる
TEST_CASE("PRE: Pitch Flatten keeps a real voice on one pitch to the end", "[core][pre]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    const double median0 = pitchStats(audio, fs, 0, audio.getNumSamples()).first;
    applyPreStep(audio, fs, preStep(PreOpId::pitchFlatten, { { "center", 1.0 }, { "drift", 1.0 } }), 0, audio.getNumSamples());
    AnalysisSettings settings;
    settings.pitch = PitchMethod::harvest;
    const auto a = analysePitchMarks(audio, fs, settings);
    int off = 0, voiced = 0;
    for (int i = (int) (0.2 * fs); i < (int) (0.66 * fs); i += (int) (0.01 * fs))   // 立ち上がりと消え際を除いた有声の所
        if (const float hz = a->f0At(i); hz > 0.0f)
        {
            ++voiced;
            // 直す前は語尾が 7 半音ほど下（80 Hz）のまま。立ち上がりの速く上がる所に 1 半音ほどの残りがあるので、1.5 半音で見る
            if (std::abs(12.0 * std::log2(hz / 440.0) - median0) > 1.5)
                ++off;
        }
    INFO("voiced " << voiced << ", off by more than 1.5 semitones " << off);
    REQUIRE(voiced > 30);
    REQUIRE(off == 0);
}

// 調べ用（ふだんは走らせない）：本物の声に Pitch Flatten をかけ、20 ms ごとの F0 と音量を元と並べ、WAV を build/compare に書く
TEST_CASE("PRE: Pitch Flatten on a real voice (diagnostic)", "[.][compare]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> source(1, (int) reader->lengthInSamples);
    reader->read(&source, 0, source.getNumSamples(), 0, true, false);
    const int n = source.getNumSamples();
    auto out = source;
    applyPreStep(out, fs, preStep(PreOpId::pitchFlatten, { { "center", 1.0 }, { "drift", 1.0 } }), 0, n);
    AnalysisSettings settings;
    settings.pitch = PitchMethod::harvest;
    const auto a = analysePitchMarks(source, fs, settings);
    const auto b = analysePitchMarks(out, fs, settings);
    const int step = (int) (0.02 * fs);
    for (int i = 0; i + step <= n; i += step)
    {
        double e0 = 0.0, e1 = 0.0, d = 0.0;
        for (int k = i; k < i + step; ++k)
        {
            const double x = source.getSample(0, k), y = out.getSample(0, k);
            e0 += x * x, e1 += y * y, d += (x - y) * (x - y);
        }
        std::printf("%5.0f ms  f0 %6.1f -> %6.1f  level %6.1f -> %6.1f dB  diff %6.1f dB\n", 1000.0 * i / fs,
                    a->f0At(i + step / 2), b->f0At(i + step / 2), 10 * std::log10(e0 / step + 1e-12), 10 * std::log10(e1 / step + 1e-12),
                    10 * std::log10(d / step + 1e-12));
    }
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("compare");
    dir.createDirectory();
    test::writeTempWav(out, fs).moveFileTo(dir.getChildFile("flatten_100_100.wav"));
    test::writeTempWav(source, fs).copyFileTo(dir.getChildFile("flatten_source.wav"));
}

// ---- SAMPLE の波形の表（D-109） ----
#include "core/WaveformPyramid.h"
TEST_CASE("the waveform pyramid gives the true signed min and max of any span, from the table or the raw samples", "[core]")
{
    auto material = test::makeMaterial(test::sine(100.0, 48000.0, 48000), 48000.0);
    WaveformPyramid p(material);
    REQUIRE(p.numSamples() == 48000);
    REQUIRE(p.peak() == Approx(1.0f).margin(1e-3));
    const float* x = material->audio.getReadPointer(0);
    // 表を使う広い区間と、そのまま読む狭い区間の両方で、素材を全部見たときと同じ値
    for (const auto [from, to] : { std::pair { 0.0, 48000.0 }, std::pair { 1000.0, 1300.0 }, std::pair { 1234.5, 1251.2 }, std::pair { 5000.0, 9000.0 } })
    {
        float lo = 0.0f, hi = 0.0f;
        p.query(from, to, 1, &lo, &hi);
        float rlo = 1e9f, rhi = -1e9f;
        for (int i = (int) std::floor(from); i < (int) std::ceil(to); ++i)
            rlo = std::min(rlo, x[i]), rhi = std::max(rhi, x[i]);
        REQUIRE(lo == Approx(rlo));
        REQUIRE(hi == Approx(rhi));
    }
    REQUIRE(p.valueAt(240.0) == Approx(x[240]).margin(1e-6));
}

// ---- ループのクロスフェード（2026-12-13） ----
TEST_CASE("a loop crossfade fades in the sound before the loop start over the loop end", "[core]")
{
    auto material = test::makeMaterial(counting(1000), 48000.0);
    RegionSpec r;
    r.loop = RegionSpec::Loop::forward;
    r.playStart = 120;
    r.loopStart = 200;
    r.loopEnd = 300;
    r.loopFade = 0.5f;   // 50 サンプル
    SamplerVoice v;
    v.setSampleRate(48000.0);
    v.noteOn(60, 1.0f, material, 1.0, flatEnv(), 1, r);
    const auto out = voicePositions(v, 400);
    REQUIRE(out[129] == Approx(249.0f));   // フェードの前はそのまま
    REQUIRE(out[180] == Approx(200.0f));   // ループの長さは変わらない（終わりでちょうど開始へ）
    // フェードの終わりは入ってくる側（開始の手前）になっていて、開始へ戻るところに段差がない
    REQUIRE(std::abs(out[180] - out[179]) < 2.0f);
    // フェードの途中は 2 つの間（出ていく側 pos、入ってくる側 pos − 100）
    REQUIRE(out[155] < 275.0f);
    REQUIRE(out[155] > 175.0f);
}

namespace
{
// 出力の 2 乗の平均を、ループの中のフェードの所 [loopEnd − F, loopEnd) とそれ以外に分けて比べる（dB）。
// 鳴らし始めのフェードの前は数えない
double fadeLevelDifferenceDb(const juce::AudioBuffer<float>& audio, float fade, int loopStart, int loopEnd, int samples)
{
    auto material = test::makeMaterial(audio, 48000.0);
    RegionSpec r;
    r.loop = RegionSpec::Loop::forward;
    r.playStart = loopStart;
    r.loopStart = loopStart;
    r.loopEnd = loopEnd;
    r.loopFade = fade;
    SamplerVoice v;
    v.setSampleRate(48000.0);
    v.noteOn(60, 1.0f, material, 1.0, flatEnv(), 1, r);
    const auto out = voicePositions(v, samples);
    const int length = loopEnd - loopStart, f = (int) (fade * (float) length);
    double inFade = 0.0, outside = 0.0;
    int nIn = 0, nOut = 0;
    for (int i = 0; i < samples; ++i)
    {
        const int pos = i % length;   // ループの開始からの位置
        const double p = (double) out[(size_t) i] * out[(size_t) i];
        if (pos >= length - f)
            inFade += p, ++nIn;
        else
            outside += p, ++nOut;
    }
    return 10.0 * std::log10((inFade / nIn) / (outside / nOut));
}
} // namespace

TEST_CASE("the loop crossfade keeps the level for matched loops and for unrelated noise", "[core]")
{
    // 周期に合わせたループ（相関がほぼ 1）：等パワーなら真ん中で +3 dB 膨らむ。相関に合わせた曲線なら 0 dB に近い
    const auto sine = test::sine(480.0, 48000.0, 48000);   // 1 周期 100 サンプル
    const double matched = fadeLevelDifferenceDb(sine, 0.5f, 10000, 12000, 40000);
    // 無関係なノイズ（相関がほぼ 0）：線形なら真ん中で −3 dB へこむ。相関に合わせた曲線なら 0 dB に近い
    juce::AudioBuffer<float> noise(1, 48000);
    juce::Random random(42);
    for (int i = 0; i < noise.getNumSamples(); ++i)
        noise.setSample(0, i, random.nextFloat() * 2.0f - 1.0f);
    const double unrelated = fadeLevelDifferenceDb(noise, 0.5f, 10000, 12000, 40000);
    std::printf("loop fade level, in the fade - outside: matched sine %.2f dB, noise %.2f dB\n", matched, unrelated);
    REQUIRE(std::abs(matched) < 0.3);
    REQUIRE(std::abs(unrelated) < 0.5);
}

TEST_CASE("leaving the loop in the middle of a crossfade does not click", "[core]")
{
    const auto sine = test::sine(480.0, 48000.0, 48000);
    auto material = test::makeMaterial(sine, 48000.0);
    RegionSpec r;
    r.loop = RegionSpec::Loop::forward;
    r.playStart = 10000;
    r.loopStart = 10000;
    r.loopEnd = 12050;   // 周期に合わない長さ（入ってくる側と位相がずれる）
    r.loopFade = 0.5f;
    r.exitLoopOnRelease = true;
    SamplerVoice v;
    v.setSampleRate(48000.0);
    v.noteOn(60, 1.0f, material, 1.0, flatEnv(1.0f), 1, r);
    const auto before = voicePositions(v, 1500);   // フェードの真ん中（開始から 1500。フェードは 1025〜2050）
    v.noteOff();
    const auto after = voicePositions(v, 2000);
    // 正弦波の 1 サンプルの変化の最大は 2π × 480 / 48000 ≒ 0.063。段差があればそれより大きく跳ぶ
    REQUIRE(std::abs(after[0] - before.back()) < 0.1f);
    for (size_t i = 1; i < after.size(); ++i)
        REQUIRE(std::abs(after[i] - after[i - 1]) < 0.1f);
}

TEST_CASE("sliced region maps play the slice on its key at the original pitch", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(1000));
    Engine engine;
    engine.prepare(48000.0, 64);
    engine.setMaterial(pool.get(id));
    AdsrSettings env = flatEnv();
    engine.setAdsrSettings(env);
    auto map = std::make_shared<RegionMap>();
    map->sliced = true;
    RegionSpec a, b;
    a.start = a.playStart = 0;
    a.end = 500;
    a.key = 60;
    b.start = b.playStart = 500;
    b.end = 1000;
    b.key = 61;
    b.tuneSemitones = 12.0f;
    map->regions = { a, b };
    engine.setRegionMap(map);

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 61, 1.0f), 0);
    juce::AudioBuffer<float> out(1, 64);
    engine.process(out, midi);
    REQUIRE(out.getSample(0, 0) == Approx(500.0f).margin(1.0f));
    REQUIRE(out.getSample(0, 10) == Approx(520.0f).margin(1.5f));   // TUNE +12：2 倍の速さ

    juce::MidiBuffer none;
    none.addEvent(juce::MidiMessage::noteOn(1, 70, 1.0f), 0);   // 割り当てのないキーは鳴らさない
    engine.process(out, none);
    REQUIRE(engine.activeVoiceCount() == 1);

    REQUIRE(regionMapFromVar(toVar(*map)) == *map);
}

namespace
{
std::shared_ptr<RegionMap> threeSlices(PlayMode mode)
{
    auto map = std::make_shared<RegionMap>();
    map->sliced = true;
    map->mode = mode;
    for (int i = 0; i < 3; ++i)
    {
        RegionSpec r;
        r.start = r.playStart = i * 300;
        r.end = (i + 1) * 300;
        r.key = 60 + i;
        map->regions.push_back(r);
    }
    return map;
}

// 1 ブロック鳴らし、ノートを鳴らしたボイスの最初のサンプル（＝読み始めた位置）を返す
float firstSample(Engine& engine, std::initializer_list<int> notes, int length = 64)
{
    juce::MidiBuffer midi;
    for (const int n : notes)
        midi.addEvent(juce::MidiMessage::noteOn(1, n, 1.0f), 0);
    juce::AudioBuffer<float> out(1, length);
    engine.process(out, midi);
    return out.getSample(0, 0);
}

void releaseAll(Engine& engine)
{
    // 次のノートが和音（30 ms 以内）とみなされないよう、2048 サンプル（約 43 ms）進める
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    juce::AudioBuffer<float> out(1, 2048);
    engine.process(out, midi);
}
} // namespace

TEST_CASE("sequence mode steps through the step list (04 section 3.4)", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(1000));
    Engine engine;
    engine.prepare(48000.0, 64);
    engine.setMaterial(pool.get(id));
    AdsrSettings env;
    env.attackSec = env.decaySec = env.releaseSec = 0.0f;
    env.sustainLevel = 1.0f;
    engine.setAdsrSettings(env);
    auto map = threeSlices(PlayMode::sequence);
    map->steps = { { 2 }, { 0 }, { 7 } };   // 3 つ目は数を超えた番号：鳴らさない（D-035）
    engine.setRegionMap(map);

    REQUIRE(firstSample(engine, { 60 }) == Approx(600.0f));   // どのキーでもステップ 1（スライス 3）。C3 が元の高さ
    REQUIRE(engine.getSequencePosition() == 1);
    releaseAll(engine);
    REQUIRE(firstSample(engine, { 64 }) == Approx(0.0f));
    releaseAll(engine);
    REQUIRE(firstSample(engine, { 60 }) == 0.0f);          // 数を超えた番号
    REQUIRE(engine.getSequencePosition() == 0);            // 最後のあとは先頭へ
    releaseAll(engine);

    // 同時に押した和音は同じステップ（D-032）
    firstSample(engine, { 60, 64 });
    REQUIRE(engine.getSequencePosition() == 1);
    REQUIRE(engine.activeVoiceCount() == 2);
    releaseAll(engine);

    // キースイッチ C0〜B0：位置を 1〜12 にする。音は鳴らさない
    REQUIRE(firstSample(engine, { Engine::keySwitchLow + 2 }) == 0.0f);
    REQUIRE(engine.getSequencePosition() == 2);
    REQUIRE(engine.activeVoiceCount() == 0);
}

// D-112（2026-12-13 の指摘「Sequence でスライスを登録すると、スライスせずに鳴らす時と音が全然違う」）：
// 初期は C3 で元の高さ（分けないときと同じ）。TO KEY のときだけ代表ピッチを押したキーに合わせる
TEST_CASE("sequence plays slices at their own pitch at C3 unless TO KEY is on (D-112)", "[core]")
{
    const double fs = 48000.0;
    MaterialPool pool;
    const auto id = pool.add("a", {}, fs, test::sine(300.0, fs, 48000));
    const auto measureHz = [&](bool toKey, int note) {
        Engine engine;
        engine.prepare(fs, 512);
        engine.setMaterial(pool.get(id));
        auto map = std::make_shared<RegionMap>();
        RegionSpec r;
        r.end = 48000;
        r.pitchHz = 300.0f;
        map->regions.push_back(r);
        map->sliced = true;
        engine.setRegionMap(map);
        auto mod = std::make_shared<ModMap>();
        mod->hasPlayMode = true;
        mod->mode = PlayMode::sequence;
        mod->steps = { { StepSlice { 0, 0 } } };
        mod->sequenceToKey = toKey;
        engine.setModMap(mod);
        juce::AudioBuffer<float> block(2, 512);
        std::vector<float> out;
        for (int b = 0; b < 12; ++b)
        {
            juce::MidiBuffer midi;
            if (b == 0)
                midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
            engine.process(block, midi);
            out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        }
        int crossings = 0;   // 後ろ 4096 サンプルの上向きの 0 交差
        for (size_t i = out.size() - 4096; i < out.size(); ++i)
            if (out[i - 1] < 0.0f && out[i] >= 0.0f)
                ++crossings;
        return crossings * fs / 4096.0;
    };
    CHECK(measureHz(false, 60) == Approx(300.0).margin(15.0));            // C3 で元の高さ
    CHECK(measureHz(false, 72) == Approx(600.0).margin(25.0));            // キーとの差だけ動く
    CHECK(measureHz(true, 60) == Approx(261.6).margin(15.0));             // TO KEY：代表ピッチを C3 に
}

TEST_CASE("nearest pitch mode picks the closest slice and plays it at the key", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(1000));
    Engine engine;
    engine.prepare(48000.0, 64);
    engine.setMaterial(pool.get(id));
    AdsrSettings env;
    env.attackSec = env.decaySec = env.releaseSec = 0.0f;
    env.sustainLevel = 1.0f;
    engine.setAdsrSettings(env);
    auto map = threeSlices(PlayMode::nearestPitch);
    map->regions[0].pitchHz = 220.0f;   // A2（ノート 57）
    map->regions[1].pitchHz = 440.0f;   // A3（ノート 69）
    map->regions[2].pitchHz = 0.0f;     // 無声：選ばない
    engine.setRegionMap(map);

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 68, 1.0f), 0);
    juce::AudioBuffer<float> out(1, 64);
    engine.process(out, midi);
    REQUIRE(out.getSample(0, 0) == Approx(300.0f));                                      // 440 Hz のスライス
    REQUIRE(out.getSample(0, 50) == Approx(300.0f + 50.0f * std::pow(2.0f, -1.0f / 12.0f)).margin(0.5f));   // 1 半音下げて鳴らす
}

TEST_CASE("unison starts several detuned and spread voices per note (M3)", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(1000));
    Engine engine;
    engine.prepare(48000.0, 64);
    engine.setMaterial(pool.get(id));
    AdsrSettings env;
    env.attackSec = env.decaySec = env.releaseSec = 0.0f;
    env.sustainLevel = 1.0f;
    engine.setAdsrSettings(env);
    engine.setUnison({ 3, 1.0f, 1.0f, 0.0f });

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    juce::AudioBuffer<float> out(2, 64);
    engine.process(out, midi);
    REQUIRE(engine.activeVoiceCount() == 3);
    // 左右に広げたので左右の大きさが違う（両端のボイスは片側だけ）、真ん中のボイスは元の高さ
    REQUIRE(out.getSample(0, 40) != Approx(out.getSample(1, 40)));

    engine.setUnison({ 1, 1.0f, 1.0f, 0.0f });
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    engine.process(out, off);
    engine.process(out, midi);
    REQUIRE(engine.activeVoiceCount() == 1);
}

TEST_CASE("crop preview plays the original audio range once", "[core]")
{
    MaterialPool pool;
    const auto id = pool.add("a", {}, 48000.0, counting(1000));
    REQUIRE(pool.recrop(id, 500, 600));   // 試聴は切り取る前の元の音声から鳴らす
    Engine engine;
    engine.prepare(48000.0, 512);
    engine.setMaterial(pool.get(id));
    engine.startPreview(100, 300);
    REQUIRE(engine.isPreviewing());
    juce::AudioBuffer<float> out(2, 512);
    engine.process(out, {});
    REQUIRE(out.getSample(0, 0) == Approx(100.0f).margin(1.0f));
    REQUIRE(out.getSample(1, 150) == Approx(250.0f).margin(1.0f));
    REQUIRE(out.getSample(0, 300) == 0.0f);
    REQUIRE_FALSE(engine.isPreviewing());
}

TEST_CASE("loadAudioFile keeps sample rate and channel count", "[core]")
{
    auto file = test::writeTempWav(juce::AudioBuffer<float>(2, 100), 44100.0);
    auto loaded = loadAudioFile(file);
    file.deleteFile();
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sampleRate == 44100.0);
    REQUIRE(loaded->audio.getNumChannels() == 2);
    REQUIRE(loaded->audio.getNumSamples() == 100);
}

TEST_CASE("loadAudioFile returns nullopt for a non-audio file", "[core]")
{
    auto file = juce::File::createTempFile(".txt");
    file.replaceWithText("not audio");
    REQUIRE_FALSE(loadAudioFile(file).has_value());
    file.deleteFile();
}

// ---- ピッチ ----
TEST_CASE("semitone offset follows the 05 formula", "[core]")
{
    PitchSettings s;
    REQUIRE(computeSemitoneOffset(s, 72, 0.0f) == Approx(12.0f));
    s.octave = 1;
    s.semitone = -2;
    s.fineCents = 50.0f;
    s.coarseSemitones = 0.5f;
    REQUIRE(computeSemitoneOffset(s, 60, 0.0f) == Approx(11.0f));
}

TEST_CASE("pitch bend uses separate up and down ranges", "[core]")
{
    PitchSettings s;
    s.bendUpSemitones = 4.0f;
    s.bendDownSemitones = 12.0f;
    REQUIRE(computeSemitoneOffset(s, 60, 1.0f) == Approx(4.0f));
    REQUIRE(computeSemitoneOffset(s, 60, -0.5f) == Approx(-6.0f));
}

TEST_CASE("keytrack off ignores the played note", "[core]")
{
    PitchSettings s;
    s.keytrack = 0.0f;
    REQUIRE(computeSemitoneOffset(s, 72, 0.0f) == Approx(0.0f));
}

TEST_CASE("playback ratio accounts for sample rate difference", "[core]")
{
    REQUIRE(playbackRatio(12.0f, 48000.0, 48000.0) == Approx(2.0));
    REQUIRE(playbackRatio(0.0f, 44100.0, 48000.0) == Approx(0.91875));
}

TEST_CASE("pitch wheel normalisation", "[core]")
{
    REQUIRE(normalizePitchWheel(8192) == Approx(0.0f));
    REQUIRE(normalizePitchWheel(16383) == Approx(1.0f).margin(1e-4));
    REQUIRE(normalizePitchWheel(0) == Approx(-1.0f));
}

// ---- ENV 1 ----
namespace
{
AdsrSettings adsrOf(float a, float d, float s, float r)
{
    AdsrSettings x;
    x.attackSec = a;
    x.decaySec = d;
    x.sustainLevel = s;
    x.releaseSec = r;
    return x;
}
} // namespace

TEST_CASE("attack decay sustain release are linear", "[core]")
{
    Adsr e;
    e.setSampleRate(1000.0);
    e.setSettings(adsrOf(0.01f, 0.01f, 0.5f, 0.01f));
    e.noteOn();
    for (int i = 0; i < 4; ++i)
        e.next();
    REQUIRE(e.next() == Approx(0.5f));
    for (int i = 0; i < 5; ++i)
        e.next();
    REQUIRE(e.stage() == Adsr::Stage::Decay);
    for (int i = 0; i < 10; ++i)
        e.next();
    REQUIRE(e.stage() == Adsr::Stage::Sustain);
    REQUIRE(e.next() == Approx(0.5f));
    e.noteOff();
    for (int i = 0; i < 10; ++i)
        e.next();
    REQUIRE(e.stage() == Adsr::Stage::Idle);
    REQUIRE_FALSE(e.isActive());
}

TEST_CASE("note off during attack releases from the current level", "[core]")
{
    Adsr e;
    e.setSampleRate(1000.0);
    e.setSettings(adsrOf(0.01f, 0.01f, 1.0f, 0.01f));
    e.noteOn();
    for (int i = 0; i < 4; ++i)
        e.next();
    e.noteOff();
    REQUIRE(e.next() == Approx(0.36f));
}

TEST_CASE("zero attack reaches full level immediately", "[core]")
{
    Adsr e;
    e.setSampleRate(1000.0);
    e.setSettings(adsrOf(0.0f, 0.0f, 1.0f, 0.0f));
    e.noteOn();
    REQUIRE(e.next() == Approx(1.0f));
}

TEST_CASE("attack curve bends the segment like the GUI", "[core]")
{
    Adsr e;
    e.setSampleRate(1000.0);
    auto s = adsrOf(0.01f, 0.01f, 1.0f, 0.01f);
    s.attackCurve = 4.0f;
    e.setSettings(s);
    e.noteOn();
    for (int i = 0; i < 4; ++i)
        e.next();
    const float v = e.next();
    REQUIRE(v == Approx(adsrCurve(0.5f, 4.0f)));
    REQUIRE(v < 0.45f);
}

TEST_CASE("adsrCurve matches LfoShape::curve", "[core]")
{
    REQUIRE(adsrCurve(0.3f, -6.0f) == Approx(gui::LfoShape::curve(0.3, -6.0)).margin(1e-5));
    REQUIRE(adsrCurve(0.7f, 0.0f) == Approx(0.7f));
}

// ---- ボイス ----
namespace
{
MaterialPtr ramp(int channels = 1)
{
    juce::AudioBuffer<float> b(channels, 1000);
    b.clear();
    for (int i = 0; i < 1000; ++i)
        b.setSample(0, i, (float) i / 1000.0f);
    return test::makeMaterial(std::move(b), 1000.0);
}

juce::AudioBuffer<float> renderVoice(SamplerVoice& v, int n, int channels = 2)
{
    juce::AudioBuffer<float> out(channels, n);
    out.clear();
    v.renderAdd(out, 0, n);
    return out;
}

SamplerVoice startedVoice(MaterialPtr m, double ratio, float velocity = 1.0f)
{
    SamplerVoice v;
    v.setSampleRate(1000.0);
    v.noteOn(60, velocity, std::move(m), ratio, adsrOf(0, 0, 1, 0), 1);
    return v;
}
} // namespace

TEST_CASE("ratio 1 reproduces the material", "[core]")
{
    auto v = startedVoice(ramp(), 1.0);
    auto out = renderVoice(v, 500);
    for (int i = 0; i < 500; i += 37)
        REQUIRE(out.getSample(0, i) == Approx((float) i / 1000.0f).margin(1e-4));
}

TEST_CASE("ratio 2 reads every second sample", "[core]")
{
    auto v = startedVoice(ramp(), 2.0);
    auto out = renderVoice(v, 400);
    for (int i = 0; i < 400; i += 41)
        REQUIRE(out.getSample(0, i) == Approx(2.0f * (float) i / 1000.0f).margin(1e-4));
}

TEST_CASE("voice stops at the end of the material without reading past it", "[core]")
{
    auto v = startedVoice(ramp(), 2.0);
    auto out = renderVoice(v, 600);
    for (int i = 500; i < 600; ++i)
        REQUIRE(out.getSample(0, i) == 0.0f);
    REQUIRE_FALSE(v.isActive());
}

TEST_CASE("very high ratio does not read out of bounds", "[core]")
{
    auto v = startedVoice(ramp(), 256.0);
    renderVoice(v, 64);
    REQUIRE_FALSE(v.isActive());
}

TEST_CASE("mono material is copied to both channels", "[core]")
{
    auto v = startedVoice(ramp(), 1.0);
    auto out = renderVoice(v, 300);
    for (int i = 0; i < 300; i += 13)
        REQUIRE(out.getSample(0, i) == out.getSample(1, i));
}

TEST_CASE("stereo material keeps channels", "[core]")
{
    auto v = startedVoice(ramp(2), 1.0);
    auto out = renderVoice(v, 300);
    REQUIRE(out.getMagnitude(1, 0, 300) == 0.0f);
    REQUIRE(out.getMagnitude(0, 0, 300) > 0.0f);
}

TEST_CASE("velocity scales the output", "[core]")
{
    auto v = startedVoice(ramp(), 1.0, 0.5f);
    auto out = renderVoice(v, 300);
    REQUIRE(out.getSample(0, 200) == Approx(0.5f * 0.2f).margin(1e-4));
}

TEST_CASE("left and right gains scale the channels", "[core]")
{
    SamplerVoice v;
    v.setSampleRate(1000.0);
    v.setGain(1.0f, 0.0f);
    v.noteOn(60, 1.0f, ramp(), 1.0, adsrOf(0, 0, 1, 0), 1);
    auto out = renderVoice(v, 300);
    REQUIRE(out.getMagnitude(1, 0, 300) == 0.0f);
    REQUIRE(out.getSample(0, 200) == Approx(0.2f).margin(1e-4));
}

// ---- エンジン ----
namespace
{
constexpr double hostSr = 48000.0;

juce::MidiBuffer midiOf(std::initializer_list<juce::MidiMessage> messages)
{
    juce::MidiBuffer b;
    for (auto& m : messages)
        b.addEvent(m, 0);
    return b;
}

juce::AudioBuffer<float> run(Engine& e, int samples, const juce::MidiBuffer& midi = {})
{
    juce::AudioBuffer<float> out(2, samples);
    e.process(out, midi);
    return out;
}

void prepareEngine(Engine& e, MaterialPtr material)
{
    e.prepare(hostSr, 512);
    if (material != nullptr)
        e.setMaterial(std::move(material));
}

MaterialPtr sineMaterial(double freq = 440.0, double sr = hostSr)
{
    return test::makeMaterial(test::sine(freq, sr, (int) sr), sr);
}
} // namespace

TEST_CASE("note on produces sound and note off releases it", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    auto out = run(e, 4800, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(out.getMagnitude(0, 0, 4800) > 0.0f);
    REQUIRE(e.activeVoiceCount() == 1);
    run(e, 512, midiOf({ juce::MidiMessage::noteOff(1, 60) }));
    run(e, (int) (0.3 * hostSr));
    REQUIRE(e.activeVoiceCount() == 0);
}

TEST_CASE("no material means silence", "[core]")
{
    Engine e;
    prepareEngine(e, nullptr);
    auto out = run(e, 512, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(out.getMagnitude(0, 0, 512) == 0.0f);
    REQUIRE(e.activeVoiceCount() == 0);
}

TEST_CASE("oldest voice is stolen when the limit is reached", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    e.setMaxVoices(2);
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    m.addEvent(juce::MidiMessage::noteOn(1, 62, (juce::uint8) 100), 10);
    m.addEvent(juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100), 20);
    run(e, 512, m);
    REQUIRE(e.activeVoiceCount() == 2);
    run(e, 512, midiOf({ juce::MidiMessage::noteOff(1, 60) }));
    run(e, (int) (0.3 * hostSr));
    REQUIRE(e.activeVoiceCount() == 2);   // 60 はもう鳴っていないので、62 と 64 が残る
}

TEST_CASE("unison voices do not count toward the voice limit", "[core]")
{
    // 同時発音数はノートの数（2026-12-12 夜の指摘：UNI 16 で続けて鳴らすと前のノートがいきなり切れた）
    Engine e;
    prepareEngine(e, sineMaterial());
    e.setMaxVoices(16);
    e.setUnison({ 16, 0.3f, 0.5f, 0.0f });
    run(e, 512, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(e.activeVoiceCount() == 16);
    run(e, 512, midiOf({ juce::MidiMessage::noteOn(1, 64, (juce::uint8) 100) }));
    REQUIRE(e.activeVoiceCount() == 32);   // 前のノートの 16 ボイスも鳴り続ける
}

TEST_CASE("a stolen note fades out instead of stopping at once", "[core]")
{
    // 上限を超えて奪われたノートは 5 ms で消す。新しいノートだけの音との差が、跳ばずに 0 まで下がる
    Engine stolen, alone;
    prepareEngine(stolen, sineMaterial());
    prepareEngine(alone, sineMaterial());
    stolen.setMaxVoices(1);
    stolen.setUnison({ 16, 0.3f, 0.5f, 0.0f });
    alone.setUnison({ 16, 0.3f, 0.5f, 0.0f });
    const auto before = run(stolen, 4800, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    const auto mixed = run(stolen, 2400, midiOf({ juce::MidiMessage::noteOn(1, 72, (juce::uint8) 100) }));
    REQUIRE(stolen.activeVoiceCount() == 16);
    const auto fresh = run(alone, 2400, midiOf({ juce::MidiMessage::noteOn(1, 72, (juce::uint8) 100) }));
    float previous = before.getSample(0, 4799), maxStep = 0.0f, peak = 0.0f, tail = 0.0f;
    const int fade = (int) (0.005 * hostSr);
    for (int i = 0; i < 2400; ++i)
    {
        const float r = mixed.getSample(0, i) - fresh.getSample(0, i);   // 奪われたノートの残り
        maxStep = juce::jmax(maxStep, std::abs(r - previous));
        previous = r;
        if (i < fade / 2)
            peak = juce::jmax(peak, std::abs(r));
        if (i > fade)
            tail = juce::jmax(tail, std::abs(r));
    }
    INFO("peak " << peak << ", max step " << maxStep << ", tail " << tail);
    REQUIRE(peak > 0.05f);       // 奪った直後は、前のノートがまだ聞こえる
    REQUIRE(maxStep < 0.15f);    // いきなり止めると前のノートの振れ幅ぶん跳ぶ
    REQUIRE(tail < 1e-6f);       // 5 ms で消え切る
}

TEST_CASE("note off for a note that is not playing does nothing", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    run(e, 512, midiOf({ juce::MidiMessage::noteOff(1, 70) }));
    REQUIRE(e.activeVoiceCount() == 0);
}

TEST_CASE("repeated note on stacks voices and one note off releases all of them", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 100);
    run(e, 512, m);
    REQUIRE(e.activeVoiceCount() == 2);
    run(e, 512, midiOf({ juce::MidiMessage::noteOff(1, 60) }));
    run(e, (int) (0.3 * hostSr));
    REQUIRE(e.activeVoiceCount() == 0);
}

TEST_CASE("material sample rate different from host keeps the pitch", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial(441.0, 44100.0));
    auto out = run(e, 24000, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(test::estimateFrequency(out, hostSr, 2000) == Approx(441.0).margin(1.0));
}

TEST_CASE("pitch bend changes the pitch of sounding voices", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    run(e, 512, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    auto out = run(e, 12000, midiOf({ juce::MidiMessage::pitchWheel(1, 16383) }));
    REQUIRE(test::estimateFrequency(out, hostSr) == Approx(440.0 * std::pow(2.0, 4.0 / 12.0)).margin(1.0));
}

TEST_CASE("setting a new material while voices sound keeps them playing", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial(440.0));
    run(e, 512, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    e.setMaterial(sineMaterial(220.0));
    auto out = run(e, 12000);
    REQUIRE(e.activeVoiceCount() == 1);
    REQUIRE(test::estimateFrequency(out, hostSr) == Approx(440.0).margin(1.0));
    run(e, 512, midiOf({ juce::MidiMessage::allNotesOff(1) }));
    auto fresh = run(e, 12000, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(test::estimateFrequency(fresh, hostSr, 2000) == Approx(220.0).margin(1.0));
}

TEST_CASE("master gain of -6 dB halves the output", "[core]")
{
    Engine loud;
    prepareEngine(loud, sineMaterial());
    Engine quiet;
    prepareEngine(quiet, sineMaterial());
    quiet.setMasterGainDb(-6.0f);
    run(quiet, 4800);   // なめらかに変わり終えるまで
    auto a = run(loud, 9600, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    auto b = run(quiet, 9600, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(b.getMagnitude(0, 4800, 4800) / a.getMagnitude(0, 4800, 4800) == Approx(0.501).margin(0.01));
}

TEST_CASE("pan fully left silences the right channel", "[core]")
{
    Engine e;
    prepareEngine(e, sineMaterial());
    e.setLayerMix({ 0.0f, -100.0f });
    auto out = run(e, 4800, midiOf({ juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100) }));
    REQUIRE(out.getMagnitude(1, 0, 4800) < 1e-6f);
    REQUIRE(out.getMagnitude(0, 0, 4800) > 0.1f);
}
