// プロセッサ（パラメータ、素材、状態の保存）のテスト。計画 2026-12-11-phase1-engine.md の Task 5
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "core/Analysis.h"
#include "core/PitchTracking.h"
#include "gui/Demo.h"
#include "plugin/Parameters.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

using Catch::Approx;
namespace params = madizer::params;

namespace
{
juce::File sineWav(double freq = 440.0)
{
    return madizer::test::writeTempWav(madizer::test::sine(freq, 48000.0, 48000), 48000.0);
}

void setParam(MadizerAudioProcessor& p, const char* id, float value)
{
    auto* param = p.getState().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

float paramValue(MadizerAudioProcessor& p, const char* id)
{
    return p.getState().getRawParameterValue(id)->load();
}

juce::AudioBuffer<float> process(MadizerAudioProcessor& p, int samples, juce::MidiBuffer midi = {})
{
    juce::AudioBuffer<float> buf(2, samples);
    buf.clear();
    p.processBlock(buf, midi);
    return buf;
}

juce::MidiBuffer noteOn(int note = 60)
{
    juce::MidiBuffer m;
    m.addEvent(juce::MidiMessage::noteOn(1, note, (juce::uint8) 100), 0);
    return m;
}
} // namespace

TEST_CASE("loaded material sounds through processBlock", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    p.prepareToPlay(48000.0, 512);
    auto out = process(p, 512, noteOn());
    REQUIRE(out.getMagnitude(0, 0, 512) > 0.0f);
    file.deleteFile();
}

TEST_CASE("state round trip restores parameters and material path", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        setParam(p, params::oct, 2.0f);
        REQUIRE(p.loadMaterialFile(file));
        p.getStateInformation(saved);
    }
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(paramValue(q, params::oct) == Approx(2.0f));
    REQUIRE(q.getMaterialFile() == file);
    file.deleteFile();
}

TEST_CASE("processor saves and restores the crop", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file, false));
        REQUIRE(p.getMaterialCrop() == juce::Range<juce::int64>(0, 48000));
        REQUIRE(p.setMaterialCrop(1000, 9000));
        REQUIRE(p.getMaterialCrop() == juce::Range<juce::int64>(1000, 9000));
        REQUIRE(p.getOriginalLength() == 48000);
        REQUIRE(p.getOriginalPeaks(10).size() == 10);
        p.getStateInformation(saved);
    }
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(q.getMaterialCrop() == juce::Range<juce::int64>(1000, 9000));
    REQUIRE(q.isMaterialLoaded());
    file.deleteFile();
}

TEST_CASE("restored crop is clamped when the file got shorter", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file, false));
        REQUIRE(p.setMaterialCrop(1000, 40000));
        p.getStateInformation(saved);
    }
    auto shorter = madizer::test::writeTempWav(madizer::test::sine(440.0, 48000.0, 10000), 48000.0);
    REQUIRE(shorter.moveFileTo(file));
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(q.getMaterialCrop() == juce::Range<juce::int64>(1000, 10000));
    file.deleteFile();
}

TEST_CASE("an empty saved crop does not shrink the material to one sample", "[processor]")
{
    // 段階 1 の保存（範囲がない）→ ファイルが見つからない状態で開いて保存し直す → ファイルを戻して開く
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock phase1;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file, false));
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), (int) saved.getSize());
        xml->removeAttribute("materialCropStart");
        xml->removeAttribute("materialCropEnd");
        juce::AudioProcessor::copyXmlToBinary(*xml, phase1);
    }
    const auto away = file.getSiblingFile(file.getFileNameWithoutExtension() + "-away.wav");
    REQUIRE(file.moveFileTo(away));
    juce::MemoryBlock resaved;
    {
        MadizerAudioProcessor q;
        q.setStateInformation(phase1.getData(), (int) phase1.getSize());
        REQUIRE_FALSE(q.isMaterialLoaded());
        q.getStateInformation(resaved);
    }
    REQUIRE(away.moveFileTo(file));
    MadizerAudioProcessor r;
    r.setStateInformation(resaved.getData(), (int) resaved.getSize());
    REQUIRE(r.getMaterialCrop() == juce::Range<juce::int64>(0, 48000));
    file.deleteFile();
}

TEST_CASE("a saved crop past the end of a shorter file uses the whole file", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file, false));
        REQUIRE(p.setMaterialCrop(30000, 40000));
        p.getStateInformation(saved);
    }
    auto shorter = madizer::test::writeTempWav(madizer::test::sine(440.0, 48000.0, 10000), 48000.0);
    REQUIRE(shorter.moveFileTo(file));
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(q.getMaterialCrop() == juce::Range<juce::int64>(0, 10000));
    file.deleteFile();
}

TEST_CASE("snapping and trimming use the original audio", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = madizer::test::writeTempWav(madizer::test::sine(100.0, 48000.0, 4800), 48000.0);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file, false));
    REQUIRE(p.setMaterialCrop(1000, 2000));
    REQUIRE(std::abs(p.snapToZeroCrossing(250) - 240) <= 1);   // 切り取ったあとでも元の音声の位置で寄せる
    const auto trimmed = p.trimSilence({ 0, 4800 });   // 最初のサンプルだけが 0
    REQUIRE(trimmed.getStart() <= 1);
    REQUIRE(trimmed.getEnd() == 4800);
    REQUIRE(p.getMaterialSampleRate() == 48000.0);
    file.deleteFile();
}

TEST_CASE("missing material file on restore leaves the processor silent", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file));
        p.getStateInformation(saved);
    }
    file.deleteFile();
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    q.prepareToPlay(48000.0, 512);
    auto out = process(q, 512, noteOn());
    REQUIRE(out.getMagnitude(0, 0, 512) == 0.0f);
    REQUIRE(q.getMaterialPeaks(10).empty());
}

TEST_CASE("restoring a state whose file is missing silences the old material and keeps the path", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto kept = sineWav(440.0);
    auto moved = sineWav(220.0);
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(moved));
        p.getStateInformation(saved);
    }
    moved.deleteFile();   // 素材のフォルダを動かした

    MadizerAudioProcessor q;
    REQUIRE(q.loadMaterialFile(kept));   // 前の素材が鳴っている
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE_FALSE(q.isMaterialLoaded());
    REQUIRE(q.getMaterialFile() == moved);
    q.prepareToPlay(48000.0, 512);
    REQUIRE(process(q, 512, noteOn()).getMagnitude(0, 0, 512) == 0.0f);

    juce::MemoryBlock resaved;   // 保存し直しても場所は消えない
    q.getStateInformation(resaved);
    MadizerAudioProcessor r;
    r.setStateInformation(resaved.getData(), (int) resaved.getSize());
    REQUIRE(r.getMaterialFile() == moved);
    kept.deleteFile();
}

TEST_CASE("parameter layout matches the plan", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor p;
    for (auto* id : { params::oct, params::sem, params::fin, params::crs, params::vol, params::pan, params::attack,
                      params::decay, params::sustain, params::release, params::attackCurve, params::decayCurve,
                      params::releaseCurve, params::bendUp, params::bendDown, params::master, params::voices,
                      params::unison, params::detune, params::spread, params::randomStart })
        REQUIRE(p.getState().getParameter(id) != nullptr);
    // 段階 1 の 17 ＋ ユニゾンの 4（M3）＋ 再生方式・フォルマント・波形テーブル・再合成の 7（M4）＋ MACRO の 8（M5）
    // ＋ レイヤー 2〜4 の 17 × 3 とオンオフの 4（M6）
    // ＋ BLEND・STRETCH、グラニュラーの 7 つ、再合成の 2 つをレイヤーごとに（2026-12-12）、GRAIN の PERIOD の 9 つをレイヤーごとに（2026-12-12 夜）
    REQUIRE(p.getParameters().size() == 36 + 17 * 3 + 4 + 4 + 4 + 7 * 4 + 2 * 4 + 9 * 4);
    REQUIRE(paramValue(p, params::layerOnId(0).toRawUTF8()) == 1.0f);
    REQUIRE(paramValue(p, params::layerOnId(1).toRawUTF8()) == 0.0f);
    REQUIRE(paramValue(p, params::layerId(params::speed, 3).toRawUTF8()) == 100.0f);
    for (int i = 0; i < 8; ++i)
        REQUIRE(paramValue(p, params::macroId(i).toRawUTF8()) == 0.0f);
    REQUIRE(paramValue(p, params::unison) == 1.0f);
    REQUIRE(paramValue(p, params::playback) == 0.0f);   // 初期はリサンプル再生
    REQUIRE(paramValue(p, params::speed) == 100.0f);
    REQUIRE(paramValue(p, params::bendUp) == 4.0f);
    REQUIRE(paramValue(p, params::bendDown) == 4.0f);
    REQUIRE(paramValue(p, params::attack) == Approx(12.0f));
    REQUIRE(paramValue(p, params::sustain) == Approx(0.72f));
    REQUIRE(paramValue(p, params::voices) == (float) params::defaultVoiceChoice);
}

TEST_CASE("editor snapshot survives a state round trip", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor p;
        auto* o = new juce::DynamicObject();
        o->setProperty("x", 1);
        p.setEditorSnapshot(juce::var(o));
        p.getStateInformation(saved);
    }
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE((int) q.getEditorSnapshot()["x"] == 1);
}

TEST_CASE("material peaks follow the loaded file", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioBuffer<float> audio(1, 1000);
    audio.clear();
    for (int i = 500; i < 1000; ++i)
        audio.setSample(0, i, 0.5f);
    auto file = madizer::test::writeTempWav(audio, 48000.0);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    const auto peaks = p.getMaterialPeaks(4);
    REQUIRE(peaks.size() == 4);
    REQUIRE(peaks[0] == Approx(0.0f).margin(1e-3));
    REQUIRE(peaks[1] == Approx(0.0f).margin(1e-3));
    REQUIRE(peaks[2] == Approx(0.5f).margin(1e-3));
    REQUIRE(peaks[3] == Approx(0.5f).margin(1e-3));
    file.deleteFile();
}

TEST_CASE("gui pitch wheel bends sounding notes", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    p.prepareToPlay(48000.0, 512);
    process(p, 512, noteOn());
    p.postGuiMidi(juce::MidiMessage::pitchWheel(1, 16383));
    juce::Thread::sleep(30);   // MidiMessageCollector は時刻で並べるので、少し待ってから取り出す
    process(p, 2048);
    auto out = process(p, 12000);
    REQUIRE(madizer::test::estimateFrequency(out, 48000.0) == Approx(440.0 * std::pow(2.0, 4.0 / 12.0)).margin(2.0));
    file.deleteFile();
}

TEST_CASE("knob parameters reach the engine", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav();
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    setParam(p, params::oct, 1.0f);
    setParam(p, params::attack, 0.0f);
    p.prepareToPlay(48000.0, 512);
    auto out = process(p, 12000, noteOn());
    REQUIRE(madizer::test::estimateFrequency(out, 48000.0, 2000) == Approx(880.0).margin(2.0));
    file.deleteFile();
}

// ---- 裏のスレッドでの解析（段階 2 Task 4） ----
#include "NativePump.h"

#if JUCE_WINDOWS
TEST_CASE("analysis arrives after loading, first quick then refined", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav(220.0);
    MadizerAudioProcessor p;
    int changes = 0;
    p.onAnalysisChanged = [&](int) { ++changes; };
    REQUIRE(p.loadMaterialFile(file));
    REQUIRE(p.isAnalysing());
    REQUIRE(p.getAnalysis() == nullptr);
    REQUIRE(p.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();
    REQUIRE(changes == 2);
    REQUIRE_FALSE(p.isAnalysing());
    REQUIRE(p.getAnalysis() != nullptr);
    REQUIRE(p.getAnalysis()->pitchMethod == madizer::PitchMethod::harvest);
    REQUIRE(p.getAnalysis()->numSamples == 48000);
    file.deleteFile();
}

TEST_CASE("a stale analysis is dropped", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav(220.0);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    REQUIRE(p.setMaterialCrop(0, 24000));
    REQUIRE(p.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();
    REQUIRE(p.getAnalysis() != nullptr);
    REQUIRE(p.getAnalysis()->numSamples == 24000);
    REQUIRE_FALSE(p.isAnalysing());
    file.deleteFile();
}

// ---- PRE（D-110） ----
namespace
{
// PRE を作り終え、新しい素材の解析まで届くのを待つ
void waitForPre(MadizerAudioProcessor& p, int layer = 0)
{
    for (int i = 0; i < 400 && (p.isPreProcessing(layer) || p.isAnalysing(layer)); ++i)
    {
        madizer::test::pumpMessages(4);
        p.getAnalysisWorker().waitUntilIdle(100);
    }
    madizer::test::pumpMessages(10);
}

madizer::PreSpec normalizeSpec(double targetDb)
{
    auto* o = new juce::DynamicObject();
    o->setProperty("target", targetDb);
    madizer::PreSpec spec;
    spec.source.push_back({ (int) madizer::PreOpId::normalize, juce::var(o) });
    return spec;
}
} // namespace

TEST_CASE("PRE chains make a processed material, swapped in together with its analysis, and empty goes back", "[processor][pre]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav(220.0);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file));
    waitForPre(p);
    const auto base = p.getMaterial();
    const auto baseAnalysis = p.getAnalysis();
    REQUIRE(base != nullptr);
    REQUIRE(baseAnalysis != nullptr);
    REQUIRE_FALSE(p.isPreApplied());

    // 空のチェーン：何も作らない
    p.setPreSpec({});
    REQUIRE_FALSE(p.isPreProcessing());
    REQUIRE(p.getMaterial() == base);

    // Normalize −6 dB：処理した素材を作り、その解析が届いてから組で入れ替える（長さは同じ）
    p.setPreSpec(normalizeSpec(-6.0));
    REQUIRE(p.isPreProcessing());
    REQUIRE(p.getMaterial() == base);   // 作り直している間は前の素材のまま（Q-301）
    waitForPre(p);
    const auto processed = p.getMaterial();
    REQUIRE(p.isPreApplied());
    REQUIRE(processed != base);
    REQUIRE(processed->audio.getNumSamples() == base->audio.getNumSamples());
    REQUIRE(processed->audio.getMagnitude(0, 0, processed->audio.getNumSamples()) == Approx(juce::Decibels::decibelsToGain(-6.0f)).margin(1e-3));
    REQUIRE(p.getBaseMaterial() == base);   // 元の素材は残る（切り取り窓が使う）
    REQUIRE(p.getAnalysis() != nullptr);
    REQUIRE(p.getAnalysis()->materialVersion == processed->version);

    // 同じチェーンを送り直しても作り直さない
    p.setPreSpec(normalizeSpec(-6.0));
    REQUIRE_FALSE(p.isPreProcessing());

    // 保存して開き直すと、チェーンも戻って作り直される
    juce::MemoryBlock saved;
    p.getStateInformation(saved);
    MadizerAudioProcessor q;
    q.setStateInformation(saved.getData(), (int) saved.getSize());
    waitForPre(q);
    REQUIRE(q.getPreSpec() == normalizeSpec(-6.0));
    REQUIRE(q.isPreApplied());

    // 空に戻すと、元の素材と元の解析（取っておいたもの）に戻る
    p.setPreSpec({});
    REQUIRE(p.getMaterial() == base);
    REQUIRE(p.getAnalysis() == baseAnalysis);
    REQUIRE_FALSE(p.isPreApplied());
    file.deleteFile();
}

TEST_CASE("the editor sends only the enabled PRE steps of the PRE page state", "[processor][pre]")
{
    const auto state = juce::JSON::parse(R"({"source":[{"op":0,"on":true,"params":{"target":-3}},{"op":2,"on":false,"params":{}}],)"
                                         R"("slices":[{"slice":2,"chain":[{"op":1,"on":true,"params":{}}]},{"slice":3,"chain":[{"op":3,"on":false}]}]})");
    const auto spec = MadizerAudioProcessorEditor::preSpecFromState(state);
    REQUIRE(spec.source.size() == 1);
    REQUIRE(spec.source[0].op == 0);
    REQUIRE(spec.slices.size() == 1);
    REQUIRE(spec.slices.at(2).size() == 1);
}

TEST_CASE("deleting the processor while analysing does not crash", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav(220.0);
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(file));
    }
    madizer::test::pumpMessages();   // 消えたプロセッサあての結果が届いても何もしない
    file.deleteFile();
}

TEST_CASE("PSOLA and Resynth follow the key through the plugin (2026-12-15)", "[processor]")
{
    // 2026-12-15 の指摘「PSOLA や Resynth に切り替えると、キーが変わらなくなった。ずっと同じピッチで鳴る」。
    // サイン波では KEEP 100% の PSOLA・Resynth の高さをゼロ交差で測れないので、本物の声で鳴らし、出力を解析して F0 を比べる
    const auto voice = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! voice.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);   // 製品と同じ（分けない）
    MadizerAudioProcessor p;
    const bool withEditor = GENERATE(false, true);
    std::unique_ptr<MadizerAudioProcessorEditor> editor;
    if (withEditor)
        editor = std::make_unique<MadizerAudioProcessorEditor>(p);
    REQUIRE(p.loadMaterialFile(voice));
    waitForPre(p);
    madizer::test::pumpMessages(20);
    REQUIRE(p.getAnalysis() != nullptr);
    setParam(p, params::attack, 0.0f);
    p.prepareToPlay(48000.0, 512);
    const auto measure = [&](int note) {
        process(p, 512, noteOn(note));
        auto out = process(p, 48000);
        juce::MidiBuffer off;
        off.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        process(p, 48000, off);
        juce::AudioBuffer<float> mono(1, out.getNumSamples());
        mono.copyFrom(0, 0, out, 0, 0, out.getNumSamples());
        const auto a = madizer::analyse(mono, 48000.0, madizer::AnalysisSettings {});
        return a != nullptr ? (double) madizer::representativePitch(*a, 0, mono.getNumSamples()) : 0.0;
    };
    for (const int method : { 0, 1, 2 })
    {
        setParam(p, params::playback, (float) method);
        madizer::test::pumpMessages(10);
        const double low = measure(60), high = measure(72);
        std::cout << "editor " << withEditor << " method " << method << ": note 60 " << low << " Hz, note 72 " << high << " Hz\n";
        REQUIRE(low > 0.0);
        // 声の高さが動く素材で、Resample は 2 倍の速さで別の所まで進むので、代表ピッチの差は ±1 半音まで許す。
        // （この声は Harvest が取りこぼさないので、2026-12-15 の不具合の再現ではなく、プラグインを通した道の見張り。再現はユーザーの素材の [diag]）
        CHECK(12.0 * std::log2(high / low) == Approx(12.0).margin(1.0));
    }
}

namespace
{
// ノートを押して seconds 秒鳴らし、離して消えるまで回す（左のチャンネル）
juce::AudioBuffer<float> renderHeld(MadizerAudioProcessor& p, int note, double seconds)
{
    const int length = (int) (seconds * 48000.0);
    juce::AudioBuffer<float> out(1, length);
    out.clear();
    for (int at = 0; at < length; at += 512)
    {
        auto block = process(p, 512, at == 0 ? noteOn(note) : juce::MidiBuffer {});
        out.copyFrom(0, at, block, 0, 0, juce::jmin(512, length - at));
    }
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::noteOff(1, note), 0);
    process(p, 512, off);
    process(p, 48000);
    return out;
}

// b と a の差（a に対する dB）。遅れは ±maxLag サンプルで一番合う所に合わせ、その遅れも返す
double differenceDb(const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int maxLag, int& bestLag)
{
    double best = 1e9;
    for (int lag = -maxLag; lag <= maxLag; ++lag)
    {
        double e = 0.0, s = 0.0;
        for (int i = 0; i < a.getNumSamples(); ++i)
        {
            const int j = i + lag;
            const float y = j >= 0 && j < b.getNumSamples() ? b.getSample(0, j) : 0.0f;
            const float x = a.getSample(0, i);
            e += (double) (y - x) * (y - x);
            s += (double) x * x;
        }
        const double db = 10.0 * std::log10(e / juce::jmax(1e-12, s));
        if (db < best)
        {
            best = db;
            bestLag = lag;
        }
    }
    return best;
}
} // namespace

TEST_CASE("PSOLA at the same key sounds like Resample through the plugin (diagnostic, 2026-12-15)", "[.][diag]")
{
    // 2026-12-15 の指摘「PSOLA が同じキーで鳴らしても Resample と違う音」「PSOLA は SPEED を落とすとガビガビ」。
    // 本番の道（素材のレート ≠ ホストのレート、processBlock）で、PSOLA と Resample の差を測る
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);
    const auto stateFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag_state.xml");
    const auto voice = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    const int source = GENERATE(0, 1);   // 0：ユーザーの状態（44.1 kHz の短い声）、1：vaiueo2d.wav（16 kHz の長い声）
    MadizerAudioProcessor p;
    if (source == 0)
    {
        if (! stateFile.existsAsFile())
            SKIP("madizer_diag_state.xml がない");
        auto xml = juce::XmlDocument::parse(stateFile);
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary(*xml, state);
        p.setStateInformation(state.getData(), (int) state.getSize());
    }
    else
        REQUIRE(p.loadMaterialFile(voice));
    MadizerAudioProcessorEditor editor(p);
    p.prepareToPlay(48000.0, 512);
    for (int i = 0; i < 40; ++i)
    {
        waitForPre(p);
        madizer::test::pumpMessages(4);
    }
    REQUIRE(p.getAnalysis() != nullptr);
    setParam(p, params::grain, 0.0f);
    setParam(p, params::attack, 0.0f);
    setParam(p, params::release, 0.0f);
    setParam(p, params::sustain, 1.0f);
    setParam(p, params::unison, 1.0f);
    const double seconds = source == 0 ? 0.3 : 1.2;
    const int fileRate = juce::roundToInt(p.getMaterial()->sampleRate);
    for (const float sem : { 0.0f, -3.0f })
    {
        setParam(p, params::sem, sem);
        setParam(p, params::playback, 0.0f);
        madizer::test::pumpMessages(4);
        renderHeld(p, 60, 0.05);   // 高さを変えた直後の平滑が比べる側に入らないよう、一度鳴らしてから
        const auto resample = renderHeld(p, 60, seconds);
        for (const float keep : { 100.0f, 0.0f })
        {
            setParam(p, params::playback, 1.0f);
            setParam(p, params::formantKeep, keep);
            setParam(p, params::speed, 100.0f);
            madizer::test::pumpMessages(4);
            const auto psola = renderHeld(p, 60, seconds);
            int lag = 0;
            const double db = differenceDb(resample, psola, 96, lag);
            std::cout << "source " << source << " (" << fileRate << " Hz) SEM " << sem << " KEEP " << keep << ": PSOLA vs Resample " << db
                      << " dB (lag " << lag << ")\n";
            juce::WavAudioFormat wav;
            const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag");
            dir.createDirectory();
            for (const auto& [name, buf] : { std::pair { "resample", &resample }, std::pair { "psola", &psola } })
            {
                auto f = dir.getChildFile(juce::String("src") + juce::String(source) + "_sem" + juce::String((int) sem) + "_keep"
                                          + juce::String((int) keep) + "_" + name + ".wav");
                f.deleteFile();
                if (auto stream = f.createOutputStream())
                    if (auto* w = wav.createWriterFor(stream.get(), 48000.0, 1, 24, {}, 0))
                    {
                        stream.release();
                        std::unique_ptr<juce::AudioFormatWriter> writer(w);
                        writer->writeFromAudioSampleBuffer(*buf, 0, buf->getNumSamples());
                    }
            }
        }
    }
    setParam(p, params::sem, 0.0f);
    setParam(p, params::formantKeep, 100.0f);
    setParam(p, params::playback, 1.0f);
    for (const float speed : { 100.0f, 50.0f, 25.0f })
    {
        setParam(p, params::speed, speed);
        madizer::test::pumpMessages(4);
        const auto out = renderHeld(p, 60, seconds * 100.0 / speed);
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag");
        auto f = dir.getChildFile("src" + juce::String(source) + "_psola_speed" + juce::String((int) speed) + ".wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        if (auto stream = f.createOutputStream())
            if (auto* w = wav.createWriterFor(stream.get(), 48000.0, 1, 24, {}, 0))
            {
                stream.release();
                std::unique_ptr<juce::AudioFormatWriter> writer(w);
                writer->writeFromAudioSampleBuffer(out, 0, out.getNumSamples());
            }
    }
    setParam(p, params::speed, 100.0f);
}

TEST_CASE("PSOLA at the same key and SPEED 100% is the source itself through the plugin (D-115)", "[processor][psola]")
{
    // 2026-12-15 の指摘「PSOLA が同じキーで鳴らしても Resample と違う音」。高さ・フォルマントがそのままで自然な速さなら、
    // 粒を使わず元の音を出す（素材 16 kHz → ホスト 48 kHz の本番の道。遅れも 0 のはず）
    const auto voice = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! voice.existsAsFile())
        SKIP("external/World/test/vaiueo2d.wav がない");
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(voice));
    waitForPre(p);
    madizer::test::pumpMessages(20);
    REQUIRE(p.getAnalysis() != nullptr);
    p.prepareToPlay(48000.0, 512);
    setParam(p, params::attack, 0.0f);
    setParam(p, params::release, 0.0f);
    setParam(p, params::sustain, 1.0f);
    setParam(p, params::speed, 100.0f);
    setParam(p, params::playback, 0.0f);
    madizer::test::pumpMessages(4);
    const auto resample = renderHeld(p, 60, 1.2);
    for (const float keep : { 100.0f, 0.0f })
    {
        setParam(p, params::playback, 1.0f);
        setParam(p, params::formantKeep, keep);
        madizer::test::pumpMessages(4);
        const auto psola = renderHeld(p, 60, 1.2);
        int lag = 0;
        const double db = differenceDb(resample, psola, 8, lag);
        std::cout << "KEEP " << keep << ": PSOLA vs Resample " << db << " dB (lag " << lag << ")\n";
        CHECK(lag == 0);
        CHECK(db < -80.0);
    }
}

TEST_CASE("user state test.fst: GRAIN PERIOD loops on every press (diagnostic, 2026-12-15)", "[.][diag]")
{
    // 2026-12-15 の指摘「グレインを設定したが、鳴らすたびにループしたりしなかったりと不安定」。FL Studio の test.fst から取り出した状態
    const auto xmlFile = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_diag_state.xml");
    if (! xmlFile.existsAsFile())
        SKIP("madizer_diag_state.xml がない");
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);
    auto xml = juce::XmlDocument::parse(xmlFile);
    REQUIRE(xml != nullptr);
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary(*xml, state);
    MadizerAudioProcessor p;
    p.setStateInformation(state.getData(), (int) state.getSize());
    MadizerAudioProcessorEditor editor(p);
    p.prepareToPlay(48000.0, 512);
    for (int i = 0; i < 100; ++i)
    {
        waitForPre(p);
        madizer::test::pumpMessages(4);
    }
    REQUIRE(p.getMaterial() != nullptr);
    std::cout << "material " << p.getMaterial()->audio.getNumSamples() << " samples, version " << p.getMaterial()->version
              << ", analysis " << (p.getAnalysis() != nullptr ? p.getAnalysis()->materialVersion : -99)
              << ", pre applied " << p.isPreApplied() << ", processing " << p.isPreProcessing() << "\n";
    for (const auto& m : { p.getBaseMaterial(), p.getMaterial() })
        for (const auto method : { madizer::PitchMethod::yin, madizer::PitchMethod::harvest })
        {
            madizer::AnalysisSettings settings;
            settings.pitch = method;
            const auto a = madizer::analyse(m->audio, m->sampleRate, settings);
            int voiced = 0;
            float lo = 1e9f, hi = 0.0f;
            for (const float hz : a->f0)
                if (hz > 0.0f)
                {
                    ++voiced;
                    lo = std::min(lo, hz);
                    hi = std::max(hi, hz);
                }
            std::cout << (m == p.getBaseMaterial() ? "base" : "used") << (method == madizer::PitchMethod::yin ? " YIN" : " Harvest")
                      << ": voiced " << voiced << " / " << a->f0.size() << " frames, " << lo << " - " << hi << " Hz, marks "
                      << a->pitchMarkTimes.size() << "\n";
        }
    {
        const auto m = p.getBaseMaterial();
        const auto mono = m->audio;   // モノラル
        const auto tryHarvest = [&](const char* label, const juce::AudioBuffer<float>& audio, double floor, double ceil) {
            int voiced = 0;
            const auto f0 = madizer::trackPitch(madizer::PitchMethod::harvest, audio.getReadPointer(0), audio.getNumSamples(), m->sampleRate,
                                                0.005, floor, ceil);
            for (const float hz : f0)
                voiced += hz > 0.0f ? 1 : 0;
            std::cout << label << " floor " << floor << " ceil " << ceil << ": voiced " << voiced << " / " << f0.size() << "\n";
        };
        tryHarvest("plain", mono, 50.0, 1100.0);
        tryHarvest("plain", mono, 100.0, 1100.0);
        tryHarvest("plain", mono, 200.0, 1100.0);
        tryHarvest("plain", mono, 50.0, 1600.0);
        for (const double padSec : { 0.05, 0.1, 0.3 })
        {
            const int pad = (int) (padSec * m->sampleRate);
            juce::AudioBuffer<float> padded(1, mono.getNumSamples() + 2 * pad);
            padded.clear();
            padded.copyFrom(0, pad, mono, 0, 0, mono.getNumSamples());
            std::cout << "pad " << padSec << " s: ";
            tryHarvest("", padded, 50.0, 1100.0);
        }
        juce::AudioBuffer<float> up(1, mono.getNumSamples() * 2);   // 44.1 kHz に上げた場合
        for (int i = 0; i < up.getNumSamples(); ++i)
        {
            const int k = i / 2;
            const float x0 = mono.getSample(0, k), x1 = mono.getSample(0, std::min(k + 1, mono.getNumSamples() - 1));
            up.setSample(0, i, i % 2 == 0 ? x0 : 0.5f * (x0 + x1));
        }
    }
    if (const auto an = p.getAnalysis(); an != nullptr && an->harmonic != nullptr)
    {
        const auto& m = *an->harmonic;
        int voicedFrames = 0;
        for (int f = 0; f < m.frames(); ++f)
            voicedFrames += m.count(f) > 0 ? 1 : 0;
        const auto& x = p.getMaterial()->audio;
        double e = 0.0, r = 0.0, eV = 0.0, rV = 0.0;
        for (int i = 0; i < x.getNumSamples(); ++i)
        {
            const double xs = x.getSample(0, i), rs = m.residual.getSample(0, i);
            e += xs * xs;
            r += rs * rs;
            double alpha = 0.0;
            const int f = m.frameFor(i, alpha);
            if (m.count(f) > 0)
            {
                eV += xs * xs;
                rV += rs * rs;
            }
        }
        std::cout << "harmonic model: voiced frames " << voicedFrames << " / " << m.frames() << ", hop " << m.hop << ", residual "
                  << 10.0 * std::log10(r / e) << " dB of all, " << 10.0 * std::log10(rV / juce::jmax(1e-12, eV)) << " dB in voiced frames, voiced energy share "
                  << 10.0 * std::log10(eV / e) << " dB\n";
    }
    const auto analysis = p.getAnalysis();
    if (analysis != nullptr)
        std::cout << "pitch marks " << analysis->pitchMarkTimes.size() << ", representative " << madizer::representativePitch(*analysis, 0, analysis->numSamples) << " Hz\n";
    if (auto map = p.getRegionMap())
        std::cout << "grain zone " << map->grainZoneStart << " - " << map->grainZoneEnd << "\n";
    for (const float grainOn : { 0.0f, 1.0f })
    for (const int method : { 0, 1, 2, 3 })
    {
        if (method == 3 && grainOn > 0.5f)
            continue;
        setParam(p, params::resynthNoise, method == 3 ? 0.0f : 100.0f);   // 3：Resynth で NOISE 0%（倍音だけ）
        setParam(p, params::grain, grainOn);
        setParam(p, params::playback, (float) juce::jmin(2, method));
        madizer::test::pumpMessages(10);
        for (const int note : { 60, 72 })
            for (int press = 0; press < (grainOn > 0.5f ? 6 : 1); ++press)
            {
                juce::AudioBuffer<float> held(1, 512 * 91);
                auto first = process(p, 512, noteOn(note));
                held.copyFrom(0, 0, first, 0, 0, 512);
                double late = 0.0;
                for (int b = 0; b < 90; ++b)   // 約 1 秒押し続ける。そのあいだも画面の送りを回す
                {
                    auto out = process(p, 512);
                    held.copyFrom(0, 512 * (b + 1), out, 0, 0, 512);
                    if (b >= 60)
                        late = std::max(late, (double) out.getMagnitude(0, 0, 512));
                    if (b % 5 == 0)
                        madizer::test::pumpMessages(1);
                }
                juce::MidiBuffer off;
                off.addEvent(juce::MidiMessage::noteOff(1, note), 0);
                process(p, 512, off);
                for (int b = 0; b < 20; ++b)
                    process(p, 512);
                madizer::test::pumpMessages(2);
                madizer::AnalysisSettings measureSettings;
                measureSettings.f0Floor = 300.0;
                measureSettings.f0Ceil = 2000.0;
                const auto a = madizer::analyse(held, 48000.0, measureSettings);
                if (grainOn < 0.5f && note == 72 && a != nullptr)
                {
                    std::cout << "  track:";
                    for (int f = 0; f < juce::jmin(40, (int) a->f0.size()); ++f)
                        std::cout << " " << juce::roundToInt(a->f0[(size_t) f]);
                    std::cout << "\n  rms dB:";
                    for (int f = 0; f < 40; ++f)
                        std::cout << " " << juce::roundToInt(juce::Decibels::gainToDecibels(held.getRMSLevel(0, f * 240, 240), -99.0f));
                    std::cout << "\n";
                }
                std::cout << "grain " << grainOn << " method " << method << " note " << note << " press " << press << ": F0 "
                          << (a != nullptr ? madizer::representativePitch(*a, 0, held.getNumSamples()) : 0.0f) << " Hz, peak after 0.7 s " << late
                          << ", material v" << p.getMaterial()->version
                          << ", analysis v" << (p.getAnalysis() != nullptr ? p.getAnalysis()->materialVersion : -99) << "\n";
            }
    }
}

TEST_CASE("loading without analysing does not start one", "[processor]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto file = sineWav(220.0);
    MadizerAudioProcessor p;
    REQUIRE(p.loadMaterialFile(file, false));
    REQUIRE_FALSE(p.isAnalysing());
    REQUIRE_FALSE(p.getAnalysisWorker().isBusy());
    REQUIRE(p.getAnalysis() == nullptr);
    file.deleteFile();
}
#endif
