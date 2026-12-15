// 聞き比べの Lab の書き出し（tools/lab/LabRender）を本物の声で確かめる（2026-12-15）
#include "lab/LabRender.h"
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
