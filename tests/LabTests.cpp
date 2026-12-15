// 聞き比べの Lab の書き出し（tools/lab/LabRender）を本物の声で確かめる（2026-12-15）
#include "lab/LabLoop.h"
#include "lab/LabRender.h"
#include "lab/LabSustain.h"
#include "lab/LabWaveform.h"

#include "core/AdditiveSynth.h"
#include "core/Analysis.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <iostream>

namespace
{
lab::Material loadVoice(juce::File file = {})
{
    lab::Material m;
    if (file == juce::File())
        file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
        return m;
    const int channels = juce::jmin(2, (int) reader->numChannels);
    m.audio.setSize(channels, (int) juce::jmin<juce::int64>(reader->lengthInSamples, (juce::int64) (reader->sampleRate * 20.0)));
    reader->read(&m.audio, 0, m.audio.getNumSamples(), 0, true, channels > 1);
    m.sampleRate = reader->sampleRate;
    madizer::AnalysisSettings settings;
    auto quick = madizer::analyse(m.audio, m.sampleRate, settings);
    m.analysis = madizer::refinePitch(*quick, madizer::PitchMethod::harvest, settings, {}, &m.audio);
    m.bands = madizer::AdditiveSynth::buildNoiseBands(*m.analysis->harmonic);
    return m;
}

madizer::AnalysisPtr harvestOf(const juce::AudioBuffer<float>& b, double rate)
{
    juce::AudioBuffer<float> mono(1, b.getNumSamples());
    mono.copyFrom(0, 0, b, 0, 0, b.getNumSamples());
    madizer::AnalysisSettings settings;
    const auto quick = madizer::analyse(mono, rate, settings);
    return quick != nullptr ? madizer::refinePitch(*quick, madizer::PitchMethod::harvest, settings) : nullptr;
}

// 出力の刻みごとの高さ ÷ 同じ時刻の素材の高さ（半音）の中央値。sourcePerOutSecond：出力の 1 秒で素材が進む秒数
double semitonesAgainst(const madizer::Analysis& source, const juce::AudioBuffer<float>& out, double rate, double sourcePerOutSecond)
{
    const auto a = harvestOf(out, rate);
    std::vector<double> d;
    for (int f = 0; a != nullptr && f < a->frameCount(); ++f)
    {
        const double t = f * a->framePeriodSec * sourcePerOutSecond;
        const int sf = (int) std::lround(t / source.framePeriodSec);
        if (sf < 0 || sf >= source.frameCount() || a->f0[(size_t) f] <= 0.0f || source.f0[(size_t) sf] <= 0.0f)
            continue;
        d.push_back(12.0 * std::log2(a->f0[(size_t) f] / source.f0[(size_t) sf]));
    }
    if (d.empty())
        return 0.0;
    std::nth_element(d.begin(), d.begin() + (long) d.size() / 2, d.end());
    return d[d.size() / 2];
}
} // namespace

TEST_CASE("Lab: do the PSOLA unvoiced knobs remove the parts left at the original pitch? (diagnostic, 2026-12-15)", "[.][diag]")
{
    // ユーザーの指摘「キーを変えると、無声と判断された所の音が残る」。KEY +7・SPEED 100% で、出力の有声の刻みのうち、
    // 元の高さ（±1 半音）のままのものの割合を、つまみごとに比べる。元の高さは YIN（取りこぼしの少ない方）と Harvest の両方で見る
    std::vector<juce::File> files { juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav"),
                                    juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_B.wav") };
    const auto state = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag_state.xml");
    if (auto xml = juce::XmlDocument::parse(state))
        files.push_back(juce::File(xml->getStringAttribute("materialPath")));
    const double outRate = 48000.0;
    const std::atomic<bool> cancel { false };
    for (const auto& file : files)
    {
        if (! file.existsAsFile())
            continue;
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        juce::AudioBuffer<float> mono(1, m.audio.getNumSamples());
        mono.copyFrom(0, 0, m.audio, 0, 0, m.audio.getNumSamples());
        const auto yin = madizer::analyse(mono, m.sampleRate, madizer::AnalysisSettings {});
        // 2：STRETCH（キーへ移す音）と元の音の時刻のずれ（KEY 0・SPEED 100%）
        {
            const lab::Globals zero;
            const auto st = lab::render(lab::Method::stretch, m, zero, {}, outRate, cancel);
            const auto rs = lab::render(lab::Method::resample, m, zero, {}, outRate, cancel);
            int bestLag = 0;
            double best = -1e9;
            for (int lag = -2400; lag <= 2400; lag += 1)
            {
                double c = 0.0;
                for (int i = 2400; i + 2400 < rs.getNumSamples(); i += 2)
                    c += (double) rs.getSample(0, i) * st.getSample(0, juce::jlimit(0, st.getNumSamples() - 1, i + lag));
                if (c > best)
                {
                    best = c;
                    bestLag = lag;
                }
            }
            std::cout << file.getFileName() << ": STRETCH lag against the source " << bestLag << " samples\n";
        }
        struct Case
        {
            const char* name;
            lab::MethodParams p;
        };
        std::vector<Case> cases;
        cases.push_back({ "default", {} });
        cases.push_back({ "reach 3", {} });
        cases.back().p.reach = 3.0;
        cases.push_back({ "reach 6", {} });
        cases.back().p.reach = 6.0;
        cases.push_back({ "shifted", {} });
        cases.back().p.unvoiced = 1;
        cases.push_back({ "unvoiced -12 dB", {} });
        cases.back().p.unvoicedGainDb = -12.0;
        lab::Globals g;
        g.semitones = 7.0;
        for (const auto& c : cases)
        {
            const auto out = lab::render(lab::Method::psola, m, g, c.p, outRate, cancel);
            juce::AudioBuffer<float> o(1, out.getNumSamples());
            o.copyFrom(0, 0, out, 0, 0, out.getNumSamples());
            const auto a = harvestOf(o, outRate);
            int voiced = 0, original = 0, shifted = 0;
            for (int f = 0; a != nullptr && f < a->frameCount(); ++f)
            {
                if (a->f0[(size_t) f] <= 0.0f)
                    continue;
                const double t = f * a->framePeriodSec;
                const int sf = juce::jlimit(0, m.analysis->frameCount() - 1, (int) std::lround(t / m.analysis->framePeriodSec));
                const int yf = juce::jlimit(0, yin->frameCount() - 1, (int) std::lround(t / yin->framePeriodSec));
                const float ref = m.analysis->f0[(size_t) sf] > 0.0f ? m.analysis->f0[(size_t) sf] : yin->f0[(size_t) yf];
                if (ref <= 0.0f)
                    continue;
                ++voiced;
                const double d = 12.0 * std::log2(a->f0[(size_t) f] / ref);
                original += std::abs(d) < 1.0 ? 1 : 0;
                shifted += std::abs(d - 7.0) < 1.0 ? 1 : 0;
            }
            std::cout << file.getFileName() << " PSOLA +7 " << c.name << ": voiced frames " << voiced << ", left at the original pitch "
                      << 100.0 * original / juce::jmax(1, voiced) << " %, at the key " << 100.0 * shifted / juce::jmax(1, voiced) << " %\n";
        }
    }
}

TEST_CASE("Lab renders every method at the key and SPEED, and PSOLA at ±0 is the source (2026-12-15)", "[lab]")
{
    const auto m = loadVoice();
    if (m.audio.getNumSamples() == 0)
        SKIP("external/World/test/vaiueo2d.wav がない");
    const double outRate = 48000.0;
    const std::atomic<bool> cancel { false };
    const double naturalLength = m.audio.getNumSamples() / m.sampleRate * outRate;
    lab::Globals g;
    g.semitones = 7.0;
    g.speed = 0.5;
    lab::MethodParams p;
    for (int i = 0; i < (int) lab::Method::count; ++i)
    {
        const auto method = (lab::Method) i;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto out = lab::render(method, m, g, p, outRate, cancel);
        const double seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        REQUIRE(out.getNumSamples() > 0);
        bool finite = true;
        for (int s = 0; s < out.getNumSamples(); ++s)
            finite = finite && std::isfinite(out.getSample(0, s));
        CHECK(finite);
        const double semis = semitonesAgainst(*m.analysis, out, outRate, method == lab::Method::resample ? std::pow(2.0, 7.0 / 12.0) : 0.5);
        const double expectedLength = method == lab::Method::resample ? naturalLength / std::pow(2.0, 7.0 / 12.0) : naturalLength / 0.5;
        std::cout << "lab method " << i << ": " << semis << " st, length " << out.getNumSamples() / expectedLength << " x, render " << seconds
                  << " s\n";
        CHECK(semis == Catch::Approx(7.0).margin(1.0));
        CHECK(out.getNumSamples() == Catch::Approx(expectedLength).epsilon(0.01));
    }
    // PSOLA の「キーへ移す」と、無声の大きさ・届く範囲を変えても鳴る
    p.unvoiced = 1;
    p.reach = 3.0;
    p.unvoicedGainDb = -6.0;
    const auto shifted = lab::render(lab::Method::psola, m, g, p, outRate, cancel);
    CHECK(shifted.getNumSamples() > 0);
    // Additive の残り・BLUR・位相の選び
    p.noiseSource = 1;
    p.blurMs = 50.0;
    p.phase = 1;
    CHECK(lab::render(lab::Method::additive, m, g, p, outRate, cancel).getNumSamples() > 0);

    // ±0・SPEED 100%：PSOLA は元の音そのもの（プラグインと同じ D-115）
    lab::Globals same;
    const auto psola = lab::render(lab::Method::psola, m, same, lab::MethodParams {}, outRate, cancel);
    const auto resample = lab::render(lab::Method::resample, m, same, lab::MethodParams {}, outRate, cancel);
    REQUIRE(psola.getNumSamples() == resample.getNumSamples());
    double e = 0.0;
    for (int s = 0; s < psola.getNumSamples(); ++s)
        e += std::abs(psola.getSample(0, s) - resample.getSample(0, s));
    CHECK(e == 0.0);
}

namespace
{
juce::MouseEvent labMouse(juce::Component& c, juce::Point<int> p, juce::Point<int> downAt, juce::ModifierKeys mods = {})
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now,
                            downAt.toFloat(), now, 1, p != downAt);
}
} // namespace

TEST_CASE("Lab waveform: drag cuts the range, click seeks, edges move, wheel zooms (2026-12-15)", "[lab]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto audio = std::make_shared<juce::AudioBuffer<float>>(1, 48000);
    for (int i = 0; i < audio->getNumSamples(); ++i)
        audio->setSample(0, i, 0.5f * std::sin(0.05f * (float) i));
    lab::WaveformView view;
    view.setSize(1000, 120);
    view.setAudio(audio, 48000.0);
    view.setRange(0.0, 1.0);

    double from = -1.0, to = -1.0, seek = -1.0;
    int finals = 0;
    view.onRangeChanged = [&](double f, double t, bool final) {
        from = f;
        to = t;
        finals += final ? 1 : 0;
    };
    view.onSeek = [&](double p) { seek = p; };

    // ドラッグ：x 200 → 600 で範囲 0.2〜0.6
    const juce::Point<int> a { 200, 60 }, b { 600, 60 };
    view.mouseDown(labMouse(view, a, a));
    view.mouseDrag(labMouse(view, { 400, 60 }, a));
    view.mouseDrag(labMouse(view, b, a));
    view.mouseUp(labMouse(view, b, a));
    CHECK(from == Catch::Approx(0.2).margin(0.002));
    CHECK(to == Catch::Approx(0.6).margin(0.002));
    CHECK(finals == 1);
    CHECK(seek < 0.0);

    // クリック（動かさない）：再生位置、範囲は変わらない
    const juce::Point<int> c { 450, 60 };
    view.mouseDown(labMouse(view, c, c));
    view.mouseUp(labMouse(view, c, c));
    CHECK(seek == Catch::Approx(0.45).margin(0.002));
    CHECK(finals == 1);

    // 端をつかむ：TO の端（x 600）を 800 へ
    const juce::Point<int> e { 602, 60 }, f { 800, 60 };
    view.mouseDown(labMouse(view, e, e));
    view.mouseDrag(labMouse(view, f, e));
    view.mouseUp(labMouse(view, f, e));
    CHECK(from == Catch::Approx(0.2).margin(0.002));
    CHECK(to == Catch::Approx(0.8).margin(0.002));
    CHECK(finals == 2);

    // ホイールで拡大：真ん中で拡大すると、x 500 はそのまま 0.5、x 600 は 0.5 より 0.1 未満の所
    juce::MouseWheelDetails w {};
    w.deltaY = 1.0f;
    view.mouseWheelMove(labMouse(view, { 500, 60 }, { 500, 60 }), w);
    view.mouseDown(labMouse(view, { 600, 60 }, { 600, 60 }));
    view.mouseUp(labMouse(view, { 600, 60 }, { 600, 60 }));
    CHECK(seek > 0.5);
    CHECK(seek < 0.6 - 0.01);

    // 描画で落ちない（拡大してサンプルの所まで）
    for (int i = 0; i < 60; ++i)
        view.mouseWheelMove(labMouse(view, { 500, 60 }, { 500, 60 }), w);
    auto image = view.createComponentSnapshot(view.getLocalBounds());
    CHECK(image.getWidth() == 1000);
}

TEST_CASE("Lab waveform: write a picture of vaiueo2d to %TEMP%/madizer_lab/waveform*.png (diagnostic)", "[.][diag]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto m = std::make_shared<lab::Material>(loadVoice());
    REQUIRE(m->audio.getNumSamples() > 0);
    lab::WaveformView view;
    view.setSize(1216, 120);
    view.setAudio(std::shared_ptr<const juce::AudioBuffer<float>>(m, &m->audio), m->sampleRate);
    view.setRange(0.25, 0.6);
    view.getPlayPosition = [] { return 0.4; };
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_lab");
    dir.createDirectory();
    auto save = [&](const char* name) {
        juce::PNGImageFormat png;
        auto f = dir.getChildFile(name);
        f.deleteFile();
        juce::FileOutputStream out(f);
        png.writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), out);
    };
    save("waveform_all.png");
    juce::MouseWheelDetails w {};
    w.deltaY = 1.0f;
    for (int i = 0; i < 25; ++i)
        view.mouseWheelMove(labMouse(view, { 486, 60 }, { 486, 60 }), w);
    save("waveform_zoom.png");
}

TEST_CASE("Lab: how long does each analysis stage take? (diagnostic)", "[.][diag]")
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (auto path : { "external/World/test/vaiueo2d.wav", "A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav",
                       "A:/MyProjects/VST/PitchSculpt/test-audio/test_B.wav" })
    {
        auto file = juce::File::isAbsolutePath(path) ? juce::File(path)
                                                     : juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile(path);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr)
            continue;
        juce::AudioBuffer<float> audio(juce::jmin(2, (int) reader->numChannels), (int) reader->lengthInSamples);
        reader->read(&audio, 0, audio.getNumSamples(), 0, true, audio.getNumChannels() > 1);
        madizer::AnalysisSettings settings;
        auto t0 = juce::Time::getMillisecondCounterHiRes();
        auto quick = madizer::analyse(audio, reader->sampleRate, settings);
        auto t1 = juce::Time::getMillisecondCounterHiRes();
        auto a = madizer::refinePitch(*quick, madizer::PitchMethod::harvest, settings, {}, &audio);
        auto t2 = juce::Time::getMillisecondCounterHiRes();
        auto bands = madizer::AdditiveSynth::buildNoiseBands(*a->harmonic);
        auto t3 = juce::Time::getMillisecondCounterHiRes();
        std::cout << file.getFileName() << " " << audio.getNumSamples() / reader->sampleRate << " s @" << reader->sampleRate
                  << " ch" << audio.getNumChannels() << ": YIN " << (t1 - t0) / 1000 << " s, Harvest+model " << (t2 - t1) / 1000
                  << " s, bands " << (t3 - t2) / 1000 << " s\n";
    }
}

namespace
{
// 隣どうしのサンプルの差の、継ぎ目の前後（±2）での最大と、全体の 99.5 パーセンタイル
std::pair<float, float> seamJump(const juce::AudioBuffer<float>& b, const std::vector<int>& seams)
{
    std::vector<float> d;
    for (int i = 1; i < b.getNumSamples(); ++i)
        d.push_back(std::abs(b.getSample(0, i) - b.getSample(0, i - 1)));
    float atSeam = 0.0f;
    for (const int s : seams)
        for (int i = juce::jmax(1, s - 2); i <= juce::jmin(b.getNumSamples() - 1, s + 2); ++i)
            atSeam = juce::jmax(atSeam, d[(size_t) (i - 1)]);
    std::sort(d.begin(), d.end());
    return { atSeam, d[(size_t) (d.size() * 995 / 1000)] };
}

// 出力の中で読む位置が折り返した所
std::vector<int> wrapsOf(const lab::ReadPath& p, int len)
{
    std::vector<int> out;
    for (int i = 1; i < len; ++i)
        if (p.at(i) < p.at(i - 1))
            out.push_back(i);
    return out;
}
} // namespace

TEST_CASE("Lab loops: Wave and Spec find loops, and looped renders join without jumps (2026-12-15)", "[lab]")
{
    const auto m = loadVoice();
    REQUIRE(m.analysis != nullptr);
    const double n = m.audio.getNumSamples();
    lab::Globals g;
    g.from = 0.25;
    g.to = 0.75;

    const auto wave = lab::findLoops(lab::LoopFinder::wave, m, g.from * n, g.to * n, 1);
    REQUIRE(! wave.empty());
    const auto& best = wave.front();
    CHECK(best.start >= g.from * n);
    CHECK(best.end <= g.to * n);
    // 1 周期：長さがその所の F0 の周期に近い
    const double f0 = m.analysis->f0At((int) best.start);
    REQUIRE(f0 > 0.0);
    CHECK(std::abs(std::log((best.end - best.start) / (m.sampleRate / f0))) < 0.1);
    const auto wave4 = lab::findLoops(lab::LoopFinder::wave, m, g.from * n, g.to * n, 4);
    REQUIRE(! wave4.empty());
    CHECK(std::abs(std::log((wave4.front().end - wave4.front().start) / (4.0 * m.sampleRate / f0))) < 0.1);

    const auto spec = lab::findLoops(lab::LoopFinder::spec, m, g.from * n, g.to * n);
    REQUIRE(! spec.empty());
    CHECK(spec.front().end - spec.front().start > 0.05 * m.sampleRate);
    std::cout << "lab loop: wave " << best.start / n << "-" << best.end / n << " (" << (best.end - best.start) << " samples, f0 " << f0
              << "), spec " << spec.front().start / m.sampleRate << "-" << spec.front().end / m.sampleRate << " s\n";

    const auto madizerLoops = lab::findLoops(lab::LoopFinder::madizer, m, g.from * n, g.to * n);
    CHECK(! madizerLoops.empty());

    // Wave のループで Resample と Additive・PSOLA を 1 秒書き出す：長さどおり、継ぎ目で値が飛ばない
    g.loop = true;
    g.loopFrom = best.start / n;
    g.loopTo = best.end / n;
    g.holdSeconds = 1.0;
    std::atomic<bool> cancel { false };
    for (const auto method : { lab::Method::resample, lab::Method::psola, lab::Method::additive, lab::Method::harmor })
    {
        const auto out = lab::render(method, m, g, {}, 48000.0, cancel);
        CHECK(out.getNumSamples() == 48000);
        const auto path = lab::readPathFor(method, m, g, 48000.0);
        const auto seams = wrapsOf(path, out.getNumSamples());
        CHECK(seams.size() > 5);
        const auto [atSeam, typical] = seamJump(out, seams);
        std::cout << "lab loop method " << (int) method << ": seams " << seams.size() << ", jump " << atSeam << " vs p99.5 " << typical << "\n";
        CHECK(atSeam <= 1.5f * typical);
    }

    // Spec のループで Additive：継ぎ目でも発振器を始め直さない（値が飛ばない）
    g.loopFrom = spec.front().start / n;
    g.loopTo = spec.front().end / n;
    g.holdSeconds = 2.0;
    const auto add = lab::render(lab::Method::additive, m, g, {}, 48000.0, cancel);
    const auto seams = wrapsOf(lab::readPathFor(lab::Method::additive, m, g, 48000.0), add.getNumSamples());
    CHECK(! seams.empty());
    const auto [atSeam, typical] = seamJump(add, seams);
    std::cout << "lab spec loop additive: seams " << seams.size() << ", jump " << atSeam << " vs p99.5 " << typical << "\n";
    CHECK(atSeam <= 1.5f * typical);
    // Harmor 式も同じ（発振器は回したまま。2026-12-16）
    const auto harm = lab::render(lab::Method::harmor, m, g, {}, 48000.0, cancel);
    const auto [harmSeam, harmTypical] = seamJump(harm, wrapsOf(lab::readPathFor(lab::Method::harmor, m, g, 48000.0), harm.getNumSamples()));
    std::cout << "lab spec loop harmor: jump " << harmSeam << " vs p99.5 " << harmTypical << "\n";
    CHECK(harmSeam <= 1.5f * harmTypical);

    // ループを切ると前と同じ長さ（範囲の終わりまで）
    g.loop = false;
    const auto plain = lab::render(lab::Method::resample, m, g, {}, 48000.0, cancel);
    CHECK(std::abs(plain.getNumSamples() - (int) (0.5 * n * 48000.0 / m.sampleRate)) <= 2);
}

TEST_CASE("Lab: how much attack does each method keep after onsets? (diagnostic, 2026-12-15)", "[.][diag]")
{
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        lab::Globals g;
        std::atomic<bool> cancel { false };
        const double outRate = m.sampleRate;   // 出力を素材と同じレートにして、時刻をそのまま比べる
        const auto source = lab::render(lab::Method::resample, m, g, {}, outRate, cancel);
        // 頭のあと 20 ms の高い成分（1 次の差）のエネルギー ÷ 頭の前後 200 ms の全体のエネルギー（音量の差を除く）
        const auto attack = [&](const juce::AudioBuffer<float>& b) {
            double sum = 0.0;
            int count = 0;
            for (const auto& o : m.analysis->onsets)
            {
                if (o.strength < 0.3f)
                    continue;
                const int s = o.sample, e = s + (int) (0.02 * outRate), w0 = s - (int) (0.1 * outRate), w1 = s + (int) (0.1 * outRate);
                if (w0 < 1 || w1 >= b.getNumSamples())
                    continue;
                double hf = 0.0, all = 0.0;
                for (int i = s; i < e; ++i)
                    hf += std::pow(b.getSample(0, i) - b.getSample(0, i - 1), 2.0);
                for (int i = w0; i < w1; ++i)
                    all += std::pow(b.getSample(0, i), 2.0);
                if (all > 1e-9)
                {
                    sum += 10.0 * std::log10(hf / all + 1e-12);
                    ++count;
                }
            }
            return count > 0 ? sum / count : 0.0;
        };
        const double ref = attack(source);
        lab::MethodParams p;
        std::cout << (file == juce::File() ? juce::String("vaiueo2d") : file.getFileName()) << " onsets " << m.analysis->onsets.size()
                  << ": source " << ref << " dB\n";
        const auto resynth = lab::render(lab::Method::resynth, m, g, p, outRate, cancel);
        std::cout << "  resynth " << attack(resynth) - ref << " dB vs source\n";
        for (const double ms : { 0.0, 15.0, 30.0, 60.0 })
        {
            p.attackMs = ms;
            const auto add = lab::render(lab::Method::additive, m, g, p, outRate, cancel);
            std::cout << "  additive attack " << ms << " ms: " << attack(add) - ref << " dB vs source\n";
        }
    }
}

TEST_CASE("Lab loops: the attack sounds only before the first wrap (2026-12-15)", "[lab]")
{
    const auto m = loadVoice();
    REQUIRE(m.analysis != nullptr);
    const double n = m.audio.getNumSamples();
    lab::Globals g;
    g.from = 0.25;
    g.to = 0.75;
    const auto spec = lab::findLoops(lab::LoopFinder::spec, m, g.from * n, g.to * n);
    REQUIRE(! spec.empty());
    g.loop = true;
    g.loopFrom = spec.front().start / n;
    g.loopTo = spec.front().end / n;
    g.holdSeconds = 1.0;
    std::atomic<bool> cancel { false };
    lab::MethodParams with, without;
    with.attackMs = 30.0;   // 長めにして、折り返しのあとに残っていないかを見る
    without.attackMs = 0.0;
    const auto a = lab::render(lab::Method::additive, m, g, with, 48000.0, cancel);
    const auto b = lab::render(lab::Method::additive, m, g, without, 48000.0, cancel);
    const auto seams = wrapsOf(lab::readPathFor(lab::Method::additive, m, g, 48000.0), a.getNumSamples());
    REQUIRE(! seams.empty());
    // 最初の折り返しから 1 ブロック（64 サンプル）より後ろは、アタックの有無で同じ音
    double diff = 0.0;
    for (int i = seams.front() + 64; i < a.getNumSamples(); ++i)
        diff = juce::jmax(diff, (double) std::abs(a.getSample(0, i) - b.getSample(0, i)));
    CHECK(diff < 1e-4);
}

TEST_CASE("Lab: loops and the attack at KEY +7 and SPEED 50% (diagnostic, 2026-12-15)", "[.][diag]")
{
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        const auto name = file == juce::File() ? juce::String("vaiueo2d") : file.getFileName();
        const double n = m.audio.getNumSamples();
        std::atomic<bool> cancel { false };
        // 1) 継ぎ目：Wave（1 周期）のループを KEY +7・SPEED 50% で
        lab::Globals g;
        g.semitones = 7.0;
        g.speed = 0.5;
        const double from = file == juce::File() ? 0.25 : 0.1, to = file == juce::File() ? 0.75 : 0.2;
        const auto wave = lab::findLoops(lab::LoopFinder::wave, m, from * n, to * n, 1);
        const auto spec = lab::findLoops(lab::LoopFinder::spec, m, from * n, to * n);
        g.from = from;
        g.to = to;
        g.loop = true;
        g.holdSeconds = 1.0;
        for (int which = 0; which < 2; ++which)
        {
            const auto& list = which == 0 ? wave : spec;
            if (list.empty())
                continue;
            g.loopFrom = list.front().start / n;
            g.loopTo = list.front().end / n;
            for (const auto method : { lab::Method::resample, lab::Method::stretch, lab::Method::psola, lab::Method::resynth, lab::Method::additive })
            {
                const auto out = lab::render(method, m, g, {}, 48000.0, cancel);
                const auto seams = method == lab::Method::stretch ? std::vector<int> {} : wrapsOf(lab::readPathFor(method, m, g, 48000.0), out.getNumSamples());
                if (seams.empty())
                    continue;
                const auto [atSeam, typical] = seamJump(out, seams);
                std::cout << name << " " << (which == 0 ? "wave" : "spec") << " loop, method " << (int) method << ": jump " << atSeam
                          << " vs p99.5 " << typical << " (x" << atSeam / juce::jmax(1e-9f, typical) << ")\n";
            }
        }
        // 2) アタックの窓（頭の 3 ms 手前〜45 ms）で、出力が元の音とどれだけ相関するか（KEY +7・SPEED 100%。元の高さの持ち込み）
        lab::Globals k;
        k.semitones = 7.0;
        const auto source = lab::render(lab::Method::resample, m, lab::Globals {}, {}, m.sampleRate, cancel);
        for (const double ms : { 0.0, 15.0, 30.0 })
        {
            lab::MethodParams p;
            p.attackMs = ms;
            const auto out = lab::render(lab::Method::additive, m, k, p, m.sampleRate, cancel);
            double so = 0.0, ss = 0.0, oo = 0.0;
            for (const auto& o : m.analysis->onsets)
                for (int i = o.sample - (int) (0.003 * m.sampleRate); i < o.sample + (int) (0.045 * m.sampleRate); ++i)
                    if (i >= 0 && i < out.getNumSamples() && i < source.getNumSamples())
                    {
                        so += (double) source.getSample(0, i) * out.getSample(0, i);
                        ss += (double) source.getSample(0, i) * source.getSample(0, i);
                        oo += (double) out.getSample(0, i) * out.getSample(0, i);
                    }
            std::cout << name << " additive +7 attack " << ms << " ms: share of the output in onset windows that is the source "
                      << (ss > 0 && oo > 0 ? 100.0 * so * so / (ss * oo) : 0.0) << " %\n";
        }
    }
}

TEST_CASE("Lab: Resynth with BLUR, and its loop seam blended like Additive (2026-12-15)", "[lab]")
{
    const auto m = loadVoice();
    REQUIRE(m.analysis != nullptr);
    const double n = m.audio.getNumSamples();
    std::atomic<bool> cancel { false };
    lab::Globals g;
    g.from = 0.25;
    g.to = 0.75;
    // BLUR 0 は今までと同じ音、BLUR 100 ms は音が変わるが長さと大きさはほぼ同じ
    lab::MethodParams plain, blurred;
    blurred.blurMs = 100.0;
    const auto a = lab::render(lab::Method::resynth, m, g, plain, 48000.0, cancel);
    const auto b = lab::render(lab::Method::resynth, m, g, blurred, 48000.0, cancel);
    REQUIRE(a.getNumSamples() == b.getNumSamples());
    double diff = 0.0, ea = 0.0, eb = 0.0;
    for (int i = 0; i < a.getNumSamples(); ++i)
    {
        diff += std::pow(a.getSample(0, i) - b.getSample(0, i), 2.0);
        ea += std::pow(a.getSample(0, i), 2.0);
        eb += std::pow(b.getSample(0, i), 2.0);
    }
    std::cout << "lab resynth blur 100 ms: difference " << 10.0 * std::log10(diff / ea) << " dB, level " << 10.0 * std::log10(eb / ea) << " dB\n";
    CHECK(diff > 1e-6 * ea);
    CHECK(std::abs(10.0 * std::log10(eb / ea)) < 3.0);

    // Spec のループ：継ぎ目 30 ms で混ぜると、継ぎ目の跳びは普段の 1.5 倍以下（混ぜないと 2.3 倍だった）
    const auto spec = lab::findLoops(lab::LoopFinder::spec, m, g.from * n, g.to * n);
    REQUIRE(! spec.empty());
    g.loop = true;
    g.loopFrom = spec.front().start / n;
    g.loopTo = spec.front().end / n;
    g.holdSeconds = 2.0;
    for (const double fade : { 0.0, 0.03 })
    {
        g.spectFadeSeconds = fade;
        for (const auto& p : { plain, blurred })
        {
            const auto out = lab::render(lab::Method::resynth, m, g, p, 48000.0, cancel);
            const auto seams = wrapsOf(lab::readPathFor(lab::Method::resynth, m, g, 48000.0), out.getNumSamples());
            const auto [atSeam, typical] = seamJump(out, seams);
            std::cout << "lab resynth spec loop, seam " << fade * 1000 << " ms, blur " << p.blurMs << " ms: jump x" << atSeam / typical << "\n";
            if (fade > 0.0)
                CHECK(atSeam <= 1.5f * typical);
        }
    }
}

TEST_CASE("Lab: how continuous is Resynth around SPEED 100%? (diagnostic, 2026-12-15)", "[.][diag]")
{
    // SPEED v の出力と SPEED 100% の出力を、20 ms の窓ごとに、読む位置のずれの分だけ時刻をずらして相関を取る（±6 ms で探す。声の 1 周期より広く）。
    // 残りだけ（HARM 1・倍音を消す代わりに NOISE だけを比べる）と、全体を見る
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        std::atomic<bool> cancel { false };
        const double rate = 48000.0;
        lab::Globals g;
        g.from = file == juce::File() ? 0.2 : 0.05;
        g.to = file == juce::File() ? 0.8 : 0.1;
        const auto measure = [&](double speed, const lab::MethodParams& p, const juce::AudioBuffer<float>& ref) {
            lab::Globals s = g;
            s.speed = speed;
            const auto out = lab::render(lab::Method::resynth, m, s, p, rate, cancel);
            const int win = (int) (0.02 * rate), search = (int) (0.006 * rate);
            double sum = 0.0, level = 0.0, refLevel = 0.0;
            int count = 0;
            for (int w = 0; (w + 1) * win + search < out.getNumSamples(); ++w)
            {
                const int o0 = w * win;
                const int r0 = (int) std::lround(o0 * speed);   // 同じ素材の位置の、100% の出力での時刻
                double best = -1.0;
                for (int lag = -search; lag <= search; lag += 2)
                {
                    double ab = 0.0, aa = 0.0, bb = 0.0;
                    for (int i = 0; i < win; ++i)
                    {
                        const int j = r0 + i + lag;
                        if (j < 0 || j >= ref.getNumSamples())
                            continue;
                        const double a = out.getSample(0, o0 + i), b = ref.getSample(0, j);
                        ab += a * b;
                        aa += a * a;
                        bb += b * b;
                    }
                    if (aa > 1e-12 && bb > 1e-12)
                        best = juce::jmax(best, ab / std::sqrt(aa * bb));
                }
                if (best > -1.0)
                {
                    sum += best;
                    ++count;
                }
            }
            for (int i = 0; i < out.getNumSamples(); ++i)
                level += (double) out.getSample(0, i) * out.getSample(0, i);
            for (int i = 0; i < ref.getNumSamples(); ++i)
                refLevel += (double) ref.getSample(0, i) * ref.getSample(0, i);
            level /= out.getNumSamples();
            refLevel /= ref.getNumSamples();
            return std::make_pair(sum / juce::jmax(1, count), 10.0 * std::log10(level / refLevel));
        };
        const auto name = file == juce::File() ? juce::String("vaiueo2d") : file.getFileName();
        for (int part = 0; part < 2; ++part)
        {
            lab::MethodParams p;
            if (part == 1)
                p.harmonics = 1;   // ほぼ残りだけ（基本波 1 本は残る）
            const auto ref = lab::render(lab::Method::resynth, m, g, p, rate, cancel);
            for (const double v : { 1.0, 0.995, 0.99, 0.98, 0.95, 0.9, 0.75, 0.5 })
            {
                const auto [corr, db] = measure(v, p, ref);
                std::cout << name << (part == 0 ? " all" : " mostly residual") << " speed " << v << ": match with 100% " << corr
                          << ", level " << db << " dB\n";
            }
        }
    }
}

TEST_CASE("Lab: Resynth at SPEED 100% joins 99% when it stays resynthesis (diagnostic, 2026-12-15)", "[.][diag]")
{
    // 基準を SPEED 99% の出力にして、100%（再合成のまま・元の音に戻す）と 98% がどれだけ似ているか。
    // 20 ms の窓ごとに、素材の同じ位置の時刻へずらし、±6 ms で一番合う所の相関
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        std::atomic<bool> cancel { false };
        const double rate = 48000.0, refSpeed = 0.99;
        lab::Globals g;
        g.from = file == juce::File() ? 0.2 : 0.05;
        g.to = file == juce::File() ? 0.8 : 0.1;
        const auto render = [&](double speed, int exact) {
            lab::Globals s = g;
            s.speed = speed;
            lab::MethodParams p;
            p.exactAtNatural = exact;
            return lab::render(lab::Method::resynth, m, s, p, rate, cancel);
        };
        const auto ref = render(refSpeed, 0);
        const auto match = [&](const juce::AudioBuffer<float>& out, double speed) {
            const int win = (int) (0.02 * rate), search = (int) (0.006 * rate);
            double sum = 0.0;
            int count = 0;
            for (int w = 0; (w + 1) * win + search < out.getNumSamples(); ++w)
            {
                const int o0 = w * win, r0 = (int) std::lround(o0 * speed / refSpeed);
                double best = -1.0;
                for (int lag = -search; lag <= search; lag += 2)
                {
                    double ab = 0.0, aa = 0.0, bb = 0.0;
                    for (int i = 0; i < win; ++i)
                    {
                        const int j = r0 + i + lag;
                        if (j < 0 || j >= ref.getNumSamples())
                            continue;
                        const double a = out.getSample(0, o0 + i), b = ref.getSample(0, j);
                        ab += a * b;
                        aa += a * a;
                        bb += b * b;
                    }
                    if (aa > 1e-12 && bb > 1e-12)
                        best = juce::jmax(best, ab / std::sqrt(aa * bb));
                }
                if (best > -1.0)
                    sum += best, ++count;
            }
            return sum / juce::jmax(1, count);
        };
        const auto name = file == juce::File() ? juce::String("vaiueo2d") : file.getFileName();
        std::cout << name << " vs 99%: 100% resynthesis " << match(render(1.0, 0), 1.0) << ", 100% source (plugin) "
                  << match(render(1.0, 1), 1.0) << ", 98% " << match(render(0.98, 0), 0.98) << ", 99% again (other grains) "
                  << match(render(0.99, 0), 0.99) << "\n";
    }
}

TEST_CASE("Lab loops: the fluctuation template does not repeat the same section, and joins without jumps (2026-12-15)", "[lab]")
{
    const auto m = loadVoice();
    REQUIRE(m.analysis != nullptr);
    const double n = m.audio.getNumSamples();
    std::atomic<bool> cancel { false };
    lab::Globals g;
    g.from = 0.2;
    g.to = 0.8;
    g.loop = true;
    g.loopFrom = 0.3;
    g.loopTo = 0.55;   // 約 0.2 秒（あ〜い の母音の所）
    g.holdSeconds = 4.0;
    const double loopSamples48 = (g.loopTo - g.loopFrom) * n * 48000.0 / m.sampleRate;
    // 10 ms ごとの音量（dB）の並びの、ループの長さだけずらした相関（くり返しの強さ）と、ばらつき
    const auto envelopeStats = [&](const juce::AudioBuffer<float>& b, double& periodic, double& spreadDb) {
        const int hop = 480, start = (int) (1.0 * 48000.0);   // 頭の 1 秒（アタックと最初の通り）を除く
        std::vector<double> env;
        for (int i = start; i + hop <= b.getNumSamples(); i += hop)
        {
            double e = 0.0;
            for (int k = 0; k < hop; ++k)
                e += (double) b.getSample(0, i + k) * b.getSample(0, i + k);
            env.push_back(10.0 * std::log10(e / hop + 1e-12));
        }
        double mean = 0.0;
        for (auto v : env)
            mean += v;
        mean /= (double) env.size();
        double var = 0.0;
        for (auto v : env)
            var += (v - mean) * (v - mean);
        spreadDb = std::sqrt(var / (double) env.size());
        const int lag = (int) std::lround(loopSamples48 / hop);
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (size_t i = 0; i + (size_t) lag < env.size(); ++i)
        {
            const double a = env[i] - mean, c = env[i + (size_t) lag] - mean;
            ab += a * c;
            aa += a * a;
            bb += c * c;
        }
        periodic = ab / std::sqrt(aa * bb + 1e-12);
    };
    for (const auto method : { lab::Method::resample, lab::Method::resynth, lab::Method::additive })
    {
        double periodic[2] {}, spread[2] {};
        for (int mode = 0; mode < 2; ++mode)
        {
            g.loopMode = mode;
            lab::MethodParams p;
            const auto out = lab::render(method, m, g, p, 48000.0, cancel);
            REQUIRE(out.getNumSamples() == (int) (4.0 * 48000.0));
            envelopeStats(out, periodic[mode], spread[mode]);
        }
        std::cout << "lab template loop, method " << (int) method << ": repetition at the loop length " << periodic[0] << " -> " << periodic[1]
                  << ", level spread " << spread[0] << " -> " << spread[1] << " dB\n";
        CHECK(periodic[1] < periodic[0]);
    }

    // 継ぎ目：区間の切り替えの所で、隣どうしの差が普段の 1.5 倍以下（Resynth と Additive）
    g.loopMode = 1;
    for (const auto method : { lab::Method::resynth, lab::Method::additive })
    {
        const auto out = lab::render(method, m, g, {}, 48000.0, cancel);
        lab::RandomSegments seg(lab::readPathFor(method, m, g, 48000.0).start, g.loopFrom * n, g.loopTo * n, g.segmentMinSeconds * m.sampleRate,
                                g.spectFadeSeconds * m.sampleRate);
        std::vector<int> seams;
        double previous = -1.0;
        const double advance = lab::readPathFor(method, m, g, 48000.0).advance;
        for (int i = 0; i < out.getNumSamples(); ++i)
        {
            double pos = 0.0, bp = 0.0;
            float w = 0.0f;
            seg.next(advance, pos, bp, w);
            if (previous >= 0.0 && std::abs(pos - previous - advance) > 1.0)
                seams.push_back(i);
            previous = pos;
        }
        REQUIRE(seams.size() > 5);
        const auto [atSeam, typical] = seamJump(out, seams);
        std::cout << "lab template loop seams, method " << (int) method << ": " << seams.size() << " seams, jump x" << atSeam / typical << "\n";
        CHECK(atSeam <= 1.5f * typical);
    }
}

TEST_CASE("Lab: with the Lab defaults, Resynth at SPEED 100% and the original key is the source (2026-12-16)", "[lab]")
{
    const auto m = loadVoice();
    REQUIRE(m.analysis != nullptr);
    std::atomic<bool> cancel { false };
    lab::Globals g;
    g.from = 0.2;
    g.to = 0.8;
    const auto res = lab::render(lab::Method::resample, m, g, {}, m.sampleRate, cancel);
    const auto syn = lab::render(lab::Method::resynth, m, g, {}, m.sampleRate, cancel);
    REQUIRE(res.getNumSamples() == syn.getNumSamples());
    double e = 0.0, d = 0.0;
    for (int i = 2048; i < res.getNumSamples(); ++i)   // 頭は残りの粒の重なりがそろうまで除く
    {
        e += (double) res.getSample(0, i) * res.getSample(0, i);
        d += std::pow(res.getSample(0, i) - syn.getSample(0, i), 2.0);
    }
    std::cout << "lab resynth 100% vs resample: " << 10.0 * std::log10(d / e + 1e-30) << " dB\n";
    CHECK(10.0 * std::log10(d / e + 1e-30) < -40.0);
}

namespace
{
// 20 ms ごとの相関（時刻はそろっている。ずらさない）の平均
double windowedCorrelation(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, double rate)
{
    const int win = (int) (0.02 * rate);
    double sum = 0.0;
    int count = 0;
    for (int w = 0; (w + 1) * win <= juce::jmin(a.getNumSamples(), b.getNumSamples()); ++w)
    {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (int i = w * win; i < (w + 1) * win; ++i)
        {
            const double x = a.getSample(0, i), y = b.getSample(0, i);
            ab += x * y, aa += x * x, bb += y * y;
        }
        if (aa > 1e-9 && bb > 1e-9)
            sum += ab / std::sqrt(aa * bb), ++count;
    }
    return sum / juce::jmax(1, count);
}

double rmsOf(const juce::AudioBuffer<float>& b)
{
    double e = 0.0;
    for (int i = 0; i < b.getNumSamples(); ++i)
        e += (double) b.getSample(0, i) * b.getSample(0, i);
    return std::sqrt(e / juce::jmax(1, b.getNumSamples()));
}
} // namespace

TEST_CASE("Lab Harmor: at SPEED 100% and the original key it follows the source, and the phase steering is what does it (2026-12-16)", "[lab]")
{
    const auto m = loadVoice();
    if (m.audio.getNumSamples() == 0)
        SKIP("external/World/test/vaiueo2d.wav がない");
    const std::atomic<bool> cancel { false };
    lab::Globals g;
    g.from = 0.2;
    g.to = 0.8;
    const auto res = lab::render(lab::Method::resample, m, g, {}, m.sampleRate, cancel);
    lab::MethodParams p;
    const auto harm = lab::render(lab::Method::harmor, m, g, p, m.sampleRate, cancel);
    REQUIRE(harm.getNumSamples() == res.getNumSamples());
    p.harmorSharp = 0.0;
    const auto free = lab::render(lab::Method::harmor, m, g, p, m.sampleRate, cancel);
    p.harmorSharp = -1.0;
    const auto onsetsOnly = lab::render(lab::Method::harmor, m, g, p, m.sampleRate, cancel);
    const double c = windowedCorrelation(res, harm, m.sampleRate), c0 = windowedCorrelation(res, free, m.sampleRate),
                 cA = windowedCorrelation(res, onsetsOnly, m.sampleRate);
    const double level = 20.0 * std::log10(rmsOf(harm) / rmsOf(res));
    std::cout << "lab harmor vs source: correlation sharp +100 " << c << ", sharp -100 " << cA << ", sharp 0 " << c0 << ", level " << level
              << " dB\n";
    CHECK(c > 0.9);
    CHECK(c > c0);
    CHECK(std::abs(level) < 1.5);

    // 99% は 100% とつながる（100% だけの特別な道はない）
    lab::Globals slow = g;
    slow.speed = 0.99;
    p.harmorSharp = 1.0;
    const auto s99 = lab::render(lab::Method::harmor, m, slow, p, m.sampleRate, cancel);
    // 時刻が少しずつずれるので、頭の 0.1 秒だけで比べる
    juce::AudioBuffer<float> head100(1, (int) (0.1 * m.sampleRate)), head99(1, (int) (0.1 * m.sampleRate));
    head100.copyFrom(0, 0, harm, 0, 0, head100.getNumSamples());
    head99.copyFrom(0, 0, s99, 0, 0, head99.getNumSamples());
    const double c99 = windowedCorrelation(head100, head99, m.sampleRate);
    std::cout << "lab harmor 99% vs 100% (first 0.1 s): " << c99 << "\n";
    CHECK(c99 > 0.9);
}

TEST_CASE("Lab Harmor: how close is each setting to the source at SPEED 100%? (diagnostic, 2026-12-16)", "[.][diag]")
{
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        const std::atomic<bool> cancel { false };
        lab::Globals g;
        g.from = file == juce::File() ? 0.2 : 0.05;
        g.to = file == juce::File() ? 0.8 : 0.1;
        const auto res = lab::render(lab::Method::resample, m, g, {}, m.sampleRate, cancel);
        const auto name = file == juce::File() ? juce::String("vaiueo2d") : file.getFileName();
        for (const double sharp : { -1.0, -0.5, 0.0, 0.5, 1.0 })
            for (const double ref : { 0.01, 0.1, 1.0 })
                for (const int keep : { 4, 2 })
                {
                    if (sharp <= 0.0 && ref != 0.01)
                        continue;
                    lab::MethodParams p;
                    p.harmorSharp = sharp;
                    p.harmorLockReference = ref;
                    p.harmorKeepEvery = keep;
                    const auto out = lab::render(lab::Method::harmor, m, g, p, m.sampleRate, cancel);
                    std::cout << name << " harmor sharp " << sharp << " lockRef " << ref << " keep " << keep << ": correlation "
                              << windowedCorrelation(res, out, m.sampleRate) << ", level " << 20.0 * std::log10(rmsOf(out) / rmsOf(res)) << " dB\n";
                }
    }
}

namespace
{
// 荒れの目安：5 ms ごとの音量（dB）の隣どうしの差の平均（声のある所だけ）と、4 kHz より上の成分の割合（1 次の差分のエネルギーで近似しない。
// 簡単な 2 次の高域通過）
std::pair<double, double> roughness(const juce::AudioBuffer<float>& b, double rate)
{
    const int win = (int) (0.005 * rate);
    std::vector<double> db;
    double peak = 0.0;
    for (int w = 0; (w + 1) * win <= b.getNumSamples(); ++w)
    {
        double e = 0.0;
        for (int i = w * win; i < (w + 1) * win; ++i)
            e += (double) b.getSample(0, i) * b.getSample(0, i);
        e = std::sqrt(e / win);
        peak = juce::jmax(peak, e);
        db.push_back(20.0 * std::log10(e + 1e-9));
    }
    const double floorDb = 20.0 * std::log10(peak + 1e-9) - 30.0;
    double sum = 0.0;
    int count = 0;
    for (size_t k = 1; k < db.size(); ++k)
        if (db[k] > floorDb && db[k - 1] > floorDb)
            sum += std::abs(db[k] - db[k - 1]), ++count;
    // 高い所：4 kHz の 2 次の高域通過（RBJ）
    const double w0 = 2.0 * juce::MathConstants<double>::pi * 4000.0 / rate, alpha = std::sin(w0) / (2.0 * 0.7071);
    const double c = std::cos(w0), a0 = 1.0 + alpha;
    const double b0 = (1.0 + c) / 2.0 / a0, b1 = -(1.0 + c) / a0, b2 = b0, a1 = -2.0 * c / a0, a2 = (1.0 - alpha) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, hi = 0.0, all = 0.0;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const double x = b.getSample(0, i);
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1, x1 = x, y2 = y1, y1 = y;
        hi += y * y, all += x * x;
    }
    return { sum / juce::jmax(1, count), hi / juce::jmax(1e-12, all) };
}
} // namespace

TEST_CASE("Lab Harmor: roughness when slowed down, per setting (diagnostic, 2026-12-16)", "[.][diag]")
{
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        const std::atomic<bool> cancel { false };
        lab::Globals g;
        g.from = file == juce::File() ? 0.2 : 0.05;
        g.to = file == juce::File() ? 0.8 : 0.1;
        const auto name = file == juce::File() ? juce::String("vaiueo2d") : file.getFileName();
        const auto ref = roughness(lab::render(lab::Method::resample, m, g, {}, m.sampleRate, cancel), m.sampleRate);
        std::cout << name << " source: fluctuation " << ref.first << " dB, high " << ref.second << "\n";
        for (const double speed : { 0.5, 0.25 })
        {
            lab::Globals s = g;
            s.speed = speed;
            for (const auto method : { lab::Method::stretch, lab::Method::additive, lab::Method::resynth })
            {
                const auto r = roughness(lab::render(method, m, s, {}, m.sampleRate, cancel), m.sampleRate);
                std::cout << name << " speed " << speed << " method " << (int) method << ": fluctuation " << r.first << ", high " << r.second << "\n";
            }
            for (const double sharp : { 1.0, -1.0, 0.0 })
                for (const double lockRef : { 0.01, 0.1, 1.0 })
                {
                    if (sharp <= 0.0 && lockRef != 1.0)
                        continue;
                    lab::MethodParams p;
                    p.harmorSharp = sharp;
                    p.harmorLockReference = lockRef;
                    const auto r = roughness(lab::render(lab::Method::harmor, m, s, p, m.sampleRate, cancel), m.sampleRate);
                    std::cout << name << " speed " << speed << " harmor sharp " << sharp << " lockRef " << lockRef << ": fluctuation " << r.first
                              << ", high " << r.second << "\n";
                }
        }
    }
}

// 調べ用：Resample・Resynth・Additive を決まった設定で書き出し、環境変数 LAB_DUMP_DIR のフォルダに WAV で保存する（前後の版の比べ。2026-12-16）
TEST_CASE("Lab dump: write Resample, Resynth and Additive for comparing builds (diagnostic, 2026-12-16)", "[.][dump]")
{
    const auto dir = juce::File(juce::SystemStats::getEnvironmentVariable("LAB_DUMP_DIR", {}));
    REQUIRE(dir.getFullPathName().isNotEmpty());
    dir.createDirectory();
    struct Case
    {
        const char* name;
        double key, speed;
    };
    const Case cases[] = { { "k0_s100", 0, 1.0 }, { "k7_s100", 7, 1.0 }, { "k0_s50", 0, 0.5 }, { "k7_s50", 7, 0.5 }, { "km5_s90", -5, 0.9 },
                           { "k0_s25", 0, 0.25 } };
    for (auto file : { juce::File(), juce::File("A:/MyProjects/VST/PitchSculpt/test-audio/test_A.wav") })
    {
        const auto m = loadVoice(file);
        if (m.analysis == nullptr)
            continue;
        const std::atomic<bool> cancel { false };
        const juce::String src = file == juce::File() ? "vaiueo2d" : "testA";
        for (const auto& c : cases)
            for (const auto method : { lab::Method::resample, lab::Method::resynth, lab::Method::additive })
            {
                lab::Globals g;
                g.from = file == juce::File() ? 0.0 : 0.05;
                g.to = file == juce::File() ? 1.0 : 0.15;
                g.semitones = c.key;
                g.speed = c.speed;
                const auto out = lab::render(method, m, g, {}, 48000.0, cancel);
                const auto f = dir.getChildFile(src + "_" + c.name + "_" + juce::String((int) method) + ".wav");
                f.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> os(f.createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> w(
                    wav.createWriterFor(os.get(), 48000.0, (unsigned) out.getNumChannels(), 32, {}, 0));
                if (w != nullptr)
                {
                    os.release();
                    w->writeFromAudioSampleBuffer(out, 0, out.getNumSamples());
                }
            }
    }
}
