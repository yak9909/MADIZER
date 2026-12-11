#include <catch2/catch_test_macros.hpp>

#include "gui/Demo.h"
#include "plugin/PluginProcessor.h"

// 画面のテストの多くとスクリーンショット（[snapshot]）は見本の中身を前提に書いてある。テストでは見本を出す（M7）。
// 見本なしの最初の状態は "the editor starts empty" で確かめる
static const bool demoContentForTests = (madizer::gui::demo::enabled() = true);

TEST_CASE("processor produces silence before any material is loaded")
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    MadizerAudioProcessor p;
    p.prepareToPlay(48000.0, 512);

    juce::AudioBuffer<float> buf(2, 512);
    buf.clear();
    buf.setSample(0, 0, 1.0f);

    juce::MidiBuffer midi;
    p.processBlock(buf, midi);

    REQUIRE(buf.getMagnitude(0, 512) == 0.0f);
}
