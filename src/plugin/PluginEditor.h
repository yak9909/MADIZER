#pragma once

#include "gui/AbSlots.h"
#include "gui/Chrome.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Modulation.h"

#include <juce_audio_processors/juce_audio_processors.h>

class MadizerAudioProcessor;

class MadizerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    public juce::DragAndDropContainer,
                                    public madizer::gui::ModulationHost
{
public:
    explicit MadizerAudioProcessorEditor(MadizerAudioProcessor& processor);
    ~MadizerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void showPage(int index);       // 0:MAIN 1:PRE 2:MOD 3:FX
    int getCurrentPage() const { return currentPage; }

    madizer::gui::ModulationHub& getModulationHub() override { return modulationHub; }

    // A/B（10 §3.9）：画面の設定一式を取り出す・戻す
    juce::var captureState();
    void applyState(const juce::var& state);
    void switchAb(int slot);
    void copySettings();
    void pasteSettings();

protected:
    void dragOperationEnded(const juce::DragAndDropTarget::SourceDetails&) override;

private:
    std::array<juce::Component*, 4> abRoots();   // A/B で出し入れする部品の根（この順に集め、この順に戻す）

    madizer::gui::MadizerLookAndFeel lookAndFeel; // 子より先に作り、後に壊す
    madizer::gui::ModulationHub modulationHub;    // つまみより先に作り、後に壊す
    juce::MidiKeyboardState keyboardState;
    madizer::gui::AbSlots abSlots;

    madizer::gui::HeaderBar header { { "MAIN", "PRE", "MOD", "FX" } };
    madizer::gui::MainPage mainPage;
    madizer::gui::PrePage prePage { mainPage.getModel(), [this] { mainPage.refreshSelection(); } };
    madizer::gui::PlaceholderPage modPage { "page-mod", "MOD", "Modulation matrix. Layout to be decided. Drag a source handle onto a knob to connect." };
    madizer::gui::PlaceholderPage fxPage { "page-fx", "FX", "Voice FX and master FX. Layout to be decided." };
    madizer::gui::BottomBar bottom { keyboardState };
    juce::TooltipWindow tooltips { this, 700 };

    std::array<juce::Component*, 4> pages { &mainPage, &prePage, &modPage, &fxPage };
    int currentPage = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessorEditor)
};
