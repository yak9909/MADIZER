#include "plugin/PluginProcessor.h"
#include "plugin/PluginEditor.h"

MadizerAudioProcessor::MadizerAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
}

void MadizerAudioProcessor::prepareToPlay(double, int)
{
}

bool MadizerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MadizerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
}

juce::AudioProcessorEditor* MadizerAudioProcessor::createEditor()
{
    return new MadizerAudioProcessorEditor(*this);
}

void MadizerAudioProcessor::getStateInformation(juce::MemoryBlock&)
{
}

void MadizerAudioProcessor::setStateInformation(const void*, int)
{
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MadizerAudioProcessor();
}
