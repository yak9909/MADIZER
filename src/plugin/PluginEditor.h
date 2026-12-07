#pragma once

#include "gui/Chrome.h"
#include "gui/MadizerLookAndFeel.h"

#include <juce_audio_processors/juce_audio_processors.h>

class MadizerAudioProcessor;

class MadizerAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit MadizerAudioProcessorEditor(MadizerAudioProcessor& processor);
    ~MadizerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void showPage(int index);       // 0:MAIN 1:PRE 2:MOD 3:FX
    int getCurrentPage() const { return currentPage; }

private:
    madizer::gui::MadizerLookAndFeel lookAndFeel; // 子より先に作り、後に壊す
    juce::MidiKeyboardState keyboardState;

    madizer::gui::HeaderBar header;
    madizer::gui::PageTabs tabs { { "MAIN", "PRE", "MOD", "FX" } };
    madizer::gui::MainPage mainPage;
    madizer::gui::PlaceholderPage prePage { "page-pre", "PRE", "Pre-process chain and harmonic operations. Layout to be decided." };
    madizer::gui::PlaceholderPage modPage { "page-mod", "MOD", "MACRO, ENV, LFO and the modulation matrix. Layout to be decided." };
    madizer::gui::PlaceholderPage fxPage { "page-fx", "FX", "Voice FX and master FX. Layout to be decided." };
    madizer::gui::BottomBar bottom { keyboardState };

    std::array<juce::Component*, 4> pages { &mainPage, &prePage, &modPage, &fxPage };
    int currentPage = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessorEditor)
};
