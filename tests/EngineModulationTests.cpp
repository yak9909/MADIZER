// モジュレーション（M5）：MACRO・LFO・ENV 1・演奏情報をつなぐ先に足す
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "core/Engine.h"
#include "core/Modulation.h"
#include "core/Wavetable.h"
#include "gui/ModMatrix.h"
#include "gui/ModTargets.h"
#include "plugin/Parameters.h"
#include "plugin/PluginProcessor.h"

using namespace madizer;
using Catch::Approx;

namespace
{
constexpr double sr = 48000.0;

juce::MidiBuffer noteOnAt0(int note = 60)
{
    juce::MidiBuffer b;
    b.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8) 100), 0);
    return b;
}

juce::AudioBuffer<float> render(Engine& e, int samples, const juce::MidiBuffer& midi = {})
{
    juce::AudioBuffer<float> out(2, samples);
    e.process(out, midi);
    return out;
}

void prepare(Engine& e)
{
    e.prepare(sr, 512);
    e.setMaterial(test::makeMaterial(test::sine(440.0, sr, (int) sr), sr));
}

void setLinks(Engine& e, std::vector<ModLinkSpec> links, std::array<LfoSpec, 6> lfos = {})
{
    auto map = std::make_shared<ModMap>();
    map->links = std::move(links);
    map->lfos = lfos;
    e.setModMap(map);
}

LfoSpec constantLfo(float value)
{
    LfoSpec l;
    l.table.fill(value);
    return l;
}

// CRS の範囲は -64〜64（128 半音。D-099）なので、12 半音は 12 / 128
constexpr float octaveUp = 12.0f / 128.0f;   // CRS の範囲は ±64（D-099）
} // namespace

TEST_CASE("a macro on CRS raises the pitch by the amount of the range", "[core][modulation]")
{
    Engine e;
    prepare(e);
    setLinks(e, { { ModSource::macro1, ModTarget::crs, octaveUp, false } });
    e.setMacros({ 1.0f });
    auto out = render(e, 12000, noteOnAt0());
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(880.0).margin(2.0));

    // MACRO が 0 なら動かない
    Engine still;
    prepare(still);
    setLinks(still, { { ModSource::macro1, ModTarget::crs, octaveUp, false } });
    auto plain = render(still, 12000, noteOnAt0());
    REQUIRE(test::estimateFrequency(plain, sr, 2000) == Approx(440.0).margin(2.0));
}

TEST_CASE("a bipolar link at the middle of the source does not move the value", "[core][modulation]")
{
    Engine e;
    prepare(e);
    setLinks(e, { { ModSource::macro1, ModTarget::crs, octaveUp, true } });
    e.setMacros({ 0.5f });
    auto out = render(e, 12000, noteOnAt0());
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(440.0).margin(2.0));
    // 0 なら下へ 1 オクターブ
    e.setMacros({ 0.0f });
    auto down = render(e, 12000);
    REQUIRE(test::estimateFrequency(down, sr, 2000) == Approx(220.0).margin(2.0));
}

TEST_CASE("an LFO waits for its delay before it moves the pitch", "[core][modulation]")
{
    Engine e;
    prepare(e);
    std::array<LfoSpec, 6> lfos;
    lfos[0] = constantLfo(1.0f);
    lfos[0].delayMs = 250.0f;
    setLinks(e, { { ModSource::lfo1, ModTarget::crs, octaveUp, false } }, lfos);
    auto before = render(e, 9600, noteOnAt0());   // 200 ms
    REQUIRE(test::estimateFrequency(before, sr, 1000) == Approx(440.0).margin(2.0));
    render(e, 4800);
    auto after = render(e, 9600);
    REQUIRE(test::estimateFrequency(after, sr) == Approx(880.0).margin(2.0));
}

TEST_CASE("ENV 2 starts with the note and falls to its sustain", "[core][modulation]")
{
    Engine e;
    prepare(e);
    auto map = std::make_shared<ModMap>();
    map->links.push_back({ (ModSource) ((int) ModSource::env1 + 1), ModTarget::crs, octaveUp, false });
    map->envs[0] = { 0.0f, 0.1f, 0.0f, 0.1f };   // すぐ 1、100 ms で 0 へ
    e.setModMap(map);
    auto start = render(e, 1200, noteOnAt0());   // 25 ms：まだ上の方
    REQUIRE(test::estimateFrequency(start, sr, 200) > 600.0);
    render(e, 9600);
    auto later = render(e, 9600);
    REQUIRE(test::estimateFrequency(later, sr) == Approx(440.0).margin(2.0));
}

TEST_CASE("a macro on the ENV 1 attack slows the start of the note", "[core][modulation]")
{
    Engine fast, slow;
    prepare(fast);
    prepare(slow);
    setLinks(slow, { { ModSource::macro1, envTarget(0, 0), 1.0f, false } });   // ATTACK を 10 秒へ
    slow.setMacros({ 1.0f });
    auto a = render(fast, 4800, noteOnAt0());
    auto b = render(slow, 4800, noteOnAt0());
    REQUIRE(b.getMagnitude(0, 2400, 2400) < 0.1f * a.getMagnitude(0, 2400, 2400));
}

TEST_CASE("SPREAD can be modulated while unison voices sound", "[core][modulation]")
{
    // 2 つのボイス（同じ位相）。SPREAD 0 なら左右とも 2 つ分、100% なら左は 1 つだけ（端まで振ると √2 倍）
    Engine centred, spreadOut;
    for (auto* e : { &centred, &spreadOut })
    {
        prepare(*e);
        e->setUnison({ 2, 0.0f, 0.0f, 0.0f });
    }
    setLinks(spreadOut, { { ModSource::macro1, ModTarget::spread, 1.0f, false } });
    render(spreadOut, 512, noteOnAt0());
    render(centred, 512, noteOnAt0());
    spreadOut.setMacros({ 1.0f });
    render(spreadOut, 2400);   // なめらかに変わり終えるまで
    render(centred, 2400);
    auto a = render(centred, 4800);
    auto b = render(spreadOut, 4800);
    REQUIRE(b.getMagnitude(0, 0, 4800) / a.getMagnitude(0, 0, 4800) == Approx(std::sqrt(0.5)).margin(0.02));
}

TEST_CASE("an LFO rate can be modulated, in Hz and in beats", "[core][modulation]")
{
    LfoSpec hzLfo;   // 2 Hz
    const auto range = modTargetRange(lfoTarget(0, 0));
    REQUIRE(range.convertFrom0to1(range.convertTo0to1(2.0f) + 0.0f) == Approx(2.0f));
    REQUIRE(modulatedValue(lfoTarget(0, 0), hzLfo.rateHz, 1.0f) == Approx(40.0f));
    // ENV の時間は真ん中が 500 ms
    REQUIRE(modTargetRange(envTarget(1, 0)).convertFrom0to1(0.5f) == Approx(500.0f).margin(0.5f));
    REQUIRE(modTargetRange(envTarget(1, 2)).end == 1.0f);   // サステインは 0〜1
}

TEST_CASE("tempo LFO rates are modulated by whole divisions", "[core][modulation]")
{
    LfoSpec l;
    l.timing = LfoSpec::tempo;
    l.division = 5;   // 1/4、120 BPM で 2 Hz
    REQUIRE(Engine::modulatedLfoHz(l, 0.0f, 120.0) == Approx(2.0));
    REQUIRE(Engine::modulatedLfoHz(l, 1.0f / 8.0f, 120.0) == Approx(4.0));    // 1/8
    REQUIRE(Engine::modulatedLfoHz(l, 0.04f, 120.0) == Approx(2.0));          // 半分に届かなければ同じ長さ
    REQUIRE(Engine::modulatedLfoHz(l, -1.0f, 120.0) == Approx(2.0 / 32.0));   // 8 bar
    l.timing = LfoSpec::hz;
    REQUIRE(Engine::modulatedLfoHz(l, 1.0f, 120.0) == Approx(40.0));
}

TEST_CASE("a modulated LFO rate makes the phase run faster", "[core][modulation]")
{
    // 1 回だけ（Envelope）の上りののこぎりを CRS に。1 Hz なら 100 ms ではまだ途中、RATE を 40 Hz にすると終わって 1 オクターブ上
    std::array<LfoSpec, 6> lfos;
    for (int k = 0; k <= lfoTableSize; ++k)
        lfos[0].table[(size_t) k] = (float) k / lfoTableSize;
    lfos[0].mode = LfoSpec::envelope;
    lfos[0].rateHz = 1.0f;
    Engine slow, fast;
    prepare(slow);
    prepare(fast);
    setLinks(slow, { { ModSource::lfo1, ModTarget::crs, octaveUp, false } }, lfos);
    setLinks(fast, { { ModSource::lfo1, ModTarget::crs, octaveUp, false }, { ModSource::macro1, lfoTarget(0, 0), 1.0f, false } }, lfos);
    fast.setMacros({ 1.0f });
    render(slow, 4800, noteOnAt0());
    render(fast, 4800, noteOnAt0());
    auto a = render(slow, 4800);
    auto b = render(fast, 4800);
    REQUIRE(test::estimateFrequency(a, sr) < 560.0);
    REQUIRE(test::estimateFrequency(b, sr) == Approx(880.0).margin(2.0));
}

TEST_CASE("unison DET without links detunes the outer voices by the knob", "[core][modulation]")
{
    // 2 つのボイスを左右の端へ（WIDTH 100%）。Serum 2 と同じく、低いボイスは右・高いボイスは左。
    // DET 100% で一番外が 2 半音（RANGE 2 半音 × 1^2.5。2026-12-12 夜に Serum 2 を測った形）
    Engine e;
    prepare(e);
    e.setUnison({ 2, 1.0f, 1.0f, 0.0f });
    auto out = render(e, 24000, noteOnAt0());
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(440.0 * std::pow(2.0, 2.0 / 12.0)).margin(1.5));
    // DET 50%（初期値）で一番外は 2 × 0.5^2.5 = 0.354 半音
    REQUIRE(unisonOuterSemitones(0.5f) == Approx(0.35355f).margin(1e-4f));
}

TEST_CASE("unison gains follow Serum 2: power sums to one, BLEND moves level between centre and sides", "[core][modulation]")
{
    for (int n : { 1, 2, 3, 4, 7, 16 })
        for (float blend : { 0.0f, 0.5f, 0.75f, 1.0f })
        {
            float power = 0.0f;
            for (int k = 0; k < n; ++k)
            {
                const float position = n == 1 ? 0.0f : 2.0f * (float) k / (float) (n - 1) - 1.0f;
                const float g = unisonGain(n, unisonIsCenter(n, position), blend);
                power += g * g;
            }
            INFO("n " << n << " blend " << blend);
            REQUIRE(power == Approx(1.0f).margin(1e-4f));
        }
    // Serum 2 を測った値（UNI 7、research/plugin-analysis.md §4）：脇 ÷ 中央が BLEND 0 で 0.044、50% で 0.371、75% で 0.766、100% で 1.31
    const auto ratio = [](float b) { return unisonGain(7, false, b) / unisonGain(7, true, b); };
    REQUIRE(ratio(0.0f) == Approx(0.044f).margin(0.005f));
    REQUIRE(ratio(0.5f) == Approx(0.371f).margin(0.02f));
    REQUIRE(ratio(0.75f) == Approx(0.766f).margin(0.04f));
    REQUIRE(ratio(1.0f) == Approx(1.31f).margin(0.03f));
    // 左右：Serum 2 と同じ順。低い方から 右(+1)・左・右、真ん中は 0、上半分は鏡。偶数は真ん中の 2 つも分かれる
    const float seven[] = { 1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 1.0f, -1.0f };
    for (int k = 0; k < 7; ++k)
        REQUIRE(unisonSide(7, 2.0f * (float) k / 6.0f - 1.0f) == seven[k]);
    const float four[] = { 1.0f, -1.0f, 1.0f, -1.0f };
    for (int k = 0; k < 4; ++k)
        REQUIRE(unisonSide(4, 2.0f * (float) k / 3.0f - 1.0f) == four[k]);
}

TEST_CASE("unison RAND moves the start of each voice", "[core][modulation]")
{
    // 上りの直線の素材：最初のサンプルの値が、開始位置を表す。ATTACK 0 で、左（位置 -1 のボイスだけ）を見る
    juce::AudioBuffer<float> ramp(1, (int) sr);
    for (int i = 0; i < ramp.getNumSamples(); ++i)
        ramp.setSample(0, i, (float) i / (float) ramp.getNumSamples());
    const auto firstSample = [&](float randomStart) {
        Engine e;
        e.prepare(sr, 512);
        e.setMaterial(test::makeMaterial(ramp, sr));
        AdsrSettings env;
        env.attackSec = 0.0f;
        e.setAdsrSettings(env);
        e.setUnison({ 2, 0.0f, 1.0f, randomStart });
        auto out = render(e, 64, noteOnAt0());
        return out.getSample(0, 1);
    };
    REQUIRE(firstSample(0.0f) < 1e-4f);
    REQUIRE(firstSample(1.0f) > 1e-4f);   // 最大 50 ms 後ろから（乱数が 0.002 未満だと 4 サンプルに届かない）
}

TEST_CASE("an envelope-mode LFO stops at the end of its shape", "[core][modulation]")
{
    LfoSpec l;
    for (int k = 0; k <= lfoTableSize; ++k)
        l.table[(size_t) k] = (float) k / lfoTableSize;   // のこぎり（上り）
    REQUIRE(l.valueAt(0.5, true) == Approx(0.5f).margin(1e-3));
    REQUIRE(l.valueAt(3.2, true) == Approx(1.0f));        // 1 回だけ：終わりの値で止まる
    REQUIRE(l.valueAt(3.5, false) == Approx(0.5f).margin(1e-3));   // くり返す
}

TEST_CASE("tempo LFO rates follow the beat, dotted and triplet", "[core][modulation]")
{
    LfoSpec l;
    l.timing = LfoSpec::tempo;
    l.division = 5;   // 1/4
    REQUIRE(l.frequency(120.0) == Approx(2.0));
    l.timing = LfoSpec::dotted;
    REQUIRE(l.frequency(120.0) == Approx(2.0 / 1.5));
    l.timing = LfoSpec::triplet;
    REQUIRE(l.frequency(120.0) == Approx(3.0));
}

TEST_CASE("a macro on the master volume lowers the output (global target)", "[core][modulation]")
{
    Engine loud, quiet;
    prepare(loud);
    prepare(quiet);
    setLinks(quiet, { { (ModSource) 1, ModTarget::master, -6.0f / 66.0f, false } });
    quiet.setMacros({ 0.0f, 1.0f });
    render(quiet, 4800);   // なめらかに変わり終えるまで
    auto a = render(loud, 9600, noteOnAt0());
    auto b = render(quiet, 9600, noteOnAt0());
    REQUIRE(b.getMagnitude(0, 4800, 4800) / a.getMagnitude(0, 4800, 4800) == Approx(0.501).margin(0.01));
}

TEST_CASE("velocity on VOL makes soft notes quieter", "[core][modulation]")
{
    Engine e;
    prepare(e);
    setLinks(e, { { ModSource::velocity, ModTarget::vol, 1.0f, true } });   // 両側：ベロシティ 0.5 前後で ±66 dB
    juce::MidiBuffer soft;
    soft.addEvent(juce::MidiMessage::noteOn(1, 60, 0.2f), 0);
    auto out = render(e, 4800, soft);
    Engine plain;
    prepare(plain);
    juce::MidiBuffer same;
    same.addEvent(juce::MidiMessage::noteOn(1, 60, 0.2f), 0);
    auto reference = render(plain, 4800, same);
    REQUIRE(out.getMagnitude(0, 2400, 2400) < 0.5f * reference.getMagnitude(0, 2400, 2400));
}

TEST_CASE("the mod wheel is a source", "[core][modulation]")
{
    Engine e;
    prepare(e);
    setLinks(e, { { ModSource::modWheel, ModTarget::crs, octaveUp, false } });
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::controllerEvent(1, 1, 127), 0);
    m.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    auto out = render(e, 12000, m);
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(880.0).margin(2.0));
}

TEST_CASE("modulated values match the knob ring (sweep) at both ends", "[core][modulation]")
{
    // 画面の輪は値の割合 ± 量。エンジンも同じ割合で足し、範囲に収める
    for (int t = 0; t < modTargetCount; ++t)
    {
        const auto target = (ModTarget) t;
        const auto range = modTargetRange(target);
        const float base = range.convertFrom0to1(0.3f);
        gui::ModLink link { "MACRO 1", modTargetId(target), 0.5, false, false };
        const auto ring = gui::ModMatrix::sweep(0.3, link);
        REQUIRE(range.convertTo0to1(modulatedValue(target, base, 0.5f)) == Approx(ring.getEnd()).margin(1e-4));
        REQUIRE(modulatedValue(target, base, 2.0f) == Approx(range.end));
        REQUIRE(modulatedValue(target, base, -2.0f) == Approx(range.start));
    }
}

TEST_CASE("every source and target of the MOD page is known to the engine or listed as not yet", "[core][modulation]")
{
    for (const auto& name : gui::modcatalog::allSources())
        REQUIRE(modSourceFromName(name).has_value());
    // まだエンジンで動かさないつなぐ先（ポルタメントがまだない GLIDE）。打ち間違いを拾うため、ここに書いたもの以外は対応が要る
    const auto pending = [](const juce::String& id) { return id == "glide"; };
    int known = 0;
    for (const auto& group : gui::modcatalog::targetGroups())
        for (const auto& item : group.items)
        {
            INFO(item.id);
            if (pending(item.id))
                REQUIRE_FALSE(modTargetFromName(item.id).has_value());
            else
            {
                REQUIRE(modTargetFromName(item.id).has_value());
                ++known;
            }
        }
    REQUIRE(known == modTargetCount);
}

TEST_CASE("modulation ranges are the parameter ranges", "[core][modulation]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor p;
    const std::vector<std::pair<ModTarget, const char*>> ids {
        { ModTarget::fin, params::fin }, { ModTarget::crs, params::crs }, { ModTarget::vol, params::vol },
        { ModTarget::pan, params::pan }, { ModTarget::keep, params::formantKeep }, { ModTarget::shift, params::formantShift },
        { ModTarget::speed, params::speed }, { ModTarget::frame, params::frame }, { ModTarget::master, params::master },
        { ModTarget::scan, params::scan }, { ModTarget::detune, params::detune }, { ModTarget::spread, params::spread },
        { ModTarget::rand, params::randomStart }, { envTarget(0, 0), params::attack }, { envTarget(0, 1), params::decay },
        { envTarget(0, 2), params::sustain }, { envTarget(0, 3), params::release } };
    for (auto [target, id] : ids)
    {
        INFO(id);
        auto* param = dynamic_cast<juce::RangedAudioParameter*>(p.getState().getParameter(id));
        REQUIRE(param != nullptr);
        const auto range = modTargetRange(target);
        for (float x : { 0.0f, 0.2f, 0.5f, 0.9f, 1.0f })
            REQUIRE(range.convertFrom0to1(x) == Approx(param->getNormalisableRange().convertFrom0to1(x)).margin(0.06));
    }
}

TEST_CASE("the modulation map is saved with the project", "[core][modulation]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    ModMap map;
    map.links.push_back({ (ModSource) ((int) ModSource::lfo1 + 2), ModTarget::shift, -0.25f, true });
    map.lfos[2].mode = LfoSpec::envelope;
    map.lfos[2].timing = LfoSpec::dotted;
    map.lfos[2].division = 7;
    map.lfos[2].fadeMs = 120.0f;
    map.lfos[2].table.fill(0.25f);
    REQUIRE(modMapFromVar(juce::JSON::parse(juce::JSON::toString(toVar(map)))) == map);

    MadizerAudioProcessor p;
    p.setModMap(map);
    juce::MemoryBlock data;
    p.getStateInformation(data);
    MadizerAudioProcessor q;
    q.setStateInformation(data.getData(), (int) data.getSize());
    REQUIRE(q.getModMap() != nullptr);
    REQUIRE(*q.getModMap() == map);
}

TEST_CASE("a wavetable made from the sample is positioned by the START time (2026-12-12)", "[core]")
{
    Wavetable t;
    t.frames = 3;
    t.frameSources = { 1000.0, 2000.0, 4000.0 };
    REQUIRE(t.positionForSample(0.0) == Approx(0.0));
    REQUIRE(t.positionForSample(1000.0) == Approx(0.0));
    REQUIRE(t.positionForSample(1500.0) == Approx(0.25));   // フレーム 0 と 1 の真ん中
    REQUIRE(t.positionForSample(3000.0) == Approx(0.75));   // フレーム 1 と 2 の真ん中
    REQUIRE(t.positionForSample(9000.0) == Approx(1.0));
    Wavetable builtIn;   // 内蔵波形は位置を持たない
    REQUIRE(builtIn.positionForSample(5000.0) == Approx(0.0));
}
