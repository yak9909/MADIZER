// プロセッサ（パラメータ、素材、状態の保存）のテスト。計画 2026-12-11-phase1-engine.md の Task 5
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "plugin/Parameters.h"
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
