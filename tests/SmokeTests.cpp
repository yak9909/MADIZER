#include <catch2/catch_test_macros.hpp>

#include "plugin/PluginProcessor.h"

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
