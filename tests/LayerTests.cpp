// レイヤー 4 つ（M6a）：レイヤーごとの素材・設定・つなぐ先・保存・解析の順番待ち
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "core/Engine.h"
#include "plugin/Parameters.h"
#include "plugin/PluginProcessor.h"
#include "NativePump.h"   // JUCE のあとに（JUCE_WINDOWS を使う）

using namespace madizer;
using Catch::Approx;
namespace params = madizer::params;

namespace
{
constexpr double sr = 48000.0;

MaterialPtr sineAt(double hz)
{
    return test::makeMaterial(test::sine(hz, sr, (int) sr), sr);
}

juce::MidiBuffer noteOn60()
{
    juce::MidiBuffer b;
    b.addEvent(juce::MidiMessage::noteOn(1, 60, (juce::uint8) 100), 0);
    return b;
}

juce::AudioBuffer<float> render(Engine& e, int samples, const juce::MidiBuffer& midi = {})
{
    juce::AudioBuffer<float> out(2, samples);
    e.process(out, midi);
    return out;
}

void setParam(MadizerAudioProcessor& p, const juce::String& id, float value)
{
    auto* param = p.getState().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}
} // namespace

TEST_CASE("only layer 1 sounds until another layer is switched on", "[core][layers]")
{
    Engine e;
    e.prepare(sr, 512);
    e.setMaterial(sineAt(440.0), 0);
    e.setMaterial(sineAt(660.0), 1);
    render(e, 512, noteOn60());
    REQUIRE(e.activeVoiceCount() == 1);

    Engine both;
    both.prepare(sr, 512);
    both.setMaterial(sineAt(440.0), 0);
    both.setMaterial(sineAt(660.0), 1);
    both.setLayerEnabled(1, true);
    render(both, 512, noteOn60());
    REQUIRE(both.activeVoiceCount() == 2);
}

TEST_CASE("each layer uses its own material, pitch and unison", "[core][layers]")
{
    Engine e;
    e.prepare(sr, 512);
    e.setMaterial(sineAt(440.0), 0);
    e.setMaterial(sineAt(660.0), 1);
    e.setLayerEnabled(0, false);
    e.setLayerEnabled(1, true);
    PitchSettings octaveDown;
    octaveDown.octave = -1;
    e.setPitchSettings(octaveDown, 1);
    e.setUnison({ 3, 0.0f, 0.0f, 0.0f }, 1);
    auto out = render(e, 12000, noteOn60());
    REQUIRE(e.activeVoiceCount() == 3);
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(330.0).margin(1.5));
}

TEST_CASE("a link to layer2.crs moves only layer 2", "[core][layers][modulation]")
{
    Engine e;
    e.prepare(sr, 512);
    e.setMaterial(sineAt(440.0), 0);
    e.setMaterial(sineAt(440.0), 1);
    e.setLayerEnabled(0, false);
    e.setLayerEnabled(1, true);
    auto map = std::make_shared<ModMap>();
    map->links.push_back({ ModSource::macro1, layerTarget(1, ModTarget::crs), 12.0f / 128.0f, false });
    map->links.push_back({ ModSource::macro1, ModTarget::crs, -12.0f / 128.0f, false });   // レイヤー 1 は鳴っていない
    e.setModMap(map);
    e.setMacros({ 1.0f });
    auto out = render(e, 12000, noteOn60());
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(880.0).margin(2.0));
    REQUIRE(modTargetFromName("layer3.shift") == layerTarget(2, ModTarget::shift));
}

TEST_CASE("sequence steps play (layer, slice) pairs across layers (D-038)", "[core][layers]")
{
    Engine e;
    e.prepare(sr, 512);
    e.setMaterial(sineAt(440.0), 0);
    e.setMaterial(sineAt(660.0), 1);
    e.setLayerEnabled(1, true);
    auto sliced = [] {
        auto m = std::make_shared<RegionMap>();
        m->sliced = true;
        for (int i = 0; i < 2; ++i)
        {
            RegionSpec r;
            r.start = r.playStart = i * 20000;
            r.end = (i + 1) * 20000;
            m->regions.push_back(r);
        }
        return m;
    };
    e.setRegionMap(sliced(), 0);
    e.setRegionMap(sliced(), 1);
    auto map = std::make_shared<ModMap>();
    map->hasPlayMode = true;
    map->mode = PlayMode::sequence;
    map->steps = { { StepSlice { 1, 1 } }, { StepSlice { 0, 0 }, StepSlice { 1, 1 } }, { StepSlice { 5, 1 } } };
    e.setModMap(map);
    auto first = render(e, 12000, noteOn60());
    REQUIRE(e.activeVoiceCount() == 1);
    REQUIRE(test::estimateFrequency(first, sr, 2000) == Approx(660.0).margin(2.0));   // レイヤー 2 のスライス 2
    juce::MidiBuffer off;
    off.addEvent(juce::MidiMessage::allNotesOff(1), 0);
    render(e, 2400, off);   // 30 ms より空ける（和音の同じステップにしない）
    render(e, 64, noteOn60());
    REQUIRE(e.activeVoiceCount() == 2);   // 重ねたステップ
    render(e, 2400, off);   // 30 ms より空ける（和音の同じステップにしない）
    render(e, 64, noteOn60());
    REQUIRE(e.activeVoiceCount() == 0);   // 数を超えた番号は鳴らさない（D-035）
    // オフのレイヤーのステップは鳴らさない
    e.setLayerEnabled(1, false);
    render(e, 64, noteOn60());
    REQUIRE(e.activeVoiceCount() == 0);
}

TEST_CASE("layer parameters reach the engine", "[processor][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor p;
    auto a = test::writeTempWav(test::sine(440.0, sr, (int) sr), sr);
    auto b = test::writeTempWav(test::sine(660.0, sr, (int) sr), sr);
    REQUIRE(p.loadMaterialFile(a, false, 0));
    REQUIRE(p.loadMaterialFile(b, false, 1));
    setParam(p, params::layerOnId(0), 0.0f);
    setParam(p, params::layerOnId(1), 1.0f);
    setParam(p, params::layerId(params::oct, 1), 1.0f);
    setParam(p, params::attack, 0.0f);
    p.prepareToPlay(sr, 512);
    juce::AudioBuffer<float> out(2, 12000);
    auto midi = noteOn60();
    p.processBlock(out, midi);
    REQUIRE(test::estimateFrequency(out, sr, 2000) == Approx(1320.0).margin(3.0));
    a.deleteFile();
    b.deleteFile();
}

TEST_CASE("layers 2 to 4 are saved and restored, and old projects open with layer 1 only", "[processor][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto a = test::writeTempWav(test::sine(440.0, sr, (int) sr), sr);
    auto b = test::writeTempWav(test::sine(660.0, sr, (int) sr), sr);
    juce::MemoryBlock data;
    {
        MadizerAudioProcessor p;
        REQUIRE(p.loadMaterialFile(a, false, 0));
        REQUIRE(p.loadMaterialFile(b, false, 2));
        REQUIRE(p.setMaterialCrop(100, 20000, 2));
        RegionMap map;
        map.sliced = true;
        RegionSpec r;
        r.start = 0;
        r.end = 5000;
        r.key = 62;
        map.regions.push_back(r);
        p.setRegionMap(map, 2);
        p.getStateInformation(data);
    }
    MadizerAudioProcessor q;
    q.setStateInformation(data.getData(), (int) data.getSize());
    REQUIRE(q.getMaterialFile(0) == a);
    REQUIRE(q.getMaterialFile(2) == b);
    REQUIRE(q.isMaterialLoaded(2));
    REQUIRE_FALSE(q.isMaterialLoaded(1));
    REQUIRE(q.getMaterialCrop(2) == juce::Range<juce::int64>(100, 20000));
    REQUIRE(q.getRegionMap(2) != nullptr);
    REQUIRE(q.getRegionMap(2)->regions.size() == 1);
    REQUIRE(q.getRegionMap(2)->regions[0].key == 62);

    // M5 までの形（layers がない）：レイヤー 1 だけ
    auto xml = q.getXmlFromBinary(data.getData(), (int) data.getSize());
    REQUIRE(xml != nullptr);
    xml->removeAttribute("layers");
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);
    MadizerAudioProcessor r;
    r.setStateInformation(old.getData(), (int) old.getSize());
    REQUIRE(r.getMaterialFile(0) == a);
    REQUIRE(r.isMaterialLoaded(0));
    REQUIRE_FALSE(r.isMaterialLoaded(2));
    REQUIRE(r.getMaterialFile(2) == juce::File());
    a.deleteFile();
    b.deleteFile();
}

#if JUCE_WINDOWS
TEST_CASE("loading layer 2 does not stop the analysis of layer 1", "[processor][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto a = test::writeTempWav(test::sine(220.0, sr, (int) sr), sr);
    auto b = test::writeTempWav(test::sine(330.0, sr, (int) sr), sr);
    MadizerAudioProcessor p;
    std::array<int, 4> arrived {};
    p.onAnalysisChanged = [&](int layer) { ++arrived[(size_t) layer]; };
    REQUIRE(p.loadMaterialFile(a, true, 0));
    REQUIRE(p.loadMaterialFile(b, true, 1));
    REQUIRE(p.isAnalysing(0));
    REQUIRE(p.isAnalysing(1));
    for (int k = 0; k < 20 && ! p.isAnalysisQueueIdle(); ++k)
    {
        REQUIRE(p.getAnalysisWorker().waitUntilIdle(60000));
        test::pumpMessages();
    }
    REQUIRE(p.isAnalysisQueueIdle());
    REQUIRE(arrived[0] == 2);   // YIN と Harvest
    REQUIRE(arrived[1] == 2);
    REQUIRE(p.getAnalysis(0) != nullptr);
    REQUIRE(p.getAnalysis(1) != nullptr);
    REQUIRE(representativePitch(*p.getAnalysis(1), 0, p.getAnalysis(1)->numSamples) == Approx(330.0f).margin(15.0f));   // レイヤー 1（220 Hz）の素材ではない
    a.deleteFile();
    b.deleteFile();
}
#endif
