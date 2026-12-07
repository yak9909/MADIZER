#include "plugin/PluginEditor.h"
#include "gui/Layout.h"
#include "gui/Palette.h"
#include "gui/Widgets.h"
#include "plugin/PluginProcessor.h"

MadizerAudioProcessorEditor::MadizerAudioProcessorEditor(MadizerAudioProcessor& processor)
    : AudioProcessorEditor(processor)
{
    setLookAndFeel(&lookAndFeel);

    addAndMakeVisible(header);
    for (auto* page : pages)
        addChildComponent(page);
    addAndMakeVisible(bottom);

    header.tabs.onChange = [this](int index) { showPage(index); };
    showPage(0);

    setSize(madizer::gui::layout::windowW, madizer::gui::layout::windowH);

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
    header.tabs.setSelected(currentPage);
}

void MadizerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(madizer::gui::palette::window());
}

void MadizerAudioProcessorEditor::resized()
{
    using namespace madizer::gui;
    auto area = getLocalBounds();
    header.setBounds(area.removeFromTop(layout::header));
    bottom.setBounds(area.removeFromBottom(layout::bottom));
    for (auto* page : pages)
        page->setBounds(area);
}
