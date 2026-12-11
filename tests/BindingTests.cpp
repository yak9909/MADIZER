// 見本の画面とパラメータのつなぎ（D-080）。計画 2026-12-11-phase1-engine.md の Task 6
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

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
    REQUIRE(editor.getMainPage().getEnvPanel().getSet(editor.getMainPage().getEnvPanel().getShownSet()).attack == Approx(100.0));
    REQUIRE(paramValue(processor, params::attack) == Approx(100.0f));
}

TEST_CASE("the shown env set follows parameters both ways", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& env = editor.getMainPage().getEnvPanel();

    setParam(processor, params::attack, 100.0f);
    editor.getBridge().sync();
    REQUIRE(env.getSet(env.getShownSet()).attack == Approx(100.0));

    auto e = env.getSet(env.getShownSet());
    e.release = 250.0;
    e.decayCurve = -3.0;
    env.setSet(env.getShownSet(), e);
    editor.getBridge().sync();
    REQUIRE(paramValue(processor, params::release) == Approx(250.0f));
    REQUIRE(paramValue(processor, params::decayCurve) == Approx(-3.0f));

    // 画面に出ていないセットはパラメータにつながない
    auto other = env.getSet(1 - env.getShownSet());
    other.attack = 999.0;
    env.setSet(1 - env.getShownSet(), other);
    editor.getBridge().sync();
    REQUIRE(paramValue(processor, params::attack) == Approx(100.0f));
}

TEST_CASE("selecting a slice with another env set makes that set sound", "[binding]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = editor.getMainPage();
    auto& env = page.getEnvPanel();
    auto& model = page.getModel();
    // 今と違うセットを使うスライスを探して選ぶ
    int other = -1;
    for (int i = 0; i < model.size() && other < 0; ++i)
        if (model.region(i).settings.envSet != env.getShownSet())
            other = i;
    REQUIRE(other >= 0);
    const int otherSet = model.region(other).settings.envSet;
    auto e = env.getSet(otherSet);
    e.attack = 777.0;
    env.setSet(otherSet, e);
    model.select(other);
    page.refreshSelection();
    REQUIRE(env.getShownSet() == otherSet);
    editor.getBridge().sync();
    REQUIRE(paramValue(processor, params::attack) == Approx(777.0f));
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
    REQUIRE(editor.getMainPage().getEnvPanel().getSet(editor.getMainPage().getEnvPanel().getShownSet()).sustain == Approx(0.4));
}
