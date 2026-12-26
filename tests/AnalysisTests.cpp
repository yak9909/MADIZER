// 解析（02）のテスト。作った音で、解析の結果が合っているかを見る
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "TestSignals.h"
#include "core/PitchTracking.h"

#include <iostream>

using namespace madizer;
using namespace testsignals;

namespace
{
constexpr double framePeriod = 0.005;

std::vector<float> track(PitchMethod method, const std::vector<float>& x, double fs)
{
    return trackPitch(method, x.data(), (int) x.size(), fs, framePeriod, 50.0, 1100.0);
}
} // namespace

TEST_CASE("pitch trackers follow a 220 Hz sawtooth")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const double fs = GENERATE(44100.0, 48000.0);
    const auto x = sawtooth(220.0, 1.0, fs);
    const auto f0 = track(method, x, fs);
    REQUIRE(f0.size() == (size_t) ((double) x.size() / (fs * framePeriod)) + 1);
    REQUIRE(voicedMedian(f0) == Catch::Approx(220.0).epsilon(0.01));
    REQUIRE(voicedRatio(f0) >= 0.9);
}

TEST_CASE("Harvest is run in pieces without seams and can be stopped between them")
{
    // 2 秒ごとの区切りをまたぐ素材：区切りの前後でも高さを取り違えない
    const double fs = 44100.0;
    const auto x = join({ sawtooth(220.0, 2.0, fs), sawtooth(330.0, 3.0, fs) });
    const auto f0 = track(PitchMethod::harvest, x, fs);
    for (size_t i = 0; i < f0.size(); ++i)
    {
        const double t = (double) i * framePeriod;
        if (t < 0.05 || t > 4.95 || std::abs(t - 2.0) < 0.05)
            continue;
        const double truth = t < 2.0 ? 220.0 : 330.0;
        INFO("t = " << t);
        REQUIRE(f0[i] == Catch::Approx(truth).epsilon(0.02));
    }

    int calls = 0;
    const auto stopped = trackPitch(PitchMethod::harvest, x.data(), (int) x.size(), fs, framePeriod, 50.0, 1100.0,
                                    [&calls] { return ++calls > 1; });
    REQUIRE(stopped.empty());
    REQUIRE(calls == 2);
}

TEST_CASE("pitch trackers mark noise as unvoiced")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const auto x = noise(1.0, 44100.0);
    REQUIRE(voicedRatio(track(method, x, 44100.0)) < 0.2);
}

TEST_CASE("pitch trackers follow vibrato")
{
    const auto method = GENERATE(PitchMethod::harvest, PitchMethod::yin);
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs, 50.0, 5.0);
    const auto f0 = track(method, x, fs);
    int good = 0, counted = 0;
    for (size_t i = 0; i < f0.size(); ++i)
    {
        const double t = (double) i * framePeriod;
        if (t < 0.1 || t > 0.9)
            continue;
        ++counted;
        const double truth = 220.0 * std::pow(2.0, 50.0 / 1200.0 * std::sin(6.283185307179586 * 5.0 * t));
        if (f0[i] > 0.0f && std::abs(12.0 * std::log2(f0[i] / truth)) < 1.0)
            ++good;
    }
    REQUIRE((double) good / (double) counted >= 0.9);
}

TEST_CASE("YIN fills voiced runs that Harvest missed and skips single frames (2026-12-15)")
{
    // Harvest が無声にした所で、YIN が minRun 刻み以上続けて有声と言う所だけ YIN の F0 を使う。Harvest の有声の所は変えない
    std::vector<float> harvest { 0, 0, 0, 0, 0, 0, 0, 200, 201, 0, 0, 0 };
    const std::vector<float> yin { 0, 600, 610, 620, 630, 0, 300, 400, 402, 0, 700, 0 };
    fillMissedVoicing(harvest, yin, 4);
    REQUIRE(harvest == std::vector<float> { 0, 600, 610, 620, 630, 0, 0, 200, 201, 0, 0, 0 });
}

// ---- 解析の本体（Task 2） ----
#include "core/Analysis.h"
#include "core/LoopCandidates.h"

namespace
{
juce::AudioBuffer<float> bufferOf(const std::vector<float>& x, int channels = 1)
{
    juce::AudioBuffer<float> b(channels, (int) x.size());
    for (int c = 0; c < channels; ++c)
        b.copyFrom(c, 0, x.data(), (int) x.size());
    return b;
}

AnalysisPtr analyseSignal(const std::vector<float>& x, double fs, int channels = 1)
{
    return analyse(bufferOf(x, channels), fs, AnalysisSettings {});
}

int medianGap(const std::vector<int>& marks)
{
    std::vector<int> gaps;
    for (size_t i = 1; i < marks.size(); ++i)
        gaps.push_back(marks[i] - marks[i - 1]);
    std::nth_element(gaps.begin(), gaps.begin() + (long) gaps.size() / 2, gaps.end());
    return gaps[gaps.size() / 2];
}
} // namespace

TEST_CASE("analysis of a sawtooth")
{
    const double fs = GENERATE(44100.0, 48000.0);
    const int channels = GENERATE(1, 2);
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs), fs, channels);
    REQUIRE(a != nullptr);
    REQUIRE(a->numSamples == (int) fs);
    REQUIRE(a->mono.size() == (size_t) a->numSamples);
    REQUIRE(a->frameCount() == (int) a->f0.size());
    REQUIRE(a->loudnessDb.size() == a->f0.size());
    REQUIRE(a->envelopeBins > 0);
    REQUIRE(a->envelopeDb.size() == (size_t) a->envelopeBins * a->f0.size());
    REQUIRE(a->pitchMarks.size() > 150);
    REQUIRE((double) medianGap(a->pitchMarks) == Catch::Approx(fs / 220.0).epsilon(0.02));
    REQUIRE(a->f0At(a->numSamples / 2) == Catch::Approx(220.0).epsilon(0.01));
}

TEST_CASE("onsets are found at note starts")
{
    const double fs = 44100.0;
    const auto x = join({ silence(0.3, fs), sawtooth(220.0, 0.3, fs), silence(0.3, fs), sawtooth(330.0, 0.3, fs, 0.0, 5.0, 0.8f) });
    const auto a = analyseSignal(x, fs);
    REQUIRE(a->onsets.size() >= 2);
    auto sorted = a->onsets;
    std::sort(sorted.begin(), sorted.end(), [](const Onset& l, const Onset& r) { return l.strength > r.strength; });
    std::vector<int> top { sorted[0].sample, sorted[1].sample };
    std::sort(top.begin(), top.end());
    REQUIRE(std::abs(top[0] - (int) (0.3 * fs)) <= (int) (0.01 * fs));
    REQUIRE(std::abs(top[1] - (int) (0.9 * fs)) <= (int) (0.01 * fs));
    REQUIRE(sorted[0].strength == Catch::Approx(1.0f));
    for (size_t i = 1; i < a->onsets.size(); ++i)
        REQUIRE(a->onsets[i - 1].sample < a->onsets[i].sample);
}

TEST_CASE("representative pitch is the median of voiced frames")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(join({ sawtooth(220.0, 0.5, fs), sawtooth(330.0, 0.5, fs), silence(0.5, fs) }), fs);
    REQUIRE(representativePitch(*a, 0, (int) (0.5 * fs)) == Catch::Approx(220.0).epsilon(0.01));
    REQUIRE(representativePitch(*a, (int) (0.5 * fs), (int) (1.0 * fs)) == Catch::Approx(330.0).epsilon(0.01));
    REQUIRE(representativePitch(*a, (int) (1.1 * fs), (int) (1.5 * fs)) == 0.0f);
}

TEST_CASE("loop candidates fit the period")
{
    const double fs = 44100.0;
    const double period = fs / 220.0;
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs), fs);
    const int from = (int) (0.2 * fs), to = (int) (0.8 * fs);
    const auto list = findLoopCandidates(*a, from, to);
    REQUIRE(! list.empty());
    REQUIRE(list.size() <= 16);
    REQUIRE(list.front().score > 0.8f);
    for (size_t i = 0; i < list.size(); ++i)
    {
        const auto& c = list[i];
        INFO("candidate " << i);
        REQUIRE(c.start >= from);
        REQUIRE(c.end <= to);
        REQUIRE(c.cycles >= 1);
        REQUIRE(std::abs((double) (c.end - c.start) - c.cycles * period) <= 3.0 + 0.005 * c.cycles * period);
        if (i > 0)
            REQUIRE(list[i - 1].score >= c.score);
        for (size_t j = 0; j < i; ++j)
        {
            const bool near = std::abs(list[j].start - c.start) < 2.0 * period
                              && std::abs((list[j].end - list[j].start) - (c.end - c.start)) < period;
            REQUIRE_FALSE(near);
        }
    }
}

TEST_CASE("loop candidates in unvoiced noise use zero crossings")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(noise(1.0, fs), fs);
    const auto list = findLoopCandidates(*a, (int) (0.2 * fs), (int) (0.8 * fs));
    REQUIRE(! list.empty());
    for (const auto& c : list)
    {
        REQUIRE(c.cycles == 0);
        for (const int p : { c.start, c.end })
        {
            REQUIRE(a->mono[(size_t) p - 1] < 0.0f);
            REQUIRE(a->mono[(size_t) p] >= 0.0f);
        }
    }
}

TEST_CASE("analysis survives silence and tiny input")
{
    for (const auto& x : { silence(1.0, 44100.0), std::vector<float>(10, 0.1f) })
    {
        const auto a = analyseSignal(x, 44100.0);
        REQUIRE(a != nullptr);
        REQUIRE(voicedRatio(a->f0) == 0.0);
        REQUIRE(a->pitchMarks.empty());
        REQUIRE(findLoopCandidates(*a, 0, a->numSamples).empty());
        REQUIRE(representativePitch(*a, 0, a->numSamples) == 0.0f);
    }
}

TEST_CASE("analysis stops when asked")
{
    const auto x = sawtooth(220.0, 1.0, 44100.0);
    REQUIRE(analyse(bufferOf(x), 44100.0, AnalysisSettings {}, [] { return true; }) == nullptr);
}

TEST_CASE("refining the pitch replaces only the pitch parts")
{
    const double fs = 44100.0;
    const auto x = join({ silence(0.2, fs), sawtooth(220.0, 0.8, fs) });
    const auto quick = analyseSignal(x, fs);
    REQUIRE(quick->pitchMethod == PitchMethod::yin);
    const auto fine = refinePitch(*quick, PitchMethod::harvest, AnalysisSettings {});
    REQUIRE(fine != nullptr);
    REQUIRE(fine->pitchMethod == PitchMethod::harvest);
    REQUIRE(fine->f0 == track(PitchMethod::harvest, x, fs));
    REQUIRE(fine->onsets.size() == quick->onsets.size());
    REQUIRE(fine->loudnessDb == quick->loudnessDb);
    REQUIRE(fine->envelopeDb.size() == quick->envelopeDb.size());
    REQUIRE(! fine->pitchMarks.empty());
    REQUIRE(refinePitch(*quick, PitchMethod::harvest, AnalysisSettings {}, [] { return true; }) == nullptr);
}

// ---- スライスの分け方（M1） ----
#include "core/Slicing.h"

namespace
{
void requireContiguousFromZero(const std::vector<SliceRange>& s)
{
    REQUIRE_FALSE(s.empty());
    REQUIRE(s.front().start == 0);
    for (size_t i = 1; i < s.size(); ++i)
        REQUIRE(s[i].start == s[i - 1].end);
}
} // namespace

TEST_CASE("slices are made from the analysis")
{
    const double fs = 44100.0;
    const auto words = join({ silence(0.3, fs), sawtooth(220.0, 0.3, fs), silence(0.3, fs), sawtooth(330.0, 0.3, fs) });
    const auto a = analyseSignal(words, fs);

    SECTION("transient")
    {
        const auto s = makeSlices(*a, SliceMethod::transient, 0.5f, 120.0);
        requireContiguousFromZero(s);
        REQUIRE(s.size() >= 3);
        REQUIRE(std::abs(s[1].start - (int) (0.3 * fs)) < (int) (0.02 * fs));
    }
    SECTION("equal and beat")
    {
        REQUIRE(makeSlices(*a, SliceMethod::equal, 0.5f, 120.0).size() == 8);
        REQUIRE(makeSlices(*a, SliceMethod::equal, 0.0f, 120.0).size() == 2);
        const auto beats = makeSlices(*a, SliceMethod::beat, 0.0f, 120.0);   // 1 拍 0.5 秒、1.2 秒の素材
        requireContiguousFromZero(beats);
        REQUIRE(beats.size() == 3);
    }
    SECTION("silence drops the quiet parts")
    {
        const auto s = makeSlices(*a, SliceMethod::silence, 0.5f, 120.0);
        REQUIRE(s.size() == 2);
        REQUIRE(std::abs(s[0].start - (int) (0.3 * fs)) < (int) (0.02 * fs));
        REQUIRE(std::abs(s[0].end - (int) (0.6 * fs)) < (int) (0.02 * fs));
        REQUIRE(std::abs(s[1].start - (int) (0.9 * fs)) < (int) (0.02 * fs));
    }
    SECTION("none and manual are one slice; the count is capped")
    {
        REQUIRE(makeSlices(*a, SliceMethod::none, 0.5f, 120.0).size() == 1);
        REQUIRE(makeSlices(*a, SliceMethod::manual, 0.5f, 120.0).size() == 1);
        REQUIRE(makeSlices(*a, SliceMethod::equal, 1.0f, 120.0, 4).size() == 4);
    }
}

TEST_CASE("pitch slicing cuts where the note changes")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(join({ sawtooth(220.0, 0.5, fs), sawtooth(330.0, 0.5, fs) }), fs);
    const auto s = makeSlices(*a, SliceMethod::pitch, 0.5f, 120.0);
    requireContiguousFromZero(s);
    REQUIRE(s.size() == 2);
    REQUIRE(std::abs(s[1].start - (int) (0.5 * fs)) < (int) (0.04 * fs));
}

// ---- PSOLA（M4） ----
#include "core/Psola.h"
#include "core/PeriodGrain.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace
{
std::vector<float> renderPsola(const juce::AudioBuffer<float>& audio, const Analysis& a, double pitchScale, double advance,
                               double formant, int samples, double startAt)
{
    Psola psola;
    psola.prepare();
    psola.reset();
    const Psola::Source source { &audio, &a, 1.0 };
    std::vector<float> out((size_t) samples);
    double position = startAt;
    for (int i = 0; i < samples; ++i)
    {
        float l = 0.0f, r = 0.0f;
        psola.next(source, position, advance, pitchScale, formant, l, r);
        out[(size_t) i] = l;
        position += advance;
    }
    return out;
}
} // namespace

TEST_CASE("PSOLA changes the pitch without changing the length, and the length without the pitch")
{
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs);
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    const double fifth = std::pow(2.0, 7.0 / 12.0);

    const auto up = renderPsola(buffer, *a, fifth, 1.0, 1.0, (int) (0.8 * fs), 0.1 * fs);
    REQUIRE(voicedMedian(track(PitchMethod::yin, up, fs)) == Catch::Approx(220.0 * fifth).epsilon(0.02));
    REQUIRE(voicedRatio(track(PitchMethod::yin, up, fs)) > 0.8);

    const auto slow = renderPsola(buffer, *a, 1.0, 0.5, 1.0, (int) (1.6 * fs), 0.1 * fs);   // 半分の速さ：倍の長さ
    REQUIRE(voicedMedian(track(PitchMethod::yin, slow, fs)) == Catch::Approx(220.0).epsilon(0.02));

    // 音量はおおよそ元と同じ（重ね足しの割り算）
    float peakIn = 0.0f, peakOut = 0.0f;
    for (auto v : x)
        peakIn = std::max(peakIn, std::abs(v));
    for (size_t i = 4410; i < up.size(); ++i)
        peakOut = std::max(peakOut, std::abs(up[i]));
    REQUIRE(peakOut > 0.5f * peakIn);
    REQUIRE(peakOut < 2.0f * peakIn);

    // フォルマントを動かしても高さは変わらない
    const auto shifted = renderPsola(buffer, *a, 1.0, 1.0, std::pow(2.0, 4.0 / 12.0), (int) (0.8 * fs), 0.1 * fs);
    REQUIRE(voicedMedian(track(PitchMethod::yin, shifted, fs)) == Catch::Approx(220.0).epsilon(0.02));
}

namespace
{
// 出力が目標の周期でどれだけきれいにくり返すか（その周期だけずらした正規化自己相関。1 で完全にくり返す）
double periodicity(const std::vector<float>& x, double period)
{
    double xy = 0.0, xx = 0.0, yy = 0.0;
    for (size_t i = 0; i + (size_t) period + 2 < x.size(); ++i)
    {
        const double pos = (double) i + period;
        const size_t k = (size_t) pos;
        const double t = pos - (double) k;
        const double y = x[k] + (x[k + 1] - x[k]) * t;
        xy += x[i] * y;
        xx += (double) x[i] * x[i];
        yy += y * y;
    }
    return xy / std::sqrt(xx * yy + 1e-30);
}

// 音量の揺れ：4 周期ごとの RMS のばらつき（標準偏差 ÷ 平均）
double loudnessRipple(const std::vector<float>& x, double period)
{
    const int w = (int) (4.0 * period);
    std::vector<double> rms;
    for (size_t i = 0; i + (size_t) w <= x.size(); i += (size_t) w)
    {
        double e = 0.0;
        for (int k = 0; k < w; ++k)
            e += (double) x[i + (size_t) k] * x[i + (size_t) k];
        rms.push_back(std::sqrt(e / w));
    }
    double mean = 0.0, var = 0.0;
    for (auto r : rms)
        mean += r;
    mean /= (double) rms.size();
    for (auto r : rms)
        var += (r - mean) * (r - mean);
    return std::sqrt(var / (double) rms.size()) / mean;
}
} // namespace

TEST_CASE("pitch marks follow the waveform smoothly, to a fraction of a sample (2026-12-12)")
{
    const double fs = 44100.0;
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs, 30.0, 5.0), fs);   // ±30 セントのビブラート
    REQUIRE(a->pitchMarkTimes.size() == a->pitchMarks.size());
    REQUIRE(a->pitchMarkTimes.size() > 150);
    // 隣どうしの間隔の変わり方（2 階差）は、ビブラートでは周期の 0.1% にも満たない。揺れはそれより大きく出る
    std::vector<double> jitter;
    for (size_t i = 2; i < a->pitchMarkTimes.size(); ++i)
    {
        const double g1 = a->pitchMarkTimes[i] - a->pitchMarkTimes[i - 1], g0 = a->pitchMarkTimes[i - 1] - a->pitchMarkTimes[i - 2];
        jitter.push_back(std::abs(g1 - g0) / g1);
    }
    std::nth_element(jitter.begin(), jitter.begin() + (long) jitter.size() / 2, jitter.end());
    const double median = jitter[jitter.size() / 2];
    std::cout << "pitch mark jitter (median): " << median * 100.0 << " % of the period\n";
    REQUIRE(median < 0.003);   // 0.3%（粗さが出始める 0.5〜1% より小さい）
}

TEST_CASE("PSOLA aligns weakly pitched audio when pitch marks drop out", "[psola]")
{
    Analysis missing;
    missing.sampleRate = 48000;
    missing.numSamples = 48000;
    missing.f0.assign(201, 0.0f);
    juce::AudioBuffer<float> audio(1, missing.numSamples);
    juce::Random rng(42);
    for (int i = 0; i < missing.numSamples; ++i)
        audio.setSample(0, i, (float) std::sin(juce::MathConstants<double>::twoPi * i / 160.0)
                              + 0.06f * (rng.nextFloat() - 0.5f));
    const auto y = renderPsola(audio, missing, 1.0, 0.5, 1.0, 36000, 4800);
    const double correlation = periodicity(y, 160);
    INFO("300 Hz periodicity with no pitch marks: " << correlation);
    REQUIRE(correlation > 0.98);
}

TEST_CASE("PSOLA output repeats cleanly at the target period (no roughness, 2026-12-12)")
{
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs);
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    for (const double semitones : { 0.0, 7.0, 12.0, -7.0, 3.0, -12.0, -24.0 })
    {
        const double scale = std::pow(2.0, semitones / 12.0);
        const auto out = renderPsola(buffer, *a, scale, 1.0, 1.0, (int) (0.7 * fs), 0.1 * fs);
        const std::vector<float> body(out.begin() + 4410, out.end());
        const double period = fs / (220.0 * scale);
        const double r = periodicity(body, period);
        const double ripple = loudnessRipple(body, period);
        double ein = 0.0, eout = 0.0;
        for (size_t i = 0; i < body.size(); ++i)
        {
            ein += (double) x[i + 8820] * x[i + 8820];
            eout += (double) body[i] * body[i];
        }
        const double db = 10.0 * std::log10(eout / ein);
        std::cout << "PSOLA " << semitones << " st: periodicity " << r << ", loudness ripple " << ripple << ", level " << db << " dB\n";
        INFO(semitones << " semitones: periodicity " << r << ", ripple " << ripple << ", level " << db << " dB");
        if (semitones >= -7.0)
        {
            REQUIRE(r > 0.999);   // 2026-12-12 より前の形（2 周期の窓）は 0.996
            REQUIRE(ripple < 0.05);
        }
        // 基本波が一番強いのこぎり波は、フォルマントを保って高くすると倍音が減るぶん下がる（+12 半音で約 −4 dB。補正の前は約 −1 dB）。
        // 声に近い音（フォルマントの山が強い）でそろえる補正にしたため（下のテスト。補正の前は +12 半音で約 +2 dB）
        REQUIRE(std::abs(db) < 5.0);
    }
}

#include "core/Engine.h"
#include "core/RegionMap.h"
#include "core/MaterialPool.h"

TEST_CASE("the engine plays PSOLA at the key's pitch and falls back to resampling without analysis")
{
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs);
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(x));
    const auto a = analyse(pool.get(id)->audio, fs, AnalysisSettings {});
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(a);
    engine.setPlayback({ PlaybackMethod::psola, 0.5f, 1.0f, 0.0f });   // 半分の速さ

    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, 1.0f), 0);   // C3 から 5 度上
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (1.5 * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    const std::vector<float> body(out.begin() + (long) (0.1 * fs), out.end());
    REQUIRE(voicedMedian(track(PitchMethod::yin, body, fs)) == Catch::Approx(220.0 * std::pow(2.0, 7.0 / 12.0)).epsilon(0.02));
    REQUIRE(engine.activeVoiceCount() == 1);   // 半分の速さなので 1.5 秒でもまだ鳴っている
}

TEST_CASE("the engine plays GRAIN PERIOD from the zone in the region map, as long as the key is held", "[grain][period]")
{
    // 前半 220 Hz、後半 330 Hz。ゾーンを後半に置くと、C3 で 330 Hz（ゾーンの元の高さ）
    const double fs = 44100.0;
    auto x = sawtooth(220.0, 0.5, fs);
    const auto high = sawtooth(330.0, 0.5, fs);
    x.insert(x.end(), high.begin(), high.end());
    MaterialPool pool;
    const auto id = pool.add("two", {}, fs, bufferOf(x));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analyse(pool.get(id)->audio, fs, AnalysisSettings {}));
    PlaybackSettings p;
    p.grain.on = true;   // PERIOD は初期値
    engine.setPlayback(p);
    auto map = std::make_shared<RegionMap>();
    map->regions.push_back({});
    map->grainZoneStart = 0.55 * fs;
    map->grainZoneEnd = 0.95 * fs;
    engine.setRegionMap(map);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> out;
    std::vector<float> heads;   // ブロックごとのカーソルの位置
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (2.0 * fs / 512); ++b)   // 素材（1 秒）より長く押す
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        heads.push_back(engine.playhead(0));
    }
    REQUIRE(engine.activeVoiceCount() == 1);
    // START（頭）から普通に再生し（2026-12-13 の指摘「GRAIN がオンだと再生位置から再生されない」）、ゾーンに着いたら粒をずっと鳴らす
    const std::vector<float> head(out.begin() + 2000, out.begin() + (long) (0.4 * fs));
    REQUIRE(voicedMedian(track(PitchMethod::yin, head, fs)) == Catch::Approx(220.0).epsilon(0.02));
    const std::vector<float> tail(out.end() - (long) (0.5 * fs), out.end());
    REQUIRE(voicedMedian(track(PitchMethod::yin, tail, fs)) == Catch::Approx(330.0).epsilon(0.02));
    // カーソル：初めは頭から進み、そのあとはゾーンの中
    REQUIRE(heads[10] == Catch::Approx(11.0 * 512 / x.size()).margin(0.01));   // 11 ブロック鳴らしたところ
    for (size_t i = heads.size() - 20; i < heads.size(); ++i)
        REQUIRE((heads[i] >= 0.54f && heads[i] <= 0.96f));
}

// ---- 波形テーブル（M4） ----
#include "core/Wavetable.h"

TEST_CASE("wavetables play at the key's pitch, from the sample or a built-in wave")
{
    const double fs = 44100.0;
    const auto saw = makeBuiltInWavetable(BuiltInWave::saw);
    REQUIRE(saw->frames == 1);
    REQUIRE(saw->data.size() == (size_t) Wavetable::levels * Wavetable::frameSize);
    // 高い音では倍音を減らした段を読む（なめらかになる）：隣どうしの差が小さい
    float jumpLow = 0.0f, jumpHigh = 0.0f;
    for (int i = 1; i < 200; ++i)
    {
        jumpLow = std::max(jumpLow, std::abs(saw->read(0.0, i / 200.0, 100.0, fs) - saw->read(0.0, (i - 1) / 200.0, 100.0, fs)));
        jumpHigh = std::max(jumpHigh, std::abs(saw->read(0.0, i / 200.0, 5000.0, fs) - saw->read(0.0, (i - 1) / 200.0, 5000.0, fs)));
    }
    REQUIRE(jumpHigh < jumpLow);

    // 素材がなくても内蔵波形は鳴る。ノート 69 で 440 Hz
    Engine engine;
    engine.prepare(fs, 512);
    engine.setWavetable(2, saw);
    PlaybackSettings p;
    p.method = PlaybackMethod::wavetable;
    p.wave = 2;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 1.0f), 0);
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < 60; ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    REQUIRE(voicedMedian(track(PitchMethod::yin, out, fs)) == Catch::Approx(440.0).epsilon(0.01));

    // 素材から：有声の周期を切り出す
    const auto a = analyseSignal(sawtooth(220.0, 1.0, fs), fs);
    const auto fromSample = makeWavetableFromAnalysis(*a);
    REQUIRE(fromSample != nullptr);
    REQUIRE(fromSample->frames == 64);
    REQUIRE(makeWavetableFromAnalysis(*analyseSignal(noise(1.0, fs), fs)) == nullptr);
}

#include "core/AdditiveSynth.h"

TEST_CASE("additive resynthesis follows the key, keeps the harmonic part, and stays clean when slowed (2026-12-15)", "[additive]")
{
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs);
    const auto a = analyse(bufferOf(x), fs, AnalysisSettings {});
    REQUIRE(a->harmonic != nullptr);
    const auto& m = *a->harmonic;
    const auto bands = AdditiveSynth::buildNoiseBands(m);
    const auto render = [&](double scale, double speed, float noise, int samples) {
        AdditiveSynth synth;
        synth.prepare(fs);
        AdditiveSynth::Settings s;
        s.pitchScale = scale;
        s.noise = noise;
        double position = 0.1 * fs;
        synth.start(m, position, s);
        std::vector<float> out((size_t) samples);
        for (int i = 0; i < samples; ++i)
        {
            out[(size_t) i] = synth.next(m, bands.get(), position, s);
            position += speed;
        }
        return out;
    };
    // 元の高さ・元の速さ：倍音の部分（元の音 − 残り）とよく似る（位相は鳴らし始めに元へ合わせ、そのあとは自由に回る）
    // （頭の 50 ms で波形の相関。そのあとは位相が自由に回って少しずつずれるので、音量だけを見る）
    const auto same = render(1.0, 1.0, 0.0f, (int) (0.5 * fs));
    double xy = 0.0, xx = 0.0, yy = 0.0, hAll = 0.0, yAll = 0.0;
    const float* res = m.residual.getReadPointer(0);
    for (int i = 0; i < (int) same.size(); ++i)
    {
        const double h = (double) x[(size_t) i + 4410] - res[i + 4410];
        if (i < 2205)
        {
            xy += h * same[(size_t) i];
            xx += h * h;
            yy += (double) same[(size_t) i] * same[(size_t) i];
        }
        hAll += h * h;
        yAll += (double) same[(size_t) i] * same[(size_t) i];
    }
    const double corr = xy / std::sqrt(xx * yy);
    std::cout << "additive 0 st: correlation with the harmonic part (first 50 ms) " << corr << ", level " << 10.0 * std::log10(yAll / hAll)
              << " dB\n";
    CHECK(corr > 0.95);
    CHECK(std::abs(10.0 * std::log10(yAll / hAll)) < 1.5);
    // キーの高さ
    const auto up = render(std::pow(2.0, 7.0 / 12.0), 1.0, 0.0f, (int) (0.5 * fs));
    CHECK(voicedMedian(track(PitchMethod::yin, up, fs)) == Catch::Approx(220.0 * std::pow(2.0, 7.0 / 12.0)).epsilon(0.02));
    // SPEED 25%：くり返しがきれい（粒のくり返しがない）で、音量の揺れも小さい
    const auto slow = render(1.0, 0.25, 0.0f, (int) (1.0 * fs));
    const std::vector<float> body(slow.begin() + 4410, slow.end());
    const double r = periodicity(body, fs / 220.0), ripple = loudnessRipple(body, fs / 220.0);
    std::cout << "additive SPEED 25%: periodicity " << r << ", ripple " << ripple << "\n";
    CHECK(r > 0.999);
    CHECK(ripple < 0.02);
    // 雑音：ノイズの素材なら、雑音だけで元に近い大きさ
    const auto n = noise(1.0, fs);
    const auto an = analyse(bufferOf(n), fs, AnalysisSettings {});
    const auto nb = AdditiveSynth::buildNoiseBands(*an->harmonic);
    AdditiveSynth synth;
    synth.prepare(fs);
    AdditiveSynth::Settings s;
    synth.start(*an->harmonic, 0.0, s);
    double ein = 0.0, eout = 0.0;
    for (int i = 0; i < (int) (0.8 * fs); ++i)
    {
        const float v = synth.next(*an->harmonic, nb.get(), (double) i, s);
        if (i > 2205)
        {
            eout += (double) v * v;
            ein += (double) n[(size_t) i] * n[(size_t) i];
        }
    }
    std::cout << "additive on noise: level " << 10.0 * std::log10(eout / ein) << " dB\n";
    CHECK(std::abs(10.0 * std::log10(eout / ein)) < 3.0);
}

TEST_CASE("resynthesis plays the harmonics at the key's pitch with about the original loudness")
{
    const double fs = 44100.0;
    const auto x = sawtooth(220.0, 1.0, fs);
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(x));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analyse(pool.get(id)->audio, fs, AnalysisSettings {}));
    PlaybackSettings p;
    p.method = PlaybackMethod::resynth;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 67, 1.0f), 0);
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (0.8 * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    const std::vector<float> body(out.begin() + (long) (0.1 * fs), out.end());
    REQUIRE(voicedMedian(track(PitchMethod::yin, body, fs)) == Catch::Approx(220.0 * std::pow(2.0, 7.0 / 12.0)).epsilon(0.02));
    double sumIn = 0.0, sumOut = 0.0;
    for (size_t i = 0; i < body.size(); ++i)
    {
        sumIn += (double) x[i + 4410] * x[i + 4410];
        sumOut += (double) body[i] * body[i];
    }
    const double ratio = std::sqrt(sumOut / sumIn);   // ENV のサステイン（0.72）と左右の等パワー（0.71）がかかる
    REQUIRE(ratio > 0.2);
    REQUIRE(ratio < 1.5);
}

// ---- 再合成の倍音と残り（2026-12-12 夜。research/plugin-analysis.md §1-2・§3） ----
namespace
{
// ビブラートつきののこぎり波に息のような雑音を足した、声に近い音
std::vector<float> breathyVoice(double fs, double seconds)
{
    auto x = sawtooth(180.0, seconds, fs, 40.0, 5.5);
    const auto n = noise(seconds, fs, 0.05f, 7);
    for (size_t i = 0; i < x.size() && i < n.size(); ++i)
        x[i] = 0.6f * x[i] + n[i];
    return x;
}

std::vector<float> renderNote(Engine& engine, int note, double seconds, double fs)
{
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (seconds * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    return out;
}
} // namespace

TEST_CASE("the harmonic model explains a voiced sound with a small residual, and harmonics plus residual give the sound back")
{
    const double fs = 44100.0;
    const auto clean = sawtooth(180.0, 1.0, fs, 40.0, 5.5);
    const auto a = analyseSignal(clean, fs);
    REQUIRE(a->harmonic != nullptr);
    const auto& m = *a->harmonic;
    REQUIRE(m.residual.getNumSamples() == (int) clean.size());
    // 有声の真ん中で、残りは元の音より 25 dB 以上小さい（倍音で表せている）
    double sig = 0.0, res = 0.0;
    for (int i = (int) (0.2 * fs); i < (int) (0.8 * fs); ++i)
    {
        sig += (double) clean[(size_t) i] * clean[(size_t) i];
        res += (double) m.residual.getSample(0, i) * m.residual.getSample(0, i);
    }
    INFO("residual " << 10.0 * std::log10(res / sig) << " dB");
    REQUIRE(10.0 * std::log10(res / sig) < -25.0);
    // 雑音だけなら倍音はほとんどなく、残りがほぼ全部
    const auto n = noise(0.5, fs, 0.3f, 3);
    const auto an = analyseSignal(n, fs);
    double nres = 0.0, nsig = 0.0;
    for (int i = 0; i < (int) n.size(); ++i)
    {
        nsig += (double) n[(size_t) i] * n[(size_t) i];
        nres += (double) an->harmonic->residual.getSample(0, i) * an->harmonic->residual.getSample(0, i);
    }
    REQUIRE(nres / nsig > 0.8);
}

TEST_CASE("resynthesis at SPEED 100 % and the original pitch sounds like resampling (2026-12-12 night)")
{
    // ユーザーの指摘「SPEED が 100% なのに Resample と音が違う」：倍音（実測の大きさと位相）＋残りで、元の音に戻る
    const double fs = 44100.0;
    const auto x = breathyVoice(fs, 1.2);
    MaterialPool pool;
    const auto id = pool.add("voice", {}, fs, bufferOf(x));
    const auto a = analyse(pool.get(id)->audio, fs, AnalysisSettings {});
    std::vector<float> outs[2];
    for (int k = 0; k < 2; ++k)
    {
        Engine engine;
        engine.prepare(fs, 512);
        engine.setMaterial(pool.get(id));
        engine.setAnalysis(a);
        PlaybackSettings p;
        p.method = k == 0 ? PlaybackMethod::resample : PlaybackMethod::resynth;
        engine.setPlayback(p);
        outs[k] = renderNote(engine, 60, 1.0, fs);
    }
    double ref = 0.0, diff = 0.0;
    for (size_t i = (size_t) (0.05 * fs); i < outs[0].size(); ++i)
    {
        ref += (double) outs[0][i] * outs[0][i];
        diff += (double) (outs[1][i] - outs[0][i]) * (outs[1][i] - outs[0][i]);
    }
    INFO("difference " << 10.0 * std::log10(diff / ref) << " dB");
    REQUIRE(10.0 * std::log10(diff / ref) < -40.0);
}

TEST_CASE("resynthesis with one harmonic and no noise plays a sine at the key's pitch")
{
    const double fs = 44100.0;
    const auto x = breathyVoice(fs, 1.0);
    MaterialPool pool;
    const auto id = pool.add("voice", {}, fs, bufferOf(x));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analyse(pool.get(id)->audio, fs, AnalysisSettings {}));
    PlaybackSettings p;
    p.method = PlaybackMethod::resynth;
    p.harmonics = 1;
    p.noise = 0.0f;
    engine.setPlayback(p);
    const auto out = renderNote(engine, 67, 0.8, fs);
    const std::vector<float> body(out.begin() + (long) (0.1 * fs), out.end());
    REQUIRE(voicedMedian(track(PitchMethod::yin, body, fs)) == Catch::Approx(180.0 * std::pow(2.0, 7.0 / 12.0)).epsilon(0.02));
    // 正弦波に近い：となりの差（高い周波数の量）が小さい。のこぎり波なら頂点で大きく飛ぶ
    float peak = 0.0f, jump = 0.0f;
    for (size_t i = 1; i < body.size(); ++i)
    {
        peak = std::max(peak, std::abs(body[i]));
        jump = std::max(jump, std::abs(body[i] - body[i - 1]));
    }
    REQUIRE(peak > 0.05f);
    REQUIRE(jump < peak * 0.1f);   // 270 Hz の正弦波なら 1 サンプルの差は振幅の約 4%
}

TEST_CASE("stretch markers lengthen PSOLA and STRETCH without changing the pitch (D-076)")
{
    RegionMap map;
    map.stretch = { { 1000.0, 3000.0 }, { 2000.0, 4000.0 } };   // 0〜1000 を 3 倍、1000〜2000 は 1 倍
    REQUIRE(map.stretchRate(500.0) == Catch::Approx(3.0));
    REQUIRE(map.stretchRate(1500.0) == Catch::Approx(1.0));
    REQUIRE(map.stretchRate(2500.0) == Catch::Approx(1.0));
    REQUIRE(regionMapFromVar(toVar(map)).stretch == map.stretch);

    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analyse(pool.get(id)->audio, fs, AnalysisSettings {}));
    PlaybackSettings p;
    SECTION("PSOLA") { p.method = PlaybackMethod::psola; }
    SECTION("STRETCH") { p.method = PlaybackMethod::resample; p.stretch = true; }
    engine.setPlayback(p);
    auto stretched = std::make_shared<RegionMap>();
    stretched->stretch = { { fs, 2.0 * fs } };   // 素材全体を 2 倍の長さに
    stretched->regions.push_back({});
    engine.setRegionMap(stretched);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (1.5 * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    REQUIRE(engine.activeVoiceCount() == 1);   // 1 秒の素材が 1.5 秒たってもまだ鳴る
    const std::vector<float> body(out.begin() + (long) (0.1 * fs), out.end());
    REQUIRE(voicedMedian(track(PitchMethod::yin, body, fs)) == Catch::Approx(220.0).epsilon(0.02));
}


TEST_CASE("SPEED 0% with Trigger still releases on note off")
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analyse(pool.get(id)->audio, fs, AnalysisSettings {}));
    engine.setPlayback({ PlaybackMethod::psola, 0.0f, 1.0f, 0.0f });
    auto map = std::make_shared<RegionMap>();
    RegionSpec r;
    r.trigger = true;
    map->regions.push_back(r);
    engine.setRegionMap(map);
    AdsrSettings env;
    env.releaseSec = 0.01f;
    engine.setAdsrSettings(env);
    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer on, off;
    on.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    off.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
    engine.process(block, on);
    engine.process(block, off);
    for (int b = 0; b < 10; ++b)
        engine.process(block, {});
    REQUIRE(engine.activeVoiceCount() == 0);
}

// ---- タイムストレッチ（リサンプル再生の STRETCH。2026-12-12-playback-rework-design.md §1-3） ----
namespace
{
struct StretchRun
{
    std::vector<float> out;
    double stoppedAt = -1.0;   // 鳴り終わった時刻（秒）。上限まで鳴っていたら -1
};

// 素材を STRETCH で鳴らし、鳴り終わるか seconds までの出力（左）を返す
StretchRun runStretch(const std::vector<float>& x, double materialRate, int note, float speed, float keep, double seconds)
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("x", {}, materialRate, bufferOf(x));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    PlaybackSettings p;
    p.method = PlaybackMethod::resample;
    p.stretch = true;
    p.speed = speed;
    p.formantKeep = keep;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
    StretchRun run;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (seconds * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        run.out.insert(run.out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        if (engine.activeVoiceCount() == 0)
        {
            run.stoppedAt = (double) (b + 1) * 512.0 / fs;
            break;
        }
    }
    return run;
}

std::vector<float> slice(const std::vector<float>& x, double fromSec, double toSec, double fs)
{
    return { x.begin() + (long) (fromSec * fs), x.begin() + (long) std::min((double) x.size(), toSec * fs) };
}

// 倍音の大きさの重心（Hz）。f0 の倍音ごとに、その周波数の成分の強さを求める
double harmonicCentroid(const std::vector<float>& x, double f0, double fs)
{
    double weighted = 0.0, total = 0.0;
    for (int k = 1; k * f0 < 8000.0; ++k)
    {
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double ph = 6.283185307179586 * k * f0 * (double) i / fs;
            re += x[i] * std::cos(ph);
            im += x[i] * std::sin(ph);
        }
        const double power = re * re + im * im;
        weighted += power * k * f0;
        total += power;
    }
    return total > 0.0 ? weighted / total : 0.0;
}

// 220 Hz の倍音を、1000 Hz を山にした包絡（フォルマントの代わり）で足した音
std::vector<float> formantVowel(double seconds, double fs)
{
    std::vector<float> out((size_t) (seconds * fs));
    for (size_t i = 0; i < out.size(); ++i)
    {
        double v = 0.0;
        for (int k = 1; k * 220.0 < 8000.0; ++k)
        {
            const double f = k * 220.0;
            const double amp = std::exp(-std::pow((f - 1000.0) / 500.0, 2.0));
            v += amp * std::sin(6.283185307179586 * f * (double) i / fs);
        }
        out[i] = (float) (0.3 * v);
    }
    return out;
}
} // namespace

TEST_CASE("time stretch changes the pitch without the length, and SPEED changes the length without the pitch")
{
    const double fs = 44100.0;
    const auto saw = sawtooth(220.0, 1.0, fs);

    SECTION("an octave up keeps the length of the material")
    {
        const auto run = runStretch(saw, fs, 72, 1.0f, 1.0f, 2.0);
        REQUIRE(voicedMedian(track(PitchMethod::yin, slice(run.out, 0.1, 0.8, fs), fs)) == Catch::Approx(440.0).epsilon(0.02));
        REQUIRE(run.stoppedAt > 0.95);    // リサンプル再生なら 0.5 秒で終わる
        REQUIRE(run.stoppedAt < 1.35);    // 素材の 1 秒 ＋ 出力の遅れ ＋ 50 ms
    }
    SECTION("SPEED 50% doubles the length at the original pitch")
    {
        const auto run = runStretch(saw, fs, 60, 0.5f, 1.0f, 2.6);
        REQUIRE(voicedMedian(track(PitchMethod::yin, slice(run.out, 0.1, 1.8, fs), fs)) == Catch::Approx(220.0).epsilon(0.02));
        REQUIRE(run.stoppedAt > 1.9);
        REQUIRE(run.stoppedAt < 2.4);
    }
    SECTION("a material at another sample rate keeps its length and pitch")
    {
        const auto run = runStretch(sawtooth(220.0, 1.0, 22050.0), 22050.0, 60, 1.0f, 1.0f, 2.0);
        REQUIRE(voicedMedian(track(PitchMethod::yin, slice(run.out, 0.1, 0.8, fs), fs)) == Catch::Approx(220.0).epsilon(0.02));
        REQUIRE(run.stoppedAt > 0.95);
        REQUIRE(run.stoppedAt < 1.35);
    }
}

TEST_CASE("time stretch keeps the formant by KEEP when the pitch changes")
{
    const double fs = 44100.0;
    const auto vowel = formantVowel(1.0, fs);
    const auto kept = runStretch(vowel, fs, 72, 1.0f, 1.0f, 0.8);
    const auto moved = runStretch(vowel, fs, 72, 1.0f, 0.0f, 0.8);
    const double keptCentroid = harmonicCentroid(slice(kept.out, 0.2, 0.7, fs), 440.0, fs);
    const double movedCentroid = harmonicCentroid(slice(moved.out, 0.2, 0.7, fs), 440.0, fs);
    INFO("KEEP 100%: " << keptCentroid << " Hz, KEEP 0%: " << movedCentroid << " Hz");
    REQUIRE(keptCentroid < 1500.0);    // 元の山（1000 Hz）の近く
    REQUIRE(movedCentroid > 1700.0);   // 高さと一緒に 2000 Hz の方へ
}

#include <iostream>

namespace
{
// 実時間の速さでブロックを描き（高分解能の時刻でブロックの長さちょうどまで待つ）、ノートを押してから最初に音が出たサンプルを返す
struct LiveStretch
{
    MaterialPool pool;
    Engine engine;
    int blockSize = 512;
    double averagePeriodMs = 0.0;   // 実際に 1 ブロックにかかった時間の平均（本番の速さで回ったかの確かめ）
    explicit LiveStretch(int unison = 1, int block = 512, bool stereo = false) : blockSize(block)
    {
        const double fs = 44100.0;
        juce::AudioBuffer<float> audio = bufferOf(sawtooth(220.0, 1.0, fs), stereo ? 2 : 1);
        if (stereo)   // 右は 330 Hz
        {
            const auto right = sawtooth(330.0, 1.0, fs);
            audio.copyFrom(1, 0, right.data(), (int) right.size());
        }
        const auto id = pool.add("saw", {}, fs, std::move(audio));
        engine.prepare(fs, blockSize);
        engine.setMaxVoices(64);
        engine.setMaterial(pool.get(id));
        PlaybackSettings p;
        p.stretch = true;
        engine.setPlayback(p);
        engine.setUnison({ unison, 0.3f, 0.5f, 0.0f });
        engine.startStretchWorkers(3);
        engine.setRealtime(true);
    }
    // 返すのは最初に音が出たサンプル（出なければ -1）。left・right に出力を足していく
    int play(const juce::MidiBuffer& midi, int blocks, std::vector<float>* left = nullptr, std::vector<float>* right = nullptr)
    {
        juce::AudioBuffer<float> block(2, blockSize);
        const double periodMs = 1000.0 * blockSize / 44100.0;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        int first = -1;
        for (int b = 0; b < blocks; ++b)
        {
            engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
            for (int i = 0; i < blockSize && first < 0; ++i)
                if (std::abs(block.getSample(0, i)) > 1e-6f)
                    first = b * blockSize + i;
            if (left != nullptr)
                left->insert(left->end(), block.getReadPointer(0), block.getReadPointer(0) + blockSize);
            if (right != nullptr)
                right->insert(right->end(), block.getReadPointer(1), block.getReadPointer(1) + blockSize);
            const double until = t0 + (b + 1) * periodMs;
            while (juce::Time::getMillisecondCounterHiRes() < until)
                if (until - juce::Time::getMillisecondCounterHiRes() > 2.0)
                    juce::Thread::sleep(1);
                else
                    juce::Thread::yield();
        }
        averagePeriodMs = (juce::Time::getMillisecondCounterHiRes() - t0) / blocks;
        return first;
    }
};
} // namespace

TEST_CASE("time stretch starts on worker threads within a few blocks", "[stretch][threads]")
{
    for (const int blockSize : { 512, 128 })
        for (const auto [notes, unison] : { std::pair { 1, 1 }, std::pair { 8, 1 }, std::pair { 1, 4 } })
        {
            LiveStretch live(unison, blockSize);
            juce::MidiBuffer midi;
            for (int k = 0; k < notes; ++k)
                midi.addEvent(juce::MidiMessage::noteOn(1, 48 + k * 3, 1.0f), 0);
            const int first = live.play(midi, 6 * 512 / blockSize);
            const double ms = 1000.0 * first / 44100.0;
            INFO("block " << blockSize << ", " << notes << " notes x UNI " << unison << ": first sound at sample " << first << " (" << ms
                          << " ms), block period " << live.averagePeriodMs << " ms");
            REQUIRE(live.averagePeriodMs == Catch::Approx(1000.0 * blockSize / 44100.0).epsilon(0.1));   // 本番の速さで回った
            REQUIRE(first >= blockSize);   // 最初のブロックは計算を待って無音
            REQUIRE(ms < 25.0);
            REQUIRE(live.engine.stretchSlotsInUse() == notes * unison);
            std::cout << "stretch start latency, block " << blockSize << ", " << notes << "x" << unison << ": " << first << " samples (" << ms
                      << " ms), period " << live.averagePeriodMs << " ms\n";
        }
}

TEST_CASE("time stretch keeps the left and right of a stereo material", "[stretch][threads]")
{
    LiveStretch live(1, 512, true);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> left, right;
    live.play(midi, 40, &left, &right);
    const double fs = 44100.0;
    REQUIRE(voicedMedian(track(PitchMethod::yin, slice(left, 0.05, 0.4, fs), fs)) == Catch::Approx(220.0).epsilon(0.02));
    REQUIRE(voicedMedian(track(PitchMethod::yin, slice(right, 0.05, 0.4, fs), fs)) == Catch::Approx(330.0).epsilon(0.02));
}

TEST_CASE("stealing a voice while its stretch is being computed plays only the new note", "[stretch][threads]")
{
    LiveStretch live;
    live.engine.setMaxVoices(1);
    juce::MidiBuffer first, second;
    first.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    second.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 0);
    juce::AudioBuffer<float> block(2, 512);
    live.engine.process(block, first);    // 60 の計算を頼んだところで
    live.engine.process(block, second);   // 同じボイスを 72 に奪う
    std::vector<float> out;
    live.play({}, 40, &out);
    REQUIRE(voicedMedian(track(PitchMethod::yin, slice(out, 0.05, 0.4, 44100.0), 44100.0)) == Catch::Approx(440.0).epsilon(0.02));
    REQUIRE(live.engine.activeVoiceCount() == 1);
    REQUIRE(live.engine.stretchSlotsInUse() == 1);   // 奪われた計算の置き場は、終わったところで空いた
}

TEST_CASE("at most StretchPool::size voices time-stretch at once; the oldest is stolen", "[stretch]")
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaxVoices(64);
    engine.setMaterial(pool.get(id));
    PlaybackSettings p;
    p.stretch = true;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    for (int k = 0; k < StretchPool::size + 4; ++k)
        midi.addEvent(juce::MidiMessage::noteOn(1, 40 + k, 1.0f), 0);
    juce::AudioBuffer<float> block(2, 512);
    engine.process(block, midi);
    REQUIRE(engine.stretchSlotsInUse() == StretchPool::size);
    REQUIRE(engine.activeVoiceCount() == StretchPool::size);
}

// ---- 基本波の弱い、声に近い音での PSOLA（2026-12-12。advisor の指摘：のこぎり波はマークを探すのが一番易しい） ----
namespace
{
// 220 Hz・±30 セントのビブラートの倍音を、1000 Hz を山にした包絡で足し、弱いノイズを混ぜた音（1 倍音は 4〜5 倍音の約 1/10）
std::vector<float> vowelLike(double seconds, double fs)
{
    std::vector<float> out((size_t) (seconds * fs));
    std::mt19937 rng(7);
    std::normal_distribution<float> noiseDist(0.0f, 1.0f);
    double phase = 0.0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const double t = (double) i / fs;
        const double f = 220.0 * std::pow(2.0, 30.0 / 1200.0 * std::sin(6.283185307179586 * 5.0 * t));
        phase += f / fs;
        double v = 0.0;
        for (int k = 1; k * f < 8000.0; ++k)
            v += std::exp(-std::pow((k * f - 1000.0) / 500.0, 2.0)) * std::sin(6.283185307179586 * k * phase);
        out[i] = (float) (0.3 * v) + 0.005f * noiseDist(rng);
    }
    return out;
}

// 短い区間ごとに、近い周期（±10%）の中で一番大きい正規化自己相関の平均（ビブラートがあっても測れる）
double localPeriodicity(const std::vector<float>& x, double period)
{
    const int w = (int) (6.0 * period);
    double sum = 0.0;
    int count = 0;
    for (size_t at = 0; at + (size_t) (w + 1.2 * period) + 2 < x.size(); at += (size_t) w)
    {
        double best = -1.0;
        for (double lag = 0.9 * period; lag <= 1.1 * period; lag += 0.25)
        {
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (int i = 0; i < w; ++i)
            {
                const double pos = (double) (at + (size_t) i) + lag;
                const size_t k = (size_t) pos;
                const double y = x[k] + (x[k + 1] - x[k]) * (pos - (double) k);
                const double v = x[at + (size_t) i];
                xy += v * y;
                xx += v * v;
                yy += y * y;
            }
            best = std::max(best, xy / std::sqrt(xx * yy + 1e-30));
        }
        sum += best;
        ++count;
    }
    return sum / count;
}

template <class T, class = void>
struct HasFineMarks : std::false_type {};
template <class T>
struct HasFineMarks<T, std::void_t<decltype(std::declval<T>().pitchMarkTimes)>> : std::true_type {};

template <class A>
double markJitter(const A& a)
{
    std::vector<double> times(a.pitchMarks.begin(), a.pitchMarks.end());
    if constexpr (HasFineMarks<A>::value)
        if (a.pitchMarkTimes.size() == a.pitchMarks.size())
            times = a.pitchMarkTimes;
    std::vector<double> jitter;
    for (size_t i = 2; i < times.size(); ++i)
    {
        const double g1 = times[i] - times[i - 1], g0 = times[i - 1] - times[i - 2];
        jitter.push_back(std::abs(g1 - g0) / g1);
    }
    std::nth_element(jitter.begin(), jitter.begin() + (long) jitter.size() / 2, jitter.end());
    return jitter[jitter.size() / 2];
}
} // namespace

TEST_CASE("PSOLA on a vowel-like sound with a weak fundamental", "[psola]")
{
    const double fs = 44100.0;
    const auto x = vowelLike(1.0, fs);
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    const double jitter = markJitter(*a);
    const double inputPeriodicity = localPeriodicity(std::vector<float>(x.begin() + 4410, x.begin() + (long) (0.8 * fs)), fs / 220.0);
    std::cout << "vowel-like: marks " << a->pitchMarks.size() << ", mark jitter " << jitter * 100.0 << " %, input periodicity "
              << inputPeriodicity << "\n";
    REQUIRE(a->pitchMarks.size() > 150);
    REQUIRE(jitter < 0.005);
    for (const double semitones : { 0.0, 7.0, 12.0, -7.0, -12.0, -24.0 })
    {
        const double scale = std::pow(2.0, semitones / 12.0);
        const auto out = renderPsola(buffer, *a, scale, 1.0, 1.0, (int) (0.7 * fs), 0.1 * fs);
        const std::vector<float> body(out.begin() + 4410, out.end());
        const double r = localPeriodicity(body, fs / (220.0 * scale));
        double ein = 0.0, eout = 0.0;
        for (size_t i = 0; i < body.size(); ++i)
        {
            ein += (double) x[i + 8820] * x[i + 8820];
            eout += (double) body[i] * body[i];
        }
        const double loudness = std::sqrt(eout / ein);
        std::cout << "vowel-like PSOLA " << semitones << " st: periodicity " << r << ", RMS ratio " << loudness << "\n";
        REQUIRE(std::abs(20.0 * std::log10(loudness)) < 1.5);   // 高さで音量がそろう（補正の前は +12 半音で約 +2 dB、−12 半音で約 −3 dB）
        // 低くする側は粒の間がすき間になり、−12 半音で 0.94（2026-12-12 より前の形も同じ。Praat の TD-PSOLA も同じ作り）
        if (semitones >= -7.0)
            REQUIRE(r > 0.98);
    }
}

TEST_CASE("PSOLA at the original pitch and speed gives back a real voice", "[psola]")
{
    // 2026-12-12 夜の指摘「PSOLA は Resample から変えると ±0 なのに音がすごく変わる」。合成の音では F0 と印の間隔が一致して
    // 見逃していたので、本物の声（World の試験用の音。リポジトリには写さず、そのまま参照する）で確かめる
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    REQUIRE(a != nullptr);
    const int n = audio.getNumSamples();
    const auto out = renderPsola(audio, *a, 1.0, 1.0, 1.0, n, 0.0);
    const float* x = audio.getReadPointer(0);
    // 100 ms ごとの差（遅れは合わせない：元と同じ時刻に戻るはず）
    const int block = (int) (0.1 * fs);
    double worst = -200.0, sumErr = 0.0, sumSig = 0.0;
    for (int at = block; at + block < n; at += block)
    {
        double e = 0.0, s = 0.0;
        for (int i = at; i < at + block; ++i)
        {
            e += (double) (out[(size_t) i] - x[i]) * (out[(size_t) i] - x[i]);
            s += (double) x[i] * x[i];
        }
        sumErr += e;
        sumSig += s;
        if (s > 1e-6 * block)
            worst = std::max(worst, 10.0 * std::log10(e / s));
    }
    const double total = 10.0 * std::log10(sumErr / sumSig);
    std::cout << "PSOLA 0 st on a real voice: difference " << total << " dB, worst 100 ms " << worst << " dB\n";
    REQUIRE(total < -30.0);
    REQUIRE(worst < -20.0);
}

TEST_CASE("PSOLA switches between the source and grains without clicks when the pitch crosses the original (D-115)", "[psola]")
{
    // 高さがちょうど元のとき（FIN 0）は元の音、少しでもずれると粒の音。FIN を 0 と ±10 セントで行き来させ、
    // 切り替わる所に元の音にない高い成分（2 階差の山）が出ないかを見る
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    REQUIRE(a != nullptr);
    const int n = audio.getNumSamples();
    const float* x = audio.getReadPointer(0);
    const int segment = (int) (0.15 * fs);
    const double cents[] = { 0.0, 10.0, 0.0, -10.0 };
    Psola psola;
    psola.prepare();
    psola.reset();
    const Psola::Source source { &audio, a.get(), 1.0 };
    std::vector<float> out((size_t) n);
    std::vector<int> switches;
    for (int i = 0; i < n; ++i)
    {
        const int k = i / segment;
        if (i > 0 && i % segment == 0)
            switches.push_back(i);
        const double scale = std::pow(2.0, cents[k % 4] / 1200.0);
        float l = 0.0f, r = 0.0f;
        psola.next(source, (double) i, 1.0, scale, 1.0, x[i], x[i], l, r);
        out[(size_t) i] = l;
    }
    // 切り替えの後 10 ms で、出力の 2 階差の最大 ÷ 元の音の 2 階差の最大
    const int window = (int) (0.01 * fs);
    double worst = 0.0;
    for (const int at : switches)
    {
        if (at + window + 1 >= n)
            break;
        double dOut = 0.0, dIn = 0.0;
        for (int i = at; i < at + window; ++i)
        {
            dOut = std::max(dOut, (double) std::abs(out[(size_t) i + 1] - 2.0f * out[(size_t) i] + out[(size_t) i - 1]));
            dIn = std::max(dIn, (double) std::abs(x[i + 1] - 2.0f * x[i] + x[i - 1]));
        }
        if (dIn > 1.0e-4)
            worst = std::max(worst, dOut / dIn);
    }
    // ±10 セントの区間では粒の音を使っている（元の音と違う）
    int differs = 0, shifted = 0;
    for (int i = 0; i < n; ++i)
        if (cents[(i / segment) % 4] != 0.0)
        {
            ++shifted;
            differs += out[(size_t) i] != x[i] ? 1 : 0;
        }
    std::cout << "PSOLA FIN crossing: worst high-frequency ratio after a switch " << worst << ", grains in shifted parts "
              << (double) differs / shifted << "\n";
    REQUIRE((double) differs / shifted > 0.5);
    REQUIRE(worst > 0.0);
    REQUIRE(worst < 2.0);
    // FIN 0 の区間は（混ぜ終わったあと。時定数の約 14 倍）元の音そのもの
    for (int i = segment * 2 + (int) (0.08 * fs); i < segment * 3; ++i)
        REQUIRE(out[(size_t) i] == x[i]);
}

TEST_CASE("PSOLA windows: Praat-like vs symmetric normalised (diagnostic, 2026-12-15)", "[.][diag]")
{
    // 窓の形を変えるかを数字で決めるための比べ（助言役の手順 7）。全部の半音で良くなったときだけ変える
    const double fs = 44100.0;
    const auto render = [](const juce::AudioBuffer<float>& audio, const Analysis& a, double scale, bool normalised, int samples,
                           double startAt) {
        Psola psola;
        psola.normalisedWindows = normalised;
        psola.prepare();
        psola.reset();
        const Psola::Source source { &audio, &a, 1.0 };
        std::vector<float> out((size_t) samples);
        for (int i = 0; i < samples; ++i)
        {
            float l = 0.0f, r = 0.0f;
            psola.next(source, startAt + i, 1.0, scale, 1.0, l, r);
            out[(size_t) i] = l;
        }
        return out;
    };
    for (const int kind : { 0, 1 })
    {
        const auto x = kind == 0 ? sawtooth(220.0, 1.0, fs) : vowelLike(1.0, fs);
        const auto buffer = bufferOf(x);
        const auto a = analyse(buffer, fs, AnalysisSettings {});
        for (const double semitones : { -24.0, -12.0, -7.0, -3.0, 3.0, 7.0, 12.0 })
        {
            const double scale = std::pow(2.0, semitones / 12.0);
            for (const bool normalised : { false, true })
            {
                const auto out = render(buffer, *a, scale, normalised, (int) (0.7 * fs), 0.1 * fs);
                const std::vector<float> body(out.begin() + 4410, out.end());
                const double period = fs / (220.0 * scale);
                double ein = 0.0, eout = 0.0;
                for (size_t i = 0; i < body.size(); ++i)
                {
                    ein += (double) x[i + 8820] * x[i + 8820];
                    eout += (double) body[i] * body[i];
                }
                std::cout << (kind == 0 ? "saw  " : "vowel") << " " << semitones << " st " << (normalised ? "symmetric" : "praat    ")
                          << ": periodicity " << localPeriodicity(body, period) << ", ripple " << loudnessRipple(body, period)
                          << ", level " << 10.0 * std::log10(eout / ein) << " dB\n";
            }
        }
    }
    // 本物の声：聞き比べの WAV（%TEMP%\madizer_diag\window_*.wav）と音量
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        return;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double rate = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, rate, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag");
    dir.createDirectory();
    double ein = 0.0;
    for (int i = 0; i < audio.getNumSamples(); ++i)
        ein += (double) audio.getSample(0, i) * audio.getSample(0, i);
    for (const double semitones : { -12.0, -7.0, 7.0, 12.0 })
        for (const bool normalised : { false, true })
        {
            const auto out = render(audio, *a, std::pow(2.0, semitones / 12.0), normalised, audio.getNumSamples(), 0.0);
            double eout = 0.0;
            for (auto v : out)
                eout += (double) v * v;
            std::cout << "voice " << semitones << " st " << (normalised ? "symmetric" : "praat    ") << ": level "
                      << 10.0 * std::log10(eout / ein) << " dB\n";
            juce::AudioBuffer<float> b(1, (int) out.size());
            b.copyFrom(0, 0, out.data(), (int) out.size());
            auto f = dir.getChildFile("window_" + juce::String((int) semitones) + (normalised ? "_symmetric" : "_praat") + ".wav");
            f.deleteFile();
            juce::WavAudioFormat wav;
            if (auto stream = f.createOutputStream())
                if (auto* w = wav.createWriterFor(stream.get(), rate, 1, 24, {}, 0))
                {
                    stream.release();
                    std::unique_ptr<juce::AudioFormatWriter> writer(w);
                    writer->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
                }
        }
}

TEST_CASE("resynth tables of neighbouring frames do not cancel when crossfaded", "[resynth]")
{
    // 2026-12-12 夜の指摘「Resynth がガラガラ」：隣の刻みの θ が違うと、表を混ぜた途中で倍音が打ち消し合い 5 ms ごとに揺れた
    // （本物の声で 30 番より上の倍音が刻みの真ん中で −2〜−3 dB）
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, reader->sampleRate, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    REQUIRE(a != nullptr);
    REQUIRE(a->harmonic != nullptr);
    const auto& m = *a->harmonic;
    double mixed = 0.0, ideal = 0.0;
    for (int f = 0; f + 1 < m.frames(); ++f)
        for (int k = 9; k < juce::jmin(m.count(f), m.count(f + 1)); ++k)   // 10 番から上
        {
            const double a1 = m.amp[(size_t) (m.first[(size_t) f] + k)], a2 = m.amp[(size_t) (m.first[(size_t) f + 1] + k)];
            const double d = (double) m.rel[(size_t) (m.first[(size_t) f + 1] + k)] - m.rel[(size_t) (m.first[(size_t) f] + k)];
            mixed += 0.25 * (a1 * a1 + a2 * a2 + 2.0 * a1 * a2 * std::cos(d));
            ideal += 0.25 * (a1 + a2) * (a1 + a2);
        }
    const double loss = 10.0 * std::log10(mixed / ideal);
    std::cout << "resynth mid-frame loss of harmonics 10+: " << loss << " dB\n";
    REQUIRE(loss > -0.5);
    // 基本波の位相 Φ の刻みごとの周波数の跳ね（2 階差分）。測った位相をそのまま使っていたときは 90% 点 0.81 ラジアン（2026-12-13 の
    // 指摘「Resynth がまだガラガラ」の本当の原因）。F0 の積み上げ＋ならしたずれにして 0.20
    std::vector<double> d;
    for (int f = 1; f + 1 < m.frames(); ++f)
        if (m.f0[(size_t) f + 1] > 0.0f && m.f0[(size_t) f] > 0.0f && m.f0[(size_t) f - 1] > 0.0f)
            d.push_back(std::abs(m.phase[(size_t) f + 1] - 2.0 * m.phase[(size_t) f] + m.phase[(size_t) f - 1]));
    std::sort(d.begin(), d.end());
    const double p90 = d[d.size() * 9 / 10];
    std::cout << "resynth fundamental phase second difference: 90% " << p90 << " rad, max " << d.back() << "\n";
    REQUIRE(p90 < 0.3);
    REQUIRE(d.back() < 1.0);
}

// ---- GRAIN の PERIOD（1 周期の粒。2026-12-12 夜） ----
namespace
{
std::vector<float> renderPeriod(const juce::AudioBuffer<float>& audio, const Analysis& a, const PeriodGrain::Settings& s, double pitchScale,
                                int samples, double zoneStart = 0.0, double zoneEnd = 0.0, double startAt = 0.0, std::uint32_t seed = 7)
{
    PeriodGrain g;
    g.prepare();
    PeriodGrain::Source source { &audio, &a, a.sampleRate, zoneStart, zoneEnd };
    REQUIRE(g.start(source, startAt, seed));
    std::vector<float> out((size_t) samples);
    for (auto& v : out)
    {
        float l = 0.0f, r = 0.0f;
        g.next(source, s, pitchScale, 1.0, l, r);
        v = l;
    }
    return out;
}

double rmsOf(const std::vector<float>& x, size_t from, size_t to)
{
    double p = 0.0;
    to = std::min(to, x.size());
    for (size_t i = from; i < to; ++i)
        p += (double) x[i] * x[i];
    return std::sqrt(p / (double) juce::jmax((size_t) 1, to - from));
}
} // namespace

TEST_CASE("PERIOD grain plays the zone at the key pitch and holds as long as the note", "[grain][period]")
{
    const double fs = 44100.0;
    // 前半 220 Hz、後半 330 Hz の声に近い音。ゾーンで選んだ側の高さが元の高さ（±0）になる
    auto x = vowelLike(1.0, fs);
    const auto high = sawtooth(330.0, 1.0, fs);
    x.insert(x.end(), high.begin(), high.end());
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    PeriodGrain::Settings s;
    s.breath = 1.0f;
    const auto low = renderPeriod(buffer, *a, s, 1.0, (int) (2.0 * fs), 0.1 * fs, 0.9 * fs);   // 元の素材より長く（2 秒）
    REQUIRE(voicedMedian(track(PitchMethod::yin, low, fs)) == Catch::Approx(220.0).epsilon(0.02));
    const auto upper = renderPeriod(buffer, *a, s, 1.0, (int) fs, 1.1 * fs, 1.9 * fs);
    REQUIRE(voicedMedian(track(PitchMethod::yin, upper, fs)) == Catch::Approx(330.0).epsilon(0.02));
    const auto fifth = renderPeriod(buffer, *a, s, 1.5, (int) fs, 0.1 * fs, 0.9 * fs);
    REQUIRE(voicedMedian(track(PitchMethod::yin, fifth, fs)) == Catch::Approx(330.0).epsilon(0.02));
    // 途切れない：50 ms ごとの大きさが、全体の半分を下回らない
    const double whole = rmsOf(low, 0, low.size());
    for (size_t at = 0; at + 2205 <= low.size(); at += 2205)
        REQUIRE(rmsOf(low, at, at + 2205) > 0.5 * whole);
}

TEST_CASE("PERIOD grain on a real voice: lower keys lower the pitch with the formant kept, BREATH is continuous", "[grain][period]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    REQUIRE(a != nullptr);
    PeriodGrain probe;
    probe.prepare();
    PeriodGrain::Source src { &audio, a.get(), fs, 0.0, 0.0 };
    REQUIRE(probe.start(src, 0.0, 1));
    const double base = probe.zoneHz();
    // 高さ：KEEP 100%（formant 1）のまま、上げても下げてもキーの高さになる（下げると 1 周期に元の 2 周期を読んでいた疑い）
    for (const double semis : { 0.0, -7.0, -12.0, 7.0 })
    {
        PeriodGrain::Settings s;
        s.random = 0.2f;
        const double scale = std::pow(2.0, semis / 12.0);
        const auto y = renderPeriod(audio, *a, s, scale, (int) fs);
        const double hz = voicedMedian(track(PitchMethod::yin, y, fs));
        // 元の周期のずれでの自己相関：下げたとき、元の間隔でパルスが並んでいれば高い（YIN は出力の周期を拾うので見分けられない）
        const auto correlationAt = [&](double lag) {
            const int k = (int) std::lround(lag);
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (size_t i = 2000; i + (size_t) k < y.size(); ++i)
            {
                xy += (double) y[i] * y[i + (size_t) k];
                xx += (double) y[i] * y[i];
                yy += (double) y[i + (size_t) k] * y[i + (size_t) k];
            }
            return xy / std::sqrt(xx * yy + 1e-30);
        };
        const double atOriginal = correlationAt(fs / base);
        std::cout << "PERIOD real voice " << semis << " st: " << hz << " Hz (zone " << base << " Hz), correlation at the original period "
                  << atOriginal << "\n";
        REQUIRE(hz == Catch::Approx(base * scale).epsilon(0.03));
        if (semis <= -7.0)
            REQUIRE(atOriginal < 0.1);   // 窓で切る前は −7 半音で 0.25、−12 半音で 0.20（元の間隔のパルスが残っていた）
    }
    // BREATH：99% と 100% でほぼ同じ大きさ（100% だけ息が二重になっていた）。0% では小さくなる
    const auto level = [&](float breath) {
        PeriodGrain::Settings s;
        s.breath = breath;
        const auto y = renderPeriod(audio, *a, s, 1.0, (int) fs);
        return 20.0 * std::log10(rmsOf(y, 2000, y.size()));
    };
    const double b0 = level(0.0f), b99 = level(0.99f), b100 = level(1.0f);
    std::cout << "PERIOD BREATH 0/99/100 %: " << b0 << " / " << b99 << " / " << b100 << " dB\n";
    REQUIRE(std::abs(b100 - b99) < 0.3);
    REQUIRE(b0 < b100);
}

TEST_CASE("PERIOD grain: SEAM joins periods without jumps, MELT smooths the change between grains", "[grain][period]")
{
    const double fs = 44100.0;
    const auto x = vowelLike(1.0, fs);
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    double sourceStep = 0.0;
    for (size_t i = 1; i < x.size(); ++i)
        sourceStep = std::max(sourceStep, (double) std::abs(x[i] - x[i - 1]));
    const auto maxStep = [](const std::vector<float>& y) {
        double m = 0.0;
        for (size_t i = 1; i < y.size(); ++i)
            m = std::max(m, (double) std::abs(y[i] - y[i - 1]));
        return m;
    };
    PeriodGrain::Settings s;
    s.random = 1.0f;   // 周期ごとに違う粒（いちばん継ぎ目が出やすい）
    std::vector<double> steps;
    for (const bool seam : { true, false })
        for (const double semis : { -5.0, 0.0, 5.0 })
        {
            s.seam = seam;
            const auto y = renderPeriod(buffer, *a, s, std::pow(2.0, semis / 12.0), (int) fs);
            // 高さを変えると波形の傾きも倍率で変わるので、元の段差に倍率をかけたものと比べる
            const double allowed = 1.5 * sourceStep * std::max(1.0, std::pow(2.0, semis / 12.0));
            std::cout << "PERIOD SEAM " << seam << ", " << semis << " st: max step " << maxStep(y) << " (allowed " << allowed << ")\n";            steps.push_back(maxStep(y) / allowed);
        }
    for (const double r : steps)
        REQUIRE(r < 1.0);
    // MELT：周期ごとの波形の変わり方（隣の周期との差の大きさ）が小さくなる
    const auto change = [&](float meltMs) {
        PeriodGrain::Settings m;
        m.random = 1.0f;
        m.meltMs = meltMs;
        const auto y = renderPeriod(buffer, *a, m, 1.0, (int) fs);
        const int period = (int) std::lround(fs / 220.0);
        double d = 0.0, e = 0.0;
        for (size_t i = 4410; i + (size_t) period < y.size(); ++i)
        {
            d += std::pow((double) y[i + (size_t) period] - y[i], 2.0);
            e += (double) y[i] * y[i];
        }
        return 10.0 * std::log10(d / e);
    };
    const double plain = change(0.0), melted = change(200.0);
    std::cout << "PERIOD MELT 0 ms: change " << plain << " dB, 200 ms: " << melted << " dB\n";
    REQUIRE(melted < plain - 6.0);
}

TEST_CASE("PERIOD grain keeps its level with LAYERS and MELT", "[grain][period]")
{
    const double fs = 44100.0;
    const auto x = vowelLike(1.0, fs);
    const auto buffer = bufferOf(x);
    const auto a = analyse(buffer, fs, AnalysisSettings {});
    const auto level = [&](int layers, float meltMs) {
        PeriodGrain::Settings s;
        s.random = 1.0f;
        s.layers = layers;
        s.meltMs = meltMs;
        const auto y = renderPeriod(buffer, *a, s, 1.0, (int) fs);
        return 20.0 * std::log10(rmsOf(y, 4410, y.size()) / rmsOf(x, 4410, 40000));
    };
    for (const auto [layers, melt] : { std::pair { 1, 0.0f }, std::pair { 4, 0.0f }, std::pair { 1, 300.0f }, std::pair { 4, 300.0f } })
    {
        const double db = level(layers, melt);
        std::cout << "PERIOD LAYERS " << layers << ", MELT " << melt << " ms: level " << db << " dB\n";
        REQUIRE(std::abs(db) < 3.0);
    }
}

TEST_CASE("GRAIN works with PSOLA and Resynth: the lead-in uses the method, the zone plays at the key (2026-12-13)", "[grain][period]")
{
    // 前半 220 Hz、後半 330 Hz。ゾーンを後半に置き、G3（+7 半音）で鳴らす
    const double fs = 44100.0;
    auto x = sawtooth(220.0, 0.5, fs);
    const auto high = sawtooth(330.0, 0.5, fs);
    x.insert(x.end(), high.begin(), high.end());
    MaterialPool pool;
    const auto id = pool.add("two", {}, fs, bufferOf(x));
    AnalysisSettings settings;
    auto a = analyse(pool.get(id)->audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &pool.get(id)->audio);   // 倍音のモデル（Resynth）も作る
    REQUIRE(a != nullptr);
    REQUIRE(a->harmonic != nullptr);
    const double fifth = std::pow(2.0, 7.0 / 12.0);
    for (const auto method : { PlaybackMethod::psola, PlaybackMethod::resynth })
    {
        INFO((method == PlaybackMethod::psola ? "PSOLA" : "Resynth"));
        Engine engine;
        engine.prepare(fs, 512);
        engine.setMaterial(pool.get(id));
        engine.setAnalysis(a);
        PlaybackSettings p;
        p.method = method;
        p.grain.on = true;   // PERIOD（初期値）
        engine.setPlayback(p);
        auto map = std::make_shared<RegionMap>();
        map->regions.push_back({});
        map->grainZoneStart = 0.55 * fs;
        map->grainZoneEnd = 0.95 * fs;
        engine.setRegionMap(map);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 67, 1.0f), 0);
        std::vector<float> out, heads;
        juce::AudioBuffer<float> block(2, 512);
        for (int b = 0; b < (int) (2.0 * fs / 512); ++b)
        {
            engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
            out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
            heads.push_back(engine.playhead(0));
        }
        REQUIRE(engine.activeVoiceCount() == 1);
        // ゾーンまでは方式で鳴らす：高さはキー、長さは SPEED 100%（リサンプル再生なら 1.5 倍の速さで進み、0.4 秒で 0.6 に着く）
        const size_t at04 = (size_t) (0.4 * fs / 512);
        std::cout << "GRAIN PERIOD lead-in playhead at 0.4 s: " << heads[at04] << "\n";
        REQUIRE(heads[at04] == Catch::Approx(0.4).margin(0.03));
        const std::vector<float> head(out.begin() + 4000, out.begin() + (long) (0.4 * fs));
        REQUIRE(voicedMedian(track(PitchMethod::yin, head, fs)) == Catch::Approx(220.0 * fifth).epsilon(0.03));
        // ゾーンの粒：ゾーンの高さ（330 Hz）× キー
        const std::vector<float> tail(out.end() - (long) (0.5 * fs), out.end());
        REQUIRE(voicedMedian(track(PitchMethod::yin, tail, fs)) == Catch::Approx(330.0 * fifth).epsilon(0.03));
        // 粒の大きさは、ゾーンまでの方式の音と同じくらい（±4 dB。のこぎり波はフォルマントを保って上げると倍音が減って小さくなるので、
        // 元の音ではなく同じ高さの方式の音と比べる）
        const double level = 20.0 * std::log10(rmsOf(tail, 0, tail.size()) / rmsOf(head, 0, head.size()));
        std::cout << "GRAIN PERIOD zone level vs lead-in: " << level << " dB\n";
        REQUIRE(std::abs(level) < 4.0);
    }
}

TEST_CASE("GRAIN PERIOD on a real voice: the level does not jump where the lead-in hands over to the zone", "[grain][period]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    REQUIRE(reader != nullptr);
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    MaterialPool pool;
    const auto id = pool.add("voice", {}, fs, audio);
    AnalysisSettings settings;
    auto a = analyse(pool.get(id)->audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &pool.get(id)->audio);
    REQUIRE(a != nullptr);
    PeriodGrain probe;
    probe.prepare();
    PeriodGrain::Source src { &pool.get(id)->audio, a.get(), fs, 0.0, 0.0 };
    REQUIRE(probe.start(src, 0.0, 1));
    // 自動のゾーンは有声の始まりからなので、その前は無音に近い。ゾーンを母音の途中（自動のゾーンの頭から 0.3 秒）からにする
    const double zoneFrom = probe.zoneFirstMark() + 0.3 * fs, zoneTo = probe.zoneLastMark();
    PeriodGrain::Source zoned { &pool.get(id)->audio, a.get(), fs, zoneFrom, zoneTo };
    REQUIRE(probe.start(zoned, 0.0, 1));
    const double first = probe.zoneFirstMark();   // ここで粒に切り替わる
    // 元の音そのものの、同じ所の大きさの変わり方（比べる基準）
    {
        const std::vector<float> x(audio.getReadPointer(0), audio.getReadPointer(0) + audio.getNumSamples());
        const auto at = [&](double sec) { return (size_t) std::lround(first + sec * fs); };
        std::cout << "PERIOD hand-over, source itself: " << 20.0 * std::log10(rmsOf(x, at(0.015), at(0.055)) / rmsOf(x, at(-0.045), at(-0.005)))
                  << " dB\n";
    }
    double worst = 0.0;
    for (const auto method : { PlaybackMethod::resample, PlaybackMethod::psola, PlaybackMethod::resynth })
        for (const double semis : { 0.0, 7.0, -7.0 })
        {
            Engine engine;
            engine.prepare(fs, 512);
            engine.setMaterial(pool.get(id));
            engine.setAnalysis(a);
            PlaybackSettings p;
            p.method = method;
            p.grain.on = true;
            p.grain.periodSettings.random = 0.0f;   // 最初の粒だけ（切り替えの段差だけを見る）
            engine.setPlayback(p);
            auto map = std::make_shared<RegionMap>();
            map->regions.push_back({});
            map->grainZoneStart = zoneFrom;
            map->grainZoneEnd = zoneTo;
            engine.setRegionMap(map);
            juce::MidiBuffer midi;
            midi.addEvent(juce::MidiMessage::noteOn(1, 60 + (int) semis, 1.0f), 0);
            const double ratio = std::pow(2.0, semis / 12.0);
            // 切り替わる時刻：Resample は高さの倍率で進み、PSOLA・Resynth は SPEED 100%
            const double switchAt = method == PlaybackMethod::resample ? first / ratio : first;
            std::vector<float> out;
            juce::AudioBuffer<float> block(2, 512);
            for (int b = 0; b < (int) ((switchAt + 0.3 * fs) / 512); ++b)
            {
                engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
                out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
            }
            const auto at = [&](double sec) { return (size_t) std::lround(switchAt + sec * fs); };
            const double before = rmsOf(out, at(-0.045), at(-0.005)), after = rmsOf(out, at(0.015), at(0.055));
            const double step = 20.0 * std::log10(after / before);
            std::cout << "PERIOD hand-over, " << (method == PlaybackMethod::resample ? "Resample" : method == PlaybackMethod::psola ? "PSOLA" : "Resynth")
                      << " " << semis << " st: " << step << " dB\n";
            worst = std::max(worst, std::abs(step));
        }
    std::cout << "PERIOD hand-over worst step: " << worst << " dB\n";
    // 2026-12-13 の値（元の音そのものは −1.8 dB）：Resample 0/+7/−7 半音 −4.0/−1.3/−5.0、PSOLA −4.0/+1.4/−4.0、Resynth −2.5/+1.4/−1.4 dB。
    // 0 半音で元の音より約 2 dB 下がるのは Resample の PERIOD から（前からある粒の音量の問題）。悪くならないことだけを見る
    REQUIRE(worst < 6.0);
}

TEST_CASE("Resynth PERIOD grains are built from harmonics: HARM 1 leaves a sine, the formant moves with KEEP", "[grain][period]")
{
    const double fs = 44100.0;
    const auto x = vowelLike(1.0, fs);
    const auto buffer = bufferOf(x);
    AnalysisSettings settings;
    auto a = analyse(buffer, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &buffer);
    REQUIRE(a->harmonic != nullptr);
    const auto render = [&](int harmonics, double scale, double formant) {
        PeriodGrain g;
        g.prepare();
        PeriodGrain::Source source { &buffer, a.get(), fs, 0.1 * fs, 0.9 * fs };
        source.harmonic = true;
        source.harmonics = harmonics;
        REQUIRE(g.start(source, 0.0, 3));
        PeriodGrain::Settings s;
        s.breath = 0.0f;   // 倍音だけ
        std::vector<float> out((size_t) fs);
        for (auto& v : out)
        {
            float l = 0.0f, r = 0.0f;
            g.next(source, s, scale, formant, l, r);
            v = l;
        }
        return out;
    };
    const auto full = render(512, 1.0, 1.0);
    REQUIRE(voicedMedian(track(PitchMethod::yin, full, fs)) == Catch::Approx(220.0).epsilon(0.02));
    const auto up = render(512, 1.5, 1.0);
    // 粒どうしが同じ形でつながる（1 周期ずらした自己相関。倍音の位相を印にそろえる前は、高さを変えると 0.66 だった）
    {
        const int k = (int) std::lround(fs / 330.0);
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (size_t i = 2000; i + (size_t) k < up.size(); ++i)
        {
            xy += (double) up[i] * up[i + (size_t) k];
            xx += (double) up[i] * up[i];
            yy += (double) up[i + (size_t) k] * up[i + (size_t) k];
        }
        const double c = xy / std::sqrt(xx * yy + 1e-30);
        std::cout << "Resynth PERIOD +7 st: correlation one period apart " << c << "\n";
        REQUIRE(c > 0.9);
    }
    REQUIRE(voicedMedian(track(PitchMethod::yin, up, fs)) == Catch::Approx(330.0).epsilon(0.02));
    // HARM 1：基本波だけ。1 周期の中の 2 階差分（とがり）が、全部の倍音よりずっと小さい
    const auto sharpness = [](const std::vector<float>& y) {
        double s = 0.0, e = 0.0;
        for (size_t i = 2000; i + 1 < y.size(); ++i)
        {
            s += std::pow((double) y[i + 1] - 2.0 * y[i] + y[i - 1], 2.0);
            e += (double) y[i] * y[i];
        }
        return s / e;
    };
    const auto one = render(1, 1.0, 1.0);
    std::cout << "Resynth PERIOD sharpness HARM 1 / 512: " << sharpness(one) << " / " << sharpness(full) << "\n";
    REQUIRE(sharpness(one) < 0.1 * sharpness(full));
    // フォルマント：高さと一緒に動かす（formant = 高さの倍率）と、保つ（1）より明るい（とがりが大きい）
    const auto moved = render(512, 1.5, 1.5);
    REQUIRE(sharpness(moved) > sharpness(up));
}

TEST_CASE("CLOUD grains with PSOLA and Resynth come from the method's sound at the key pitch, the length follows SPEED", "[grain]")
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    AnalysisSettings settings;
    auto a = analyse(pool.get(id)->audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &pool.get(id)->audio);
    for (const auto method : { PlaybackMethod::psola, PlaybackMethod::resynth })
    {
        INFO((method == PlaybackMethod::psola ? "PSOLA" : "Resynth"));
        Engine engine;
        engine.prepare(fs, 512);
        engine.setMaterial(pool.get(id));
        engine.setAnalysis(a);
        PlaybackSettings p;
        p.method = method;
        p.grain.on = true;
        p.grain.period = false;   // CLOUD
        p.grain.sizeMs = 60.0f;
        p.grain.density = 40.0f;
        p.grain.sprayMs = 30.0f;
        engine.setPlayback(p);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 72, 1.0f), 0);
        std::vector<float> out;
        double stoppedAt = -1.0;
        juce::AudioBuffer<float> block(2, 512);
        for (int b = 0; b < (int) (2.0 * fs / 512); ++b)
        {
            engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
            out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
            if (engine.activeVoiceCount() == 0)
            {
                stoppedAt = (double) (b + 1) * 512.0 / fs;
                break;
            }
        }
        REQUIRE(voicedMedian(track(PitchMethod::yin, slice(out, 0.15, 0.8, fs), fs)) == Catch::Approx(440.0).epsilon(0.03));
        std::cout << "CLOUD stops at " << stoppedAt << " s, level " << 20.0 * std::log10(rmsOf(out, 6000, 30000)) << " dBFS\n";
        REQUIRE(stoppedAt > 0.95);   // SPEED 100% で 1 秒の素材（リサンプル再生なら 0.5 秒）
        REQUIRE(stoppedAt < 1.3);
        REQUIRE(rmsOf(out, 6000, 30000) > 0.05);
    }
}

// ---- グラニュラー（2026-12-12、設計書 2026-12-12-granular-design.md） ----
namespace
{
struct GrainRun
{
    std::vector<float> left, right;
    double stoppedAt = -1.0;
    int maxGrains = 0;
};

GrainRun runGrain(const GrainSettings& g, int note, float speed, double seconds, int unison = 1)
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaxVoices(64);
    engine.setMaterial(pool.get(id));
    PlaybackSettings p;
    p.speed = speed;
    p.grain = g;
    p.grain.on = true;
    engine.setPlayback(p);
    engine.setUnison({ unison, 0.0f, 0.0f, 0.0f });
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
    GrainRun run;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (seconds * fs / 512); ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        run.left.insert(run.left.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        run.right.insert(run.right.end(), block.getReadPointer(1), block.getReadPointer(1) + 512);
        run.maxGrains = std::max(run.maxGrains, engine.activeGrainCount());
        if (engine.activeVoiceCount() == 0)
        {
            run.stoppedAt = (double) (b + 1) * 512.0 / fs;
            break;
        }
    }
    return run;
}
} // namespace

TEST_CASE("grains play at the key's pitch and the length follows SPEED", "[grain]")
{
    GrainSettings g;
    g.sizeMs = 60.0f;
    g.density = 40.0f;
    const auto up = runGrain(g, 72, 1.0f, 2.0);
    REQUIRE(voicedMedian(track(PitchMethod::yin, slice(up.left, 0.1, 0.8, 44100.0), 44100.0)) == Catch::Approx(440.0).epsilon(0.02));
    REQUIRE(up.stoppedAt > 0.95);   // 1 秒の素材（リサンプル再生なら 0.5 秒）
    REQUIRE(up.stoppedAt < 1.2);
    const auto slow = runGrain(g, 60, 0.5f, 3.0);
    REQUIRE(voicedMedian(track(PitchMethod::yin, slice(slow.left, 0.1, 1.5, 44100.0), 44100.0)) == Catch::Approx(220.0).epsilon(0.02));
    REQUIRE(slow.stoppedAt > 1.9);
    REQUIRE(slow.stoppedAt < 2.2);
}

TEST_CASE("grain loudness stays about the same when DENSITY and SIZE change", "[grain]")
{
    std::vector<double> levels;
    for (const auto [size, density] : { std::pair { 80.0f, 10.0f }, std::pair { 80.0f, 50.0f }, std::pair { 30.0f, 100.0f },
                                        std::pair { 200.0f, 30.0f } })
    {
        GrainSettings g;
        g.sizeMs = size;
        g.density = density;
        g.sprayMs = 20.0f;
        const auto run = runGrain(g, 60, 1.0f, 1.0);
        const double db = 20.0 * std::log10(rmsOf(run.left, 4410, 35000));
        std::cout << "grain size " << size << " ms, density " << density << ": " << db << " dB\n";
        levels.push_back(db);
    }
    const auto [lo, hi] = std::minmax_element(levels.begin(), levels.end());
    REQUIRE(*hi - *lo < 4.0);
}

TEST_CASE("grains respect the cap and PAN spreads them", "[grain]")
{
    GrainSettings g;
    g.sizeMs = 500.0f;
    g.density = 200.0f;   // 重なり 100：上限で止まる
    g.pan = 1.0f;
    const auto run = runGrain(g, 60, 1.0f, 0.5);
    REQUIRE(run.maxGrains == SamplerVoice::maxGrains);
    double diff = 0.0;
    for (size_t i = 0; i < run.left.size(); ++i)
        diff += std::abs(run.left[i] - run.right[i]);
    REQUIRE(diff > 1.0);   // 左右がそろわない
    const auto unison = runGrain(g, 60, 1.0f, 0.5, 4);
    REQUIRE(unison.maxGrains <= SamplerVoice::maxGrains);   // ユニゾンでもノート 1 つで上限まで
}

TEST_CASE("turning GRAIN on keeps about the same loudness as plain Resample", "[grain]")
{
    GrainSettings g;   // 初期値（80 ms・25 粒/秒・SPRAY 10 ms）
    g.sprayMs = 10.0f;
    const auto grains = runGrain(g, 60, 1.0f, 1.0);
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaterial(pool.get(id));
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    std::vector<float> plain;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < 80; ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        plain.insert(plain.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
    }
    const double diff = 20.0 * std::log10(rmsOf(grains.left, 4410, 35000) / rmsOf(plain, 4410, 35000));
    std::cout << "GRAIN on vs off: " << diff << " dB\n";
    REQUIRE(std::abs(diff) < 2.0);
    // SPRAY 0 で C3（高さを変えない）：粒の読む位置が再生位置とそろい、粒どうしが同じ位相で重なるので大きくなる（記録だけ）
    for (const auto [size, density] : { std::pair { 80.0f, 25.0f }, std::pair { 200.0f, 50.0f } })
    {
        GrainSettings aligned;
        aligned.sprayMs = 0.0f;
        aligned.sizeMs = size;
        aligned.density = density;
        const auto run = runGrain(aligned, 60, 1.0f, 1.0);
        std::cout << "GRAIN SPRAY 0, " << size << " ms x " << density << " /s vs off: "
                  << 20.0 * std::log10(rmsOf(run.left, 4410, 35000) / rmsOf(plain, 4410, 35000)) << " dB\n";
    }
}

TEST_CASE("all voices together play at most Engine::maxGrainsTotal grains", "[grain]")
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 1.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaxVoices(64);
    engine.setMaterial(pool.get(id));
    PlaybackSettings p;
    p.grain.on = true;
    p.grain.sizeMs = 500.0f;
    p.grain.density = 200.0f;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    for (int k = 0; k < 16; ++k)
        midi.addEvent(juce::MidiMessage::noteOn(1, 40 + k, 1.0f), 0);
    juce::AudioBuffer<float> block(2, 512);
    int most = 0;
    for (int b = 0; b < 40; ++b)
    {
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
        most = std::max(most, engine.activeGrainCount());
    }
    REQUIRE(most <= Engine::maxGrainsTotal);
    REQUIRE(most >= Engine::maxGrainsTotal - 16);
}

TEST_CASE("the overall grain cap is shared fairly between notes over time", "[grain]")
{
    const double fs = 44100.0;
    MaterialPool pool;
    const auto id = pool.add("saw", {}, fs, bufferOf(sawtooth(220.0, 4.0, fs)));
    Engine engine;
    engine.prepare(fs, 512);
    engine.setMaxVoices(64);
    engine.setMaterial(pool.get(id));
    PlaybackSettings p;
    p.grain.on = true;
    p.grain.sizeMs = 500.0f;
    p.grain.density = 200.0f;
    engine.setPlayback(p);
    juce::MidiBuffer midi;
    for (int k = 0; k < 16; ++k)
        midi.addEvent(juce::MidiMessage::noteOn(1, 40 + k, 1.0f), 0);
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; b < (int) (3.0 * fs / 512); ++b)   // 粒の長さ（0.5 秒）の 6 倍
        engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
    INFO("fewest grains in a voice: " << engine.fewestGrainsPerGrainVoice() << ", total " << engine.activeGrainCount());
    REQUIRE(engine.activeVoiceCount() == 16);
    REQUIRE(engine.fewestGrainsPerGrainVoice() >= Engine::maxGrainsTotal / 16 - 4);   // どのノートも約 16 粒（無音のノートがない）
}

// ---- 鳴らし始めの位置と頭の音（2026-12-13 の指摘「鳴るたびに再生位置よりちょっとズレた場所から再生されたりしているように聞こえる。
//      アタックも不安定」）。調べる道具：本物の声を同じ START から何度も鳴らし、押す時刻をブロックの中でずらして、
//      出た音と元の音のずれ（相互相関が最大になる遅れ）と、頭 10 ms の大きさを比べる ----
namespace
{
struct OnsetMeasure
{
    double lagMs = 0.0, correlation = 0.0, headDb = 0.0;
};

std::vector<OnsetMeasure> measureOnsets(const juce::AudioBuffer<float>& audio, double fs, AnalysisPtr analysis, const PlaybackSettings& p,
                                        double playStartSec, int hits, double hostRate, int note)
{
    MaterialPool pool;
    const auto id = pool.add("voice", {}, fs, audio);
    Engine engine;
    engine.prepare(hostRate, 512);
    engine.setMaterial(pool.get(id));
    engine.setAnalysis(analysis);
    engine.setPlayback(p);
    auto map = std::make_shared<RegionMap>();
    RegionSpec r;
    r.start = 0;
    r.end = audio.getNumSamples();
    r.playStart = (juce::int64) (playStartSec * fs);
    map->regions.push_back(r);
    engine.setRegionMap(map);
    const int hitSamples = (int) (0.6 * hostRate);
    std::vector<float> out;
    std::vector<int> starts;
    juce::AudioBuffer<float> block(2, 512);
    const int offsets[] = { 0, 137, 300, 511, 64, 450, 222, 391 };
    int next = 1024 + offsets[0];
    int hit = 0;
    for (int b = 0; hit < hits || (int) out.size() < next + hitSamples; ++b)
    {
        juce::MidiBuffer midi;
        const int blockStart = b * 512;
        if (hit < hits && next >= blockStart && next < blockStart + 512)
        {
            midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), next - blockStart);
            starts.push_back(next);
            ++hit;
            next += hitSamples + offsets[hit % 8];
        }
        const int off = starts.empty() ? -1 : starts.back() + (int) (0.35 * hostRate);
        if (off >= blockStart && off < blockStart + 512)
            midi.addEvent(juce::MidiMessage::noteOff(1, note), off - blockStart);
        engine.process(block, midi);
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        if (b > 4000)
            break;
    }
    // 比べる相手：1 回目に鳴った音（鳴るたびの違いを見る）。ホストのサンプルレートが素材と同じで高さを変えないときは、元の音とも比べる
    std::vector<float> reference((size_t) (0.06 * hostRate));
    for (size_t i = 0; i < reference.size(); ++i)
        reference[i] = out[(size_t) starts[0] + i];
    const int window = (int) (0.04 * hostRate), maxLag = (int) (0.015 * hostRate);
    std::vector<OnsetMeasure> result;
    for (const int s : starts)
    {
        OnsetMeasure m;
        double best = -2.0;
        for (int lag = -maxLag; lag <= maxLag; ++lag)
        {
            // 今の音の s + i と、1 回目の音の i + lag（lag > 0：1 回目より後ろの所が鳴っている）
            double xy = 0.0, xx = 0.0, yy = 0.0;
            for (int i = 0; i < window; ++i)
            {
                const int j = i + lag;
                if (j < 0 || j >= (int) reference.size() || s + i >= (int) out.size())
                    continue;
                xy += (double) out[(size_t) (s + i)] * reference[(size_t) j];
                xx += (double) out[(size_t) (s + i)] * out[(size_t) (s + i)];
                yy += (double) reference[(size_t) j] * reference[(size_t) j];
            }
            const double c = xy / std::sqrt(xx * yy + 1e-30);
            if (c > best)
            {
                best = c;
                m.lagMs = 1000.0 * lag / hostRate;
            }
        }
        m.correlation = best;
        double ho = 0.0, hs = 0.0;
        for (int i = 0; i < (int) (0.01 * hostRate); ++i)
        {
            ho += (double) out[(size_t) (s + i)] * out[(size_t) (s + i)];
            hs += (double) reference[(size_t) i] * reference[(size_t) i];
        }
        m.headDb = 10.0 * std::log10((ho + 1e-20) / (hs + 1e-20));
        result.push_back(m);
    }
    (void) playStartSec;
    return result;
}
} // namespace

namespace
{
// 1 回だけ鳴らした音（新しいエンジン）。startOffset はブロックの中の押す位置
std::vector<float> renderOnce(MaterialPtr material, AnalysisPtr analysis, const PlaybackSettings& p, juce::int64 playStart, double hostRate,
                              int note, int startOffset, int samples, bool realtime = false)
{
    Engine engine;
    engine.prepare(hostRate, 512);
    engine.setRealtime(realtime);
    engine.setMaterial(material);
    engine.setAnalysis(analysis);
    engine.setPlayback(p);
    auto map = std::make_shared<RegionMap>();
    RegionSpec r;
    r.start = 0;
    r.end = material->audio.getNumSamples();
    r.playStart = playStart;
    map->regions.push_back(r);
    engine.setRegionMap(map);
    std::vector<float> out;
    juce::AudioBuffer<float> block(2, 512);
    for (int b = 0; (int) out.size() < startOffset + samples; ++b)
    {
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), startOffset);
        engine.process(block, midi);
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
        if (realtime)
            juce::Thread::sleep(12);   // 実時間に近く（裏のスレッドが計算する時間）
    }
    return std::vector<float>(out.begin() + startOffset, out.begin() + startOffset + samples);
}

// a と b の、b を lag ずらしたときの相関が最大になる lag（ms）と相関
std::pair<double, double> bestLag(const std::vector<float>& a, const std::vector<float>& b, double rate, double windowSec, double maxLagSec)
{
    const int window = (int) (windowSec * rate), maxLag = (int) (maxLagSec * rate);
    double best = -2.0, at = 0.0;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (int i = 0; i < window; ++i)
        {
            const int j = i + lag;
            if (j < 0 || j >= (int) b.size() || i >= (int) a.size())
                continue;
            xy += (double) a[(size_t) i] * b[(size_t) j];
            xx += (double) a[(size_t) i] * a[(size_t) i];
            yy += (double) b[(size_t) j] * b[(size_t) j];
        }
        const double c = xy / std::sqrt(xx * yy + 1e-30);
        if (c > best)
            best = c, at = 1000.0 * lag / rate;
    }
    return { at, best };
}
} // namespace

// 2026-12-13 の指摘「再生位置がズレる。STRETCH が有効の時に発生」：カーソルは素材を読む位置を出していたが、STRETCH は鳴らし始めに
// 遅れのぶん（Signalsmith の入力と出力の遅れ。100 ms ほど）を先に読むので、カーソルが聞こえている所より先に進んでいた
TEST_CASE("the playhead follows what is heard with STRETCH", "[onset]")
{
    const double fs = 44100.0, host = 48000.0;
    juce::AudioBuffer<float> audio(1, (int) (2.0 * fs));
    for (int i = 0; i < audio.getNumSamples(); ++i)
        audio.setSample(0, i, 0.3f * (float) std::sin(juce::MathConstants<double>::twoPi * 220.0 * i / fs));
    MaterialPool pool;
    const auto material = pool.get(pool.add("tone", {}, fs, audio));
    for (const float speed : { 1.0f, 0.5f })
        for (const bool stretch : { false, true })
        {
            PlaybackSettings p;
            p.stretch = stretch;
            p.speed = speed;
            Engine engine;
            engine.prepare(host, 512);
            engine.setMaterial(material);
            engine.setPlayback(p);
            auto map = std::make_shared<RegionMap>();
            RegionSpec r;
            r.end = audio.getNumSamples();
            r.playStart = (juce::int64) (0.2 * fs);
            map->regions.push_back(r);
            engine.setRegionMap(map);
            juce::AudioBuffer<float> block(2, 512);
            int rendered = 0;
            for (int b = 0; b < 30; ++b)   // 30 × 512 = 0.32 秒
            {
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
                engine.process(block, midi);
                rendered += 512;
            }
            const double heardSec = 0.2 + (stretch ? speed : 1.0f) * rendered / host;   // 鳴った所（素材の秒。Resample に SPEED は効かない）
            const double cursorSec = engine.playhead(0) * audio.getNumSamples() / fs;
            INFO("speed " << speed << (stretch ? " STRETCH" : " Resample") << ": cursor " << cursorSec << " s, heard " << heardSec << " s");
            REQUIRE(std::abs(cursorSec - heardSec) < 0.015);
        }
}

// 調べ用：100 ms ごとの短い音の粒（1 kHz、4 ms）を STRETCH で鳴らし、出力の中の粒の時刻を測る
TEST_CASE("STRETCH click timing (diagnostic)", "[.][compare]")
{
    for (const double fs : { 44100.0, 22050.0 })
    {
        juce::AudioBuffer<float> audio(1, (int) (1.2 * fs));
        audio.clear();
        for (int c = 0; c < 12; ++c)
            for (int i = 0; i < (int) (0.004 * fs); ++i)
                audio.setSample(0, (int) ((0.05 + 0.1 * c) * fs) + i, 0.5f * (float) std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / fs));
        AnalysisSettings settings;
        auto a = analyse(audio, fs, settings);
        MaterialPool pool;
        const auto material = pool.get(pool.add("clicks", {}, fs, audio));
        for (const auto [note, speed, host, startSec] : { std::tuple { 60, 1.0f, 48000.0, 0.0 }, std::tuple { 60, 1.0f, 48000.0, 0.1 },
                                                          std::tuple { 67, 1.0f, 48000.0, 0.1 }, std::tuple { 48, 1.0f, 48000.0, 0.1 },
                                                          std::tuple { 60, 0.5f, 48000.0, 0.1 }, std::tuple { 60, 2.0f, 48000.0, 0.1 } })
        {
            for (const bool stretch : { false, true })
            {
                PlaybackSettings p;
                p.stretch = stretch;
                p.speed = speed;
                const auto y = renderOnce(material, a, p, (juce::int64) (startSec * fs), host, note, 0, (int) (1.0 * host));
                // 粒の頭：無音のあとで最大の 30% を超えた所（ms）
                float peak = 0.0f;
                for (float v : y)
                    peak = std::max(peak, std::abs(v));
                std::cout << "fs " << fs << " note " << note << " speed " << speed << " START " << startSec << (stretch ? " STRETCH " : " Resample") << ":";
                int quietUntil = 0;
                for (int i = 0; i < (int) y.size(); ++i)
                    if (std::abs(y[(size_t) i]) > 0.3f * peak)
                    {
                        if (i >= quietUntil)
                            std::cout << " " << juce::roundToInt(10.0 * 1000.0 * i / host) / 10.0;
                        quietUntil = i + (int) (0.03 * host);
                    }
                std::cout << "\n";
            }
        }
    }
}

// 調べ用：STRETCH の音が START の位置の元の音からどれだけずれて出るか（ホスト＝素材のレートと 48 kHz）
TEST_CASE("STRETCH output vs the source at START (diagnostic)", "[.][compare]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    MaterialPool pool;
    const auto material = pool.get(pool.add("voice", {}, fs, audio));
    for (const double startSec : { 0.0, 0.1, 0.25, 0.4 })
    {
        const auto start = (juce::int64) (startSec * fs);
        const std::vector<float> source(audio.getReadPointer(0) + start, audio.getReadPointer(0) + std::min<juce::int64>(audio.getNumSamples(), start + (juce::int64) (0.2 * fs)));
        std::vector<float> plain;
        for (const bool stretch : { false, true })
        {
            PlaybackSettings p;
            p.stretch = stretch;
            const auto y = renderOnce(material, a, p, start, fs, 60, 0, (int) (0.2 * fs));
            if (! stretch)
                plain = y;
            else
            {
                double d = 0.0, e = 0.0;
                for (size_t i = 0; i < y.size(); ++i)
                    d += (y[i] - plain[i]) * (y[i] - plain[i]), e += plain[i] * plain[i];
                std::cout << "  STRETCH - Resample: " << 10.0 * std::log10(d / (e + 1e-30) + 1e-30) << " dB\n";
            }
            const auto [lag, r] = bestLag(source, y, fs, 0.1, 0.08);
            std::cout << "START " << startSec << " s, " << (stretch ? "STRETCH" : "Resample") << ": output lags the source by " << lag
                      << " ms, r " << r << "\n";
        }
        // 高さ・SPEED・ホストのレートを変えた STRETCH：音の大きさの包絡（5 ms ごと）を元と比べ、ずれを測る
        const auto envelope = [](const std::vector<float>& x, double rate, double timeScale) {
            std::vector<float> e;
            const int hop = (int) (0.005 * rate * timeScale);
            for (size_t i = 0; i + (size_t) hop <= x.size(); i += (size_t) hop)
            {
                double s = 0.0;
                for (int k = 0; k < hop; ++k)
                    s += x[i + (size_t) k] * x[i + (size_t) k];
                e.push_back((float) std::sqrt(s / hop));
            }
            return e;
        };
        const auto srcEnv = envelope(source, fs, 1.0);
        for (const auto [note, speed, host] : { std::tuple { 67, 1.0f, fs }, std::tuple { 53, 1.0f, fs }, std::tuple { 60, 0.5f, fs },
                                                std::tuple { 60, 1.0f, 48000.0 }, std::tuple { 67, 1.0f, 48000.0 } })
        {
            PlaybackSettings p;
            p.stretch = true;
            p.speed = speed;
            const auto y = renderOnce(material, a, p, start, host, note, 0, (int) (0.4 * host));
            const auto yEnv = envelope(y, host, 1.0 / speed);   // 出力の 5/SPEED ms が素材の 5 ms
            const auto [lag, r] = bestLag(srcEnv, yEnv, 200.0, 0.15, 0.06);   // 包絡は 200 点/秒
            std::cout << "  STRETCH note " << note << " speed " << speed << " host " << host << ": envelope lag " << lag / speed << " ms (source time), r "
                      << r << "\n";
        }
    }
}

TEST_CASE("every method starts at START with the same attack, and repeats it every time (2026-12-13)", "[onset]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    MaterialPool pool;
    const auto material = pool.get(pool.add("voice", {}, fs, audio));
    const auto zone = PeriodGrain::defaultZone(*a);
    const auto mid = (juce::int64) (zone.first + 0.25 * fs);
    // 1. STRETCH を毎回新しいエンジンで（48 kHz）。押す位置だけ変える
    for (const bool realtime : { false, true })
    {
        PlaybackSettings p;
        p.stretch = true;
        const auto first = renderOnce(material, a, p, mid, 48000.0, 60, 0, 4800, realtime);
        std::cout << "STRETCH 48k fresh engines" << (realtime ? " (realtime)" : "") << ":";
        for (const int offset : { 137, 300, 511, 64 })
        {
            const auto [lag, r] = bestLag(renderOnce(material, a, p, mid, 48000.0, 60, offset, 4800, realtime), first, 48000.0, 0.04, 0.03);
            std::cout << "  [" << lag << " ms r " << r << "]";
            REQUIRE(r > 0.999);
        }
        std::cout << "\n";
    }
    // 1b. 同じエンジンで、同じ押す位置で 1 秒ごとに 4 回（前の音はとうに消えている）
    {
        PlaybackSettings p;
        p.stretch = true;
        Engine engine;
        engine.prepare(48000.0, 512);
        engine.setMaterial(material);
        engine.setAnalysis(a);
        engine.setPlayback(p);
        auto map = std::make_shared<RegionMap>();
        RegionSpec r;
        r.end = material->audio.getNumSamples();
        r.playStart = mid;
        map->regions.push_back(r);
        engine.setRegionMap(map);
        std::vector<std::vector<float>> hits;
        juce::AudioBuffer<float> block(2, 512);
        for (int h = 0; h < 4; ++h)
        {
            std::vector<float> out;
            for (int b = 0; b < 94; ++b)   // 約 1 秒
            {
                juce::MidiBuffer midi;
                if (b == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
                if (b == 30)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                engine.process(block, midi);
                out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + 512);
            }
            std::cout << "  hit " << h << " active voices at the end " << engine.activeVoiceCount() << "\n";
            hits.push_back(std::vector<float>(out.begin(), out.begin() + 4800));
        }
        std::cout << "STRETCH 48k same engine, same offset:";
        for (int h = 1; h < 4; ++h)
        {
            const auto [lag, rr] = bestLag(hits[(size_t) h], hits[0], 48000.0, 0.04, 0.03);
            std::cout << "  [" << lag << " ms r " << rr << "]";
            // 前は 0.95〜0.97（素材 22.05 kHz を 48 kHz で鳴らすと 2.18 倍の伸縮になり、Signalsmith が位相を乱数でばらしていた）
            REQUIRE(rr > 0.999);
        }
        std::cout << "\n";
    }
    // 2. 元の音と比べる（ホスト＝素材のレート、C3）：START からの元の音と、出た音のずれ
    const std::vector<float> source(audio.getReadPointer(0) + mid, audio.getReadPointer(0) + mid + (int) (0.1 * fs));
    for (const int method : { 0, 1, 2, 5, 6 })
    {
        PlaybackSettings p;
        p.method = method >= 5 ? PlaybackMethod::resample : (PlaybackMethod) method;
        p.grain.on = method >= 5;
        p.grain.period = method == 6;
        p.grain.periodSettings.random = 0.0f;
        p.grain.sprayMs = 0.0f;
        const auto y = renderOnce(material, a, p, mid, fs, 60, 0, (int) (0.1 * fs));
        // 頭の 5 ms を、ずらさずに比べる（粒は同じ周期をくり返すので、長い窓では 1 周期ずつ遅れて見える）
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (int i = 0; i < (int) (0.005 * fs); ++i)
            xy += (double) y[(size_t) i] * source[(size_t) i], xx += (double) y[(size_t) i] * y[(size_t) i],
                yy += (double) source[(size_t) i] * source[(size_t) i];
        const double lag = 0.0, r = xy / std::sqrt(xx * yy + 1e-30);
        double head = 0.0, src = 0.0;
        for (int i = 0; i < (int) (0.01 * fs); ++i)
            head += (double) y[(size_t) i] * y[(size_t) i], src += (double) source[(size_t) i] * source[(size_t) i];
        const char* names[] = { "Resample", "PSOLA", "Resynth", "", "", "CLOUD", "PERIOD" };
        const double headDb = 10.0 * std::log10((head + 1e-20) / (src + 1e-20));
        std::cout << "vs source, START in the voice, " << names[method] << ": lag " << lag << " ms, r " << r << ", head " << headDb << " dB\n";
        // Resample（ENV のアタックで頭の形が少し変わる：r 0.79、−6.0 dB）と同じ。前は PSOLA 0.59（最初の粒を次の印に置いていた）、
        // CLOUD −25 dB（最初の粒も窓の 0 から）、PERIOD は START に一番近い印へ跳んでいた
        static double resampleR = 0.0, resampleHead = 0.0;
        if (method == 0)
            resampleR = r, resampleHead = headDb;
        REQUIRE(r == Catch::Approx(resampleR).margin(0.01));
        REQUIRE(headDb == Catch::Approx(resampleHead).margin(0.5));
    }
    // 3. 無声の所（自動のゾーンの前の 50 ms）から PSOLA を 4 回（新しいエンジン、押す位置を変える）
    {
        PlaybackSettings p;
        p.method = PlaybackMethod::psola;
        const auto unvoiced = (juce::int64) juce::jmax(0.0, zone.first - 0.05 * fs);
        const auto first = renderOnce(material, a, p, unvoiced, fs, 60, 0, 2000);
        std::cout << "PSOLA from unvoiced:";
        for (const int offset : { 137, 300, 64 })
        {
            const auto [lag, r] = bestLag(renderOnce(material, a, p, unvoiced, fs, 60, offset, 2000), first, fs, 0.04, 0.01);
            std::cout << "  [" << lag << " ms r " << r << "]";
            REQUIRE(r > 0.999);
        }
        std::cout << "\n";
    }
}

TEST_CASE("loop candidates on a real voice: whole periods, clean joins, and multi-cycle lengths too (2026-12-13)", "[loop]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    const auto zone = PeriodGrain::defaultZone(*a);
    const auto show = [&](const char* name, int from, int to) {
        std::cout << name << " [" << from / fs << " - " << to / fs << " s]\n";
        for (const auto& c : findLoopCandidates(*a, from, to))
        {
            // 小数の印で数えた、ループの中の周期の数（印の数）と、継ぎ目の 1 周期の相関
            int marks = 0;
            for (double t : a->pitchMarkTimes)
                marks += t >= c.start && t < c.end ? 1 : 0;
            const float hz = a->f0At(c.start);
            const double period = hz > 0.0f ? fs / hz : 0.0;
            const double cyclesByF0 = period > 0.0 ? (c.end - c.start) / period : 0.0;
            const auto* x = audio.getReadPointer(0);
            const int w = (int) std::max(16.0, period);
            double ab = 0.0, aa = 0.0, bb = 0.0;
            for (int i = -w / 2; i < w / 2; ++i)
                if (c.start + i >= 0 && c.end + i < audio.getNumSamples())
                    ab += (double) x[c.start + i] * x[c.end + i], aa += (double) x[c.start + i] * x[c.start + i],
                        bb += (double) x[c.end + i] * x[c.end + i];
            const double join = ab / std::sqrt(aa * bb + 1e-30);
            std::cout << "  cycles " << c.cycles << " marks " << marks << " by f0 " << cyclesByF0 << " len " << 1000.0 * (c.end - c.start) / fs
                      << " ms, f0 start/end " << a->f0At(c.start) << "/" << a->f0At(c.end) << ", join r " << join << ", score " << c.score << "\n";
            // 前は「1 周期」に 1.25・0.82 周期、継ぎ目の相関 0.66〜0.83 の候補が上位に入っていた
            if (c.cycles > 0)
            {
                REQUIRE(join > 0.84);
                REQUIRE(std::abs(cyclesByF0 - c.cycles) < 0.1 * c.cycles + 0.06);
            }
        }
    };
    show("voiced only", (int) (zone.first + 0.1 * fs), (int) (zone.first + 0.4 * fs));
    show("with unvoiced around", (int) juce::jmax(0.0, zone.first - 0.15 * fs), (int) (zone.first + 0.2 * fs));
    show("long voiced", (int) zone.first, (int) zone.second);
    // マルチサイクル：長い有声の範囲では、1 周期のほかに 2 周期以上の組も残る（前は 16 個のうち 10 個が 1 周期）
    int groups = 0;
    std::array<bool, 6> seen {};
    for (const auto& c : findLoopCandidates(*a, (int) zone.first, (int) zone.second))
    {
        const int g = c.cycles <= 1 ? 0 : c.cycles <= 3 ? 1 : c.cycles <= 6 ? 2 : c.cycles <= 12 ? 3 : c.cycles <= 24 ? 4 : 5;
        if (! seen[(size_t) g])
            seen[(size_t) g] = true, ++groups;
    }
    REQUIRE(groups >= 4);
}

TEST_CASE("diagnose: where each method starts playing and how the attack sounds", "[.][diag]")
{
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    const double fs = reader->sampleRate;
    juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
    AnalysisSettings settings;
    auto a = analyse(audio, fs, settings);
    a = refinePitch(*a, PitchMethod::harvest, settings, {}, &audio);
    const auto zone = PeriodGrain::defaultZone(*a);
    std::cout << "material " << fs << " Hz\n";
    for (const auto [hostRate, note] : { std::pair { fs, 60 }, std::pair { 48000.0, 60 }, std::pair { 48000.0, 67 }, std::pair { 44100.0, 55 } })
    for (const double startSec : { zone.first / fs - 0.01, zone.first / fs + 0.25 })
        for (const int method : { 0, 1, 2, 4, 5, 6 })
        {
            PlaybackSettings p;
            p.method = method >= 4 ? PlaybackMethod::resample : (PlaybackMethod) method;
            p.stretch = method == 4;
            p.grain.on = method >= 5;
            p.grain.period = method == 6;
            const auto list = measureOnsets(audio, fs, a, p, startSec, 8, hostRate, note);
            const char* names[] = { "Resample", "PSOLA", "Resynth", "", "STRETCH", "CLOUD", "PERIOD" };
            std::cout << "host " << hostRate << " note " << note << " start " << startSec << " s, " << names[method] << ":";
            for (const auto& m : list)
                std::cout << "  [" << m.lagMs << " ms, r " << m.correlation << ", head " << m.headDb << " dB]";
            std::cout << "\n";
        }
}
