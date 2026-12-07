#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class MadizerAudioProcessor;

class MadizerAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit MadizerAudioProcessorEditor(MadizerAudioProcessor& processor);
    ~MadizerAudioProcessorEditor() override = default;

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessorEditor)
};
