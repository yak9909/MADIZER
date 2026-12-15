// 聞き比べの Lab の書き出し（tools/lab/LabRender）を本物の声で確かめる（2026-12-15）
#include "lab/LabRender.h"

#include "core/AdditiveSynth.h"
#include "core/Analysis.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <iostream>

namespace
{
lab::Material loadVoice()
{
    lab::Material m;
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr)
        return m;
    m.audio.setSize(1, (int) reader->lengthInSamples);
    reader->read(&m.audio, 0, m.audio.getNumSamples(), 0, true, false);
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
