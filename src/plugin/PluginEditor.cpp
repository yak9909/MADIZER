#include "plugin/PluginEditor.h"
#include "gui/Palette.h"
#include "gui/Widgets.h"
#include "plugin/PluginProcessor.h"

MadizerAudioProcessorEditor::MadizerAudioProcessorEditor(MadizerAudioProcessor& processor)
    : AudioProcessorEditor(processor)
{
    setLookAndFeel(&lookAndFeel);

    addAndMakeVisible(header);
    addAndMakeVisible(tabs);
    for (auto* page : pages)
        addChildComponent(page);
    addAndMakeVisible(bottom);

    tabs.onChange = [this](int index) { showPage(index); };
    showPage(0);

    setSize(1280, 840);

    // 値・文字列の入力中以外はキーボード入力を受け取らない（D-016）
    madizer::gui::disableKeyboardFocus(*this);
}

MadizerAudioProcessorEditor::~MadizerAudioProcessorEditor()
{
    setLookAndFeel(nullptr);
}

void MadizerAudioProcessorEditor::showPage(int index)
{
    currentPage = juce::jlimit(0, (int) pages.size() - 1, index);
    for (int i = 0; i < (int) pages.size(); ++i)
        pages[(size_t) i]->setVisible(i == currentPage);
    tabs.setSelected(currentPage);
}

void MadizerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(madizer::gui::palette::background);
}

void MadizerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();
    header.setBounds(area.removeFromTop(52));
    tabs.setBounds(area.removeFromTop(44));
    bottom.setBounds(area.removeFromBottom(140));
    for (auto* page : pages)
        page->setBounds(area);
}
