// 見本の画面とパラメータのつなぎ（D-080）。計画 2026-12-11-phase1-engine.md の Task 6
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestHelpers.h"
#include "gui/Demo.h"
#include "plugin/Parameters.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

using Catch::Approx;
namespace params = madizer::params;

namespace
{
void setParam(MadizerAudioProcessor& p, const char* id, float value)
{
    auto* param = p.getState().getParameter(id);
    param->setValueNotifyingHost(param->convertTo0to1(value));
}

float paramValue(MadizerAudioProcessor& p, const char* id)
{
    return p.getState().getRawParameterValue(id)->load();
}

juce::Slider& layerKnob(MadizerAudioProcessorEditor& e, const char* id)
{
    return e.getMainPage().getLayerPanel().knob(id).getSlider();
}

bool hasLabelText(juce::Component& c, const juce::String& text)
{
    if (auto* label = dynamic_cast<juce::Label*>(&c); label != nullptr && label->getText() == text)
        return true;
    for (auto* child : c.getChildren())
        if (hasLabelText(*child, text))
            return true;
    return false;
}
} // namespace

TEST_CASE("knobs drive parameters", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    layerKnob(editor, "oct").setValue(2.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::oct) == Approx(2.0f));
    editor.getHeader().master->getSlider().setValue(-6.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::master) == Approx(-6.0f));
    editor.getBottom().getVoices().setSelectedId(4, juce::sendNotificationSync);
    REQUIRE(juce::roundToInt(paramValue(processor, params::voices)) == 2);   // 1, 2, 4 の 3 番目
}

TEST_CASE("parameter changes while the editor is closed are kept when it opens", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    {
        MadizerAudioProcessorEditor editor(processor);   // 閉じるときに写しができる
        layerKnob(editor, "oct").setValue(1.0, juce::sendNotificationSync);
    }
    REQUIRE(!processor.getEditorSnapshot().isVoid());
    setParam(processor, params::oct, 3.0f);
    setParam(processor, params::attack, 100.0f);
    MadizerAudioProcessorEditor editor(processor);
    REQUIRE(layerKnob(editor, "oct").getValue() == Approx(3.0));
    REQUIRE(paramValue(processor, params::oct) == Approx(3.0f));
    REQUIRE(editor.getMainPage().getEnvPanel().getSet(0).attack == Approx(100.0));
    REQUIRE(paramValue(processor, params::attack) == Approx(100.0f));
}

TEST_CASE("env set A follows parameters both ways", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& env = editor.getMainPage().getEnvPanel();

    setParam(processor, params::attack, 100.0f);
    editor.getBridge().sync();
    REQUIRE(env.getSet(0).attack == Approx(100.0));

    auto e = env.getSet(0);
    e.release = 250.0;
    e.decayCurve = -3.0;
    env.setSet(0, e);
    editor.getBridge().sync();
    REQUIRE(paramValue(processor, params::release) == Approx(250.0f));
    REQUIRE(paramValue(processor, params::decayCurve) == Approx(-3.0f));

    // セット B はパラメータにつながない（リージョンの並びで鳴らす。M1）
    auto other = env.getSet(1);
    other.attack = 999.0;
    env.setSet(1, other);
    editor.getBridge().sync();
    REQUIRE(paramValue(processor, params::attack) == Approx(100.0f));
}

TEST_CASE("ENV 2 to 4 keep their own values and do not touch ENV 1 (M5)", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& env = editor.getMainPage().getEnvPanel();
    const auto envOne = env.getSet(0);
    env.selectEnv(1);   // ENV 2
    env.getKnob(0).setValue(321.0, juce::sendNotificationSync);
    editor.getBridge().sync();
    REQUIRE(env.getSet(madizer::gui::EnvPanel::firstModEnv).attack == Approx(321.0));
    REQUIRE(env.getSet(0).attack == Approx(envOne.attack));
    REQUIRE(paramValue(processor, params::attack) == Approx((float) envOne.attack));
    // ENV 2 を出している間にスライスのセットが変わっても、つまみは ENV 2 のまま
    env.showSet(1, 0);
    REQUIRE(env.getKnob(0).getValue() == Approx(321.0));
    env.selectEnv(0);
    REQUIRE(env.getKnob(0).getValue() == Approx(env.getSet(1).attack));
    // エンジンへ送る
    editor.pushModMap();
    REQUIRE(processor.getModMap() != nullptr);
    REQUIRE(processor.getModMap()->envs[0].attackSec == Approx(0.321f));
}

TEST_CASE("MATRIX links and macros reach the engine (M5)", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& matrix = editor.getModulationHub().matrix;
    matrix.connect("MACRO 3", "layer1.crs", 0.25);
    matrix.connect("LFO 2", "layer1.pan", -0.5);
    matrix.find("LFO 2", "layer1.pan")->bipolar = true;
    matrix.connect("ENV 2", "layer1.fin");
    matrix.find("ENV 2", "layer1.fin")->bypass = true;   // バイパスの行は送らない
    matrix.connect("LFO 1", "glide");                    // ポルタメントがまだないので送らない
    editor.pushModMap();
    const auto map = processor.getModMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->links.size() == 2);
    REQUIRE(map->links[0] == madizer::ModLinkSpec { (madizer::ModSource) 2, madizer::ModTarget::crs, 0.25f, false });
    REQUIRE(map->links[1].bipolar);
    REQUIRE(map->links[1].amount == Approx(-0.5f));
    // LFO の形は画面の形を表にしたもの
    REQUIRE(map->lfos[0].table[64] == Approx(editor.getMainPage().getLfoPanel().shapeOf(0).valueAt(0.25)).margin(1e-5));

    editor.getBottom().getMacros().knob(2).getSlider().setValue(40.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::macroId(2).toRawUTF8()) == Approx(40.0f));
}

TEST_CASE("selecting a layer rebinds the LAYER knobs and their modulation targets (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    page.selectLayer(1);
    layerKnob(editor, "oct").setValue(2.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::layerId(params::oct, 1).toRawUTF8()) == Approx(2.0f));
    REQUIRE(paramValue(processor, params::oct) == Approx(0.0f));
    REQUIRE(page.getLayerPanel().knob("fin").getModTarget() == "layer2.fin");
    page.getLayerPanel().getPlayback().setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE(juce::roundToInt(paramValue(processor, params::layerId(params::playback, 1).toRawUTF8())) == 1);
    page.selectLayer(0);
    REQUIRE(layerKnob(editor, "oct").getValue() == Approx(0.0));
    REQUIRE(page.getLayerPanel().knob("fin").getModTarget() == "layer1.fin");
    // 電源ボタンはオンオフのパラメータ
    page.getLayerList().getPower(2).setToggleState(true, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::layerOnId(2).toRawUTF8()) == 1.0f);
}

TEST_CASE("slices and PRE chains belong to each layer, the step list is shared (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    auto& model = page.getModel();
    model.region(0).settings.tune = 5.0f;
    model.steps = { { 0 }, { 2, 1 } };
    auto& source = *editor.getPrePage().allChains()[0];
    const int sourceSteps = source.size();
    source.add(madizer::gui::PreOp::reverse, madizer::gui::PreStage::source);

    page.selectLayer(3);
    REQUIRE(model.region(0).settings.tune == Approx(0.0f));
    REQUIRE(model.steps == madizer::StepList { { 0 }, { 2, 1 } });
    REQUIRE(editor.getPrePage().allChains()[0]->size() == sourceSteps);

    page.selectLayer(0);
    REQUIRE(model.region(0).settings.tune == Approx(5.0f));
    REQUIRE(editor.getPrePage().allChains()[0]->size() == sourceSteps + 1);
}

TEST_CASE("the region map goes to the shown layer (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    auto a = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    auto b = madizer::test::writeTempWav(madizer::test::sine(330.0, 48000.0, 24000), 48000.0);
    REQUIRE(processor.loadMaterialFile(a, false, 0));
    REQUIRE(processor.loadMaterialFile(b, false, 1));
    MadizerAudioProcessorEditor editor(processor);
    editor.pushRegionMap();
    const auto first = processor.getRegionMap(0);
    editor.getMainPage().selectLayer(1);
    editor.pushRegionMap();
    REQUIRE(processor.getRegionMap(0) == first);   // レイヤー 1 の並びは替わらない
    REQUIRE(processor.getRegionMap(1) != nullptr);
    REQUIRE(processor.getRegionMap(1)->regions.back().end <= 24000);
    a.deleteFile();
    b.deleteFile();
}

TEST_CASE("A/B keeps the parameters of every layer and the shown layer (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    page.selectLayer(2);
    layerKnob(editor, "sem").setValue(5.0, juce::sendNotificationSync);
    editor.switchAb(1);   // B は A の写しから始まる
    page.selectLayer(0);
    layerKnob(editor, "sem").setValue(-3.0, juce::sendNotificationSync);
    page.selectLayer(2);
    layerKnob(editor, "sem").setValue(7.0, juce::sendNotificationSync);
    page.selectLayer(1);
    editor.switchAb(0);
    REQUIRE(page.getCurrentLayer() == 2);
    REQUIRE(paramValue(processor, params::layerId(params::sem, 2).toRawUTF8()) == Approx(5.0f));
    REQUIRE(paramValue(processor, params::sem) == Approx(0.0f));
    REQUIRE(layerKnob(editor, "sem").getValue() == Approx(5.0));
    editor.switchAb(1);
    REQUIRE(page.getCurrentLayer() == 1);
    REQUIRE(paramValue(processor, params::layerId(params::sem, 2).toRawUTF8()) == Approx(7.0f));
    REQUIRE(paramValue(processor, params::sem) == Approx(-3.0f));
}

TEST_CASE("opening the editor on layer 3 keeps parameter changes made while it was closed (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    {
        MadizerAudioProcessorEditor editor(processor);
        editor.getMainPage().selectLayer(2);
        layerKnob(editor, "oct").setValue(1.0, juce::sendNotificationSync);
        editor.getMainPage().getLayerPanel().getPlayback().setSelectedItemIndex(2, juce::sendNotificationSync);
    }
    const auto oct3 = params::layerId(params::oct, 2);
    const auto playback3 = params::layerId(params::playback, 2);
    setParam(processor, oct3.toRawUTF8(), -2.0f);
    setParam(processor, playback3.toRawUTF8(), 1.0f);
    {
        MadizerAudioProcessorEditor editor(processor);
        REQUIRE(editor.getMainPage().getCurrentLayer() == 2);
        REQUIRE(paramValue(processor, oct3.toRawUTF8()) == Approx(-2.0f));
        REQUIRE(juce::roundToInt(paramValue(processor, playback3.toRawUTF8())) == 1);
        REQUIRE(layerKnob(editor, "oct").getValue() == Approx(-2.0));

        // DAW がプロジェクトを開いたとき（onSnapshotRestored）も同じ。写しはレイヤー 3、今はレイヤー 1 を出している
        juce::MemoryBlock data;
        processor.getStateInformation(data);
        editor.getMainPage().selectLayer(0);
        setParam(processor, oct3.toRawUTF8(), 3.0f);
        auto xml = processor.getXmlFromBinary(data.getData(), (int) data.getSize());
        REQUIRE(xml != nullptr);
        xml->setAttribute(oct3, 3.0);   // 保存したパラメータも 3 にしておく（写しの値は -2）
        for (auto* child : xml->getChildIterator())
            if (child->getStringAttribute("id") == oct3)
                child->setAttribute("value", 3.0);
        juce::MemoryBlock edited;
        juce::AudioProcessor::copyXmlToBinary(*xml, edited);
        processor.setStateInformation(edited.getData(), (int) edited.getSize());
        REQUIRE(editor.getMainPage().getCurrentLayer() == 2);
        REQUIRE(paramValue(processor, oct3.toRawUTF8()) == Approx(3.0f));
        REQUIRE(layerKnob(editor, "oct").getValue() == Approx(3.0));
    }
}

TEST_CASE("MODE and the step list are global, also while an empty layer is shown (M6c)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    auto a = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    REQUIRE(processor.loadMaterialFile(a, false, 0));
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    page.selectLayer(1);   // 素材のないレイヤー
    page.getSequencePanel().setMode(2);
    editor.pushModMap();
    REQUIRE(processor.getModMap()->mode == madizer::PlayMode::nearestPitch);
    page.getSequencePanel().setMode(1);
    page.getModel().makeStepsFromSlices(1);   // AUTO と同じ（レイヤー 2 のスライス）
    editor.pushModMap();
    REQUIRE(processor.getModMap()->mode == madizer::PlayMode::sequence);
    REQUIRE(processor.getModMap()->steps.front().front() == madizer::StepSlice { 0, 1 });
    page.selectLayer(0);   // レイヤーを替えてもステップ列はそのまま
    REQUIRE(page.getModel().steps.front().front() == madizer::StepSlice { 0, 1 });
    a.deleteFile();
}

TEST_CASE("env set B is sent with the modulation for every layer (M6b)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& env = editor.getMainPage().getEnvPanel();
    auto b = env.getSet(1);
    b.attack = 432.0;
    env.setSet(1, b);
    editor.getMainPage().selectLayer(3);
    editor.pushModMap();
    REQUIRE(processor.getModMap()->hasEnvB);
    REQUIRE(processor.getModMap()->envB.attackSec == Approx(0.432f));
}

TEST_CASE("env set B reaches the region map, and each slice keeps its own set", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    auto file = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    REQUIRE(processor.loadMaterialFile(file, false));
    MadizerAudioProcessorEditor editor(processor);
    auto& env = editor.getMainPage().getEnvPanel();
    auto b = env.getSet(1);
    b.attack = 777.0;
    env.setSet(1, b);
    auto& model = editor.getMainPage().getModel();
    model.region(1).settings.envSet = 1;
    editor.pushRegionMap();
    const auto map = processor.getRegionMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->envB.attackSec == Approx(0.777f));
    REQUIRE(map->regions[1].envSet == 1);
    REQUIRE(paramValue(processor, params::attack) != Approx(777.0f));
    file.deleteFile();
}

TEST_CASE("inactive A/B slot survives closing the editor", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    {
        MadizerAudioProcessorEditor editor(processor);
        layerKnob(editor, "oct").setValue(1.0, juce::sendNotificationSync);
        editor.switchAb(1);
        layerKnob(editor, "oct").setValue(2.0, juce::sendNotificationSync);
    }
    MadizerAudioProcessorEditor editor(processor);
    REQUIRE(editor.getHeader().ab.getSelected() == 1);
    REQUIRE(layerKnob(editor, "oct").getValue() == Approx(2.0));
    editor.switchAb(0);
    REQUIRE(layerKnob(editor, "oct").getValue() == Approx(1.0));
    REQUIRE(paramValue(processor, params::oct) == Approx(1.0f));
}

TEST_CASE("inactive A/B slot survives saving the project", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor processor;
        MadizerAudioProcessorEditor editor(processor);
        layerKnob(editor, "sem").setValue(5.0, juce::sendNotificationSync);
        editor.switchAb(1);
        layerKnob(editor, "sem").setValue(-5.0, juce::sendNotificationSync);
        editor.storeSnapshot();
        processor.getStateInformation(saved);
    }
    MadizerAudioProcessor processor;
    processor.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(paramValue(processor, params::sem) == Approx(-5.0f));
    MadizerAudioProcessorEditor editor(processor);
    editor.switchAb(0);
    REQUIRE(paramValue(processor, params::sem) == Approx(5.0f));
}

TEST_CASE("knob text keeps the knob format", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& vol = editor.getMainPage().getLayerPanel().knob("vol");
    vol.getSlider().setValue(-3.5, juce::sendNotificationSync);
    REQUIRE(hasLabelText(vol, "-3.5 dB"));
    REQUIRE(paramValue(processor, params::vol) == Approx(-3.5f));
}

TEST_CASE("state restored while the editor is open reaches the editor", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::MemoryBlock saved;
    {
        MadizerAudioProcessor processor;
        setParam(processor, params::crs, 7.0f);
        setParam(processor, params::sustain, 0.4f);
        processor.getStateInformation(saved);
    }
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    processor.setStateInformation(saved.getData(), (int) saved.getSize());
    REQUIRE(layerKnob(editor, "crs").getValue() == Approx(7.0));
    REQUIRE(editor.getMainPage().getEnvPanel().getSet(0).sustain == Approx(0.4));
}

TEST_CASE("the editor starts empty: no material, not sliced, one layer, no steps, default ENV (M7)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    auto& model = page.getModel();
    REQUIRE(model.isWhole());
    REQUIRE(model.size() == 1);
    REQUIRE(model.steps.empty());
    for (float p : model.peaks)
        REQUIRE(p == 0.0f);   // 見本の波形は出さない
    // 分け直しても、素材がなければ全体で 1 つ。ループ候補もない
    model.reslice(madizer::gui::SampleModel::transient);
    REQUIRE(model.size() == 1);
    REQUIRE(model.loopCandidates(0).empty());
    for (int l = 0; l < 4; ++l)
        REQUIRE(page.getLayerList().getName(l) == "(empty)");
    REQUIRE(page.getLayerList().getPower(0).getToggleState());
    REQUIRE_FALSE(page.getLayerList().getPower(1).getToggleState());
    const auto a = page.getEnvPanel().getSet(0), b = page.getEnvPanel().getSet(1);
    REQUIRE(b.attack == Approx(a.attack));
    REQUIRE(b.sustain == Approx(a.sustain));
    REQUIRE(editor.getPrePage().allChains().size() == 2);   // SOURCE と、スライス 1 つ
    REQUIRE(editor.getPrePage().allChains()[1]->size() == 0);
}

#include "NativePump.h"   // JUCE のあとに（JUCE_WINDOWS を使う）

#if JUCE_WINDOWS
TEST_CASE("without the demo content, SLICE BY follows the model through reopening, A/B and loading (M7)", "[binding][layers]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const juce::ScopedValueSetter<bool> noDemo(madizer::gui::demo::enabled(), false);
    MadizerAudioProcessor processor;
    const auto methodBox = [](MadizerAudioProcessorEditor& e) {
        juce::ComboBox* found = nullptr;
        std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
            if (c.getComponentID() == "slice-method")
                found = dynamic_cast<juce::ComboBox*>(&c);
            for (auto* child : c.getChildren())
                walk(*child);
        };
        walk(e);
        REQUIRE(found != nullptr);
        return found;
    };
    {
        MadizerAudioProcessorEditor editor(processor);
        REQUIRE(methodBox(editor)->getSelectedItemIndex() == madizer::gui::SampleModel::none);
        REQUIRE(editor.getMainPage().getModel().getMethod() == madizer::gui::SampleModel::none);
    }
    MadizerAudioProcessorEditor editor(processor);   // 写しを通して開き直す
    auto& model = editor.getMainPage().getModel();
    REQUIRE(model.isWhole());
    REQUIRE(methodBox(editor)->getSelectedItemIndex() == madizer::gui::SampleModel::none);
    editor.switchAb(1);
    editor.switchAb(0);
    REQUIRE(model.isWhole());
    REQUIRE(methodBox(editor)->getSelectedItemIndex() == madizer::gui::SampleModel::none);

    // 平らな波形のまま描いても落ちない
    editor.setSize(editor.getWidth(), editor.getHeight());
    REQUIRE(editor.createComponentSnapshot(editor.getLocalBounds()).isValid());

    // 画面から読む → 切り取り窓をそのまま閉じる → 解析が届くと今の分け方（None）で分け直す：全体で 1 つのまま
    auto file = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    editor.getMainPage().getWaveform().onFileChosen(file);
    editor.getCropWindow().onCancel();
    for (int k = 0; k < 20 && ! processor.isAnalysisQueueIdle(); ++k)
    {
        REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
        madizer::test::pumpMessages();
    }
    REQUIRE(processor.getAnalysis() != nullptr);
    REQUIRE(model.getMethod() == methodBox(editor)->getSelectedItemIndex());
    REQUIRE(model.isWhole());
    // SLICE BY を Transient にすると解析から分かれる
    methodBox(editor)->setSelectedItemIndex(madizer::gui::SampleModel::transient, juce::sendNotificationSync);
    REQUIRE(model.getMethod() == madizer::gui::SampleModel::transient);
    REQUIRE(editor.createComponentSnapshot(editor.getLocalBounds()).isValid());
    file.deleteFile();
}
#endif

TEST_CASE("the STRETCH button sets the layer's parameter and shows SPEED and the formant knobs (2026-12-12)", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& panel = editor.getMainPage().getLayerPanel();
    REQUIRE(panel.getPlayback().getSelectedItemIndex() == 0);   // Resample
    REQUIRE(panel.getStretch().isVisible());
    REQUIRE_FALSE(panel.knob("speed").isVisible());
    REQUIRE_FALSE(panel.knob("shift").isEnabled());   // リサンプル再生ではフォルマントが効かない

    panel.getStretch().setToggleState(true, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::stretch) == 1.0f);
    REQUIRE(panel.knob("speed").isVisible());
    REQUIRE(panel.knob("shift").isEnabled());
    REQUIRE(panel.knob("keep").isEnabled());

    // レイヤー 2 は別のパラメータ
    editor.getMainPage().selectLayer(1);
    REQUIRE_FALSE(panel.getStretch().getToggleState());
    panel.getStretch().setToggleState(true, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::layerId(params::stretch, 1).toRawUTF8()) == 1.0f);

    // PSOLA ではボタンを隠す
    panel.getPlayback().setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE_FALSE(panel.getStretch().isVisible());
}

TEST_CASE("the GRAIN page sets the layer's grain parameters and disables STRETCH (2026-12-12)", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& panel = editor.getMainPage().getLayerPanel();
    REQUIRE(panel.getPage() == 0);
    REQUIRE(panel.knob("oct").isVisible());
    REQUIRE_FALSE(panel.knob("grainsize").isVisible());

    panel.showPage(1);
    REQUIRE_FALSE(panel.knob("oct").isVisible());
    // 初期は PERIOD（1 周期の粒。2026-12-12 夜）：PERIOD のつまみだけ
    REQUIRE(panel.getGrainPeriod().getToggleState());
    REQUIRE(panel.knob("grainmelt").isVisible());
    REQUIRE_FALSE(panel.knob("grainsize").isVisible());
    panel.knob("grainmelt").getSlider().setValue(200.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grainMelt) == Approx(200.0f).margin(1.0f));
    panel.getGrainSeam().setToggleState(false, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grainSeam) == 0.0f);
    // CLOUD に切り替えると SIZE・DENSITY
    panel.getGrainPeriod().setToggleState(false, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grainPeriod) == 0.0f);
    REQUIRE_FALSE(panel.knob("grainmelt").isVisible());
    REQUIRE(panel.knob("grainsize").isVisible());
    REQUIRE(panel.getGrain().isVisible());
    REQUIRE(panel.knob("grainsize").getModTarget() == "layer1.grainsize");

    panel.getGrain().setToggleState(true, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grain) == 1.0f);
    REQUIRE(panel.knob("speed").isVisible());           // 長さは SPEED
    REQUIRE_FALSE(panel.getStretch().isEnabled());     // GRAIN がオンなら STRETCH は効かない
    panel.knob("graindensity").getSlider().setValue(60.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grainDensity) == Approx(60.0f).margin(0.5f));
    panel.getGrainSync().setToggleState(true, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::grainSync) == 1.0f);

    // レイヤー 2 は別のパラメータ
    editor.getMainPage().selectLayer(1);
    REQUIRE_FALSE(panel.getGrain().getToggleState());
    REQUIRE(panel.knob("grainsize").getModTarget() == "layer2.grainsize");
    panel.knob("grainsize").getSlider().setValue(200.0, juce::sendNotificationSync);
    REQUIRE(paramValue(processor, params::layerId(params::grainSize, 1).toRawUTF8()) == Approx(200.0f).margin(1.0f));
    REQUIRE(paramValue(processor, params::grainSize) == Approx(80.0f).margin(0.5f));

    // PSOLA・Resynth でも使える（D-104、2026-12-13）。波形テーブルでは使えない
    panel.getPlayback().setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE(panel.knob("grainsize").isEnabled());
    REQUIRE(panel.getGrain().isEnabled());
    panel.getPlayback().setSelectedItemIndex(2, juce::sendNotificationSync);
    REQUIRE(panel.getGrain().isEnabled());
    panel.getPlayback().setSelectedItemIndex(3, juce::sendNotificationSync);
    REQUIRE_FALSE(panel.knob("grainsize").isEnabled());
    REQUIRE_FALSE(panel.getGrain().isEnabled());
}

TEST_CASE("a snapshot saved before widgets were added does not shift values into other widgets (2026-12-12)", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& lfoRate = editor.getMainPage().getLayerPanel().knob("vol").getSlider();   // つまみの値の代わり
    auto state = editor.captureState();
    // 同じ数の写しはそのまま戻る
    const double before = lfoRate.getValue();
    lfoRate.setValue(-12.0, juce::sendNotificationSync);
    editor.applyState(state, false);
    REQUIRE(lfoRate.getValue() == Approx(before));
    // 値が 1 つ少ない写し（部品を足す前に保存したもの）は当てない：ずれた値が入らない
    auto* values = state["values"].getArray();
    REQUIRE(values != nullptr);
    juce::Array<juce::var> shorter(*values);
    shorter.remove(0);
    state.getDynamicObject()->setProperty("values", shorter);
    lfoRate.setValue(-6.0, juce::sendNotificationSync);
    editor.applyState(state, false);
    REQUIRE(lfoRate.getValue() == Approx(-6.0));
}

// 手で走らせる道具：exe が残した状態（MADIZER.settings の写し）の画面の写しの数と、今の画面の数を比べる（2026-12-12）。
// 使い方：MADIZER_SETTINGS_COPY に写しのパスを入れて madizer_tests "[settings-check]"
TEST_CASE("compare a saved standalone state with the current editor", "[.][settings-check]")
{
    const auto path = juce::SystemStats::getEnvironmentVariable("MADIZER_SETTINGS_COPY", {});
    REQUIRE(path.isNotEmpty());
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::PropertiesFile::Options options;
    juce::PropertiesFile file(juce::File(path), options);
    juce::MemoryBlock data;
    REQUIRE(data.fromBase64Encoding(file.getValue("filterState")));
    MadizerAudioProcessor processor;
    processor.setStateInformation(data.getData(), (int) data.getSize());
    const auto saved = processor.getEditorSnapshot();
    MadizerAudioProcessorEditor editor(processor);
    const auto now = editor.captureState();
    const auto count = [](const juce::var& v, const char* key) { return v[key].getArray() != nullptr ? v[key].getArray()->size() : -1; };
    std::cout << "current editor: holders " << count(now, "holders") << ", values " << count(now, "values") << "\n";
    if (const auto* slots = saved["slots"].getArray())
        for (int i = 0; i < slots->size(); ++i)
            std::cout << "saved slot " << i << ": holders " << count((*slots)[i], "holders") << ", values " << count((*slots)[i], "values") << "\n";
    else
        std::cout << "no editor snapshot in the saved state\n";
}
