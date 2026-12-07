#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

MadizerAudioProcessorEditor::MadizerAudioProcessorEditor(MadizerAudioProcessor& processor)
    : AudioProcessorEditor(processor)
{
    setWantsKeyboardFocus(false);
    setSize(600, 400);
}

void MadizerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black);
}

void MadizerAudioProcessorEditor::resized()
{
}
