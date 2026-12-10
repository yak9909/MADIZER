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
    header.ab.onChange = [this](int slot) { switchAb(slot); };
    header.copy.onClick = [this] { copySettings(); };
    header.paste.onClick = [this] { pasteSettings(); };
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

void MadizerAudioProcessorEditor::dragOperationEnded(const juce::DragAndDropTarget::SourceDetails&)
{
    modulationHub.dragging = {};
    modulationHub.changed();
}

// ---- A/B（10 §3.9）----
// 見本にはまだパラメータの仕組み（本番の保存形式）がないので、画面の部品の値をそのまま集める。
// 部品の並びは変わらないので、集めた順に戻せばよい。部品の中だけにある状態（スライス、ENV のセット、
// LFO 1〜6）は StateHolder から、接続の一覧はハブから出し入れする。
namespace
{
bool skipsAb(juce::Component& c)
{
    return (bool) c.getProperties().getWithDefault("ab-skip", false);
}

void collectState(juce::Component& c, juce::Array<juce::var>& holders, juce::Array<juce::var>& values)
{
    if (skipsAb(c))
        return;
    if (auto* holder = dynamic_cast<madizer::gui::StateHolder*>(&c))
        holders.add(holder->saveState());
    if (auto* slider = dynamic_cast<juce::Slider*>(&c))
        values.add(slider->getValue());
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(&c))
        values.add(combo->getSelectedItemIndex());
    else if (auto* segmented = dynamic_cast<madizer::gui::Segmented*>(&c))
        values.add(segmented->getSelected());
    else if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getClickingTogglesState())
        values.add(button->getToggleState());
    for (auto* child : c.getChildren())
        collectState(*child, holders, values);
}

void loadHolders(juce::Component& c, const juce::Array<juce::var>& holders, int& index)
{
    if (skipsAb(c))
        return;
    if (auto* holder = dynamic_cast<madizer::gui::StateHolder*>(&c); holder != nullptr && index < holders.size())
        holder->loadState(holders[index++]);
    for (auto* child : c.getChildren())
        loadHolders(*child, holders, index);
}

void loadValues(juce::Component& c, const juce::Array<juce::var>& values, int& index)
{
    if (skipsAb(c))
        return;
    const auto next = [&]() -> juce::var { return index < values.size() ? values[index++] : juce::var(); };
    if (auto* slider = dynamic_cast<juce::Slider*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            slider->setValue((double) v, juce::sendNotificationSync);
    }
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            combo->setSelectedItemIndex((int) v, juce::sendNotificationSync);
    }
    else if (auto* segmented = dynamic_cast<madizer::gui::Segmented*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            segmented->setSelected((int) v, true);
    }
    else if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getClickingTogglesState())
    {
        if (const auto v = next(); !v.isVoid())
            button->setToggleState((bool) v, juce::sendNotificationSync);
    }
    for (auto* child : c.getChildren())
        loadValues(*child, values, index);
}
} // namespace

std::array<juce::Component*, 5> MadizerAudioProcessorEditor::abRoots()
{
    return { &header, &mainPage, &prePage, &fxPage, &bottom };
}

juce::var MadizerAudioProcessorEditor::captureState()
{
    juce::Array<juce::var> holders, values;
    for (auto* root : abRoots())
        collectState(*root, holders, values);
    auto* o = new juce::DynamicObject();
    o->setProperty("holders", holders);
    o->setProperty("values", values);
    o->setProperty("modulation", modulationHub.matrix.toVar());
    return juce::var(o);
}

void MadizerAudioProcessorEditor::applyState(const juce::var& state)
{
    const auto* holders = state["holders"].getArray();
    const auto* values = state["values"].getArray();
    if (holders == nullptr || values == nullptr)
        return;
    // 先に部品の中の状態を戻し（スライスの数などが決まる）、そのあとで部品の値を戻す
    // PRE は MAIN のあと：分け直しの回数を MAIN の区切りと合わせて戻してから、スライスのチェーンを戻す
    int index = 0;
    for (auto* root : abRoots())
        loadHolders(*root, *holders, index);
    index = 0;
    for (auto* root : abRoots())
        loadValues(*root, *values, index);
    modulationHub.matrix.fromVar(state["modulation"]);
    modulationHub.changed();
    modPage.refresh();   // MOD ページは A/B の値の集め方に入れない（中身はハブと LFO の欄にある）ので、表示だけ追いつかせる
    repaint();
}

void MadizerAudioProcessorEditor::switchAb(int slot)
{
    if (slot != abSlots.getActive())
        applyState(abSlots.switchTo(slot, captureState()));
    header.ab.setSelected(abSlots.getActive());
}

void MadizerAudioProcessorEditor::copySettings()
{
    abSlots.copy(captureState());
    header.paste.setEnabled(true);
}

void MadizerAudioProcessorEditor::pasteSettings()
{
    if (abSlots.canPaste())
        applyState(abSlots.paste());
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
