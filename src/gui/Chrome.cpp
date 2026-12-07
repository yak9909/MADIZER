#include "gui/Chrome.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Neumorph.h"
#include "gui/Palette.h"

namespace madizer::gui
{
// ---- PageTabs ----
PageTabs::PageTabs(const juce::StringArray& pageNames) : Segmented(pageNames, 0)
{
    setComponentID("tabs");
    fontHeight = 13.5f;
}

// ---- HeaderBar ----
namespace
{
constexpr int headerControl = 40;  // 見出しの部品の高さ
constexpr int tabsX = 176, tabWidth = 64;
constexpr int presetWidth = 272;
constexpr int abWidth = 64, copyWidth = 64;
} // namespace

HeaderBar::HeaderBar(const juce::StringArray& pageNames) : tabs(pageNames)
{
    setComponentID("header");
    preset.addItemList({ "Init", "Voice Chop", "Talk Lead", "Octave Choir" }, 1);
    preset.setSelectedItemIndex(1, juce::dontSendNotification);
    for (auto* b : { &prevPreset, &nextPreset, &undo, &redo, &settings })
        b->raisedStyle = true;

    ab.setComponentID("ab");
    copy.setTooltip("Copy the current settings");
    paste.setTooltip("Paste the copied settings into this slot (copy on A, paste on B to copy A to B)");
    paste.setEnabled(false);
    master = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    master->setCompact(true);
    master->setComponentID("master");
    master->setModTarget("master.volume");   // グローバルのパラメータ（マスター R-1）

    for (juce::Component* c : { (juce::Component*) &tabs, (juce::Component*) &prevPreset, (juce::Component*) &nextPreset,
                                (juce::Component*) &preset, (juce::Component*) master.get(), (juce::Component*) &ab,
                                (juce::Component*) &copy, (juce::Component*) &paste, (juce::Component*) &undo,
                                (juce::Component*) &redo, (juce::Component*) &settings })
        addAndMakeVisible(c);

    // A/B の対象にしないもの（ページ、プリセットの選択、A/B そのもの）
    for (juce::Component* c : { (juce::Component*) &tabs, (juce::Component*) &preset, (juce::Component*) &ab })
        c->getProperties().set("ab-skip", true);
}

void HeaderBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(palette::panel.brighter(0.04f), 0.0f, 0.0f, palette::panel.darker(0.1f), 0.0f,
                                           area.getBottom(), false));
    g.fillRect(area);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, area.getWidth());

    // ロゴ：小さな波形の印と名前
    auto logo = getLocalBounds().withWidth(tabsX).withTrimmedLeft(layout::margin);
    const auto mark = logo.removeFromLeft(24).toFloat().withSizeKeepingCentre(24.0f, 20.0f);
    juce::Path wave;
    const float heights[] = { 0.3f, 0.7f, 1.0f, 0.5f, 0.85f, 0.35f };
    for (int i = 0; i < 6; ++i)
    {
        const float x = mark.getX() + 1.0f + (float) i * 4.0f;
        const float h = heights[i] * mark.getHeight();
        wave.addRoundedRectangle(x, mark.getCentreY() - h * 0.5f, 2.2f, h, 1.0f);
    }
    g.setColour(palette::accent.withAlpha(0.3f));
    g.strokePath(wave, juce::PathStrokeType(3.0f));
    g.setColour(palette::accent);
    g.fillPath(wave);

    g.setColour(palette::text);
    g.setFont(uiFont(20.0f, true).withExtraKerningFactor(0.06f));
    g.drawText("MADIZER", logo.withTrimmedLeft(layout::space), juce::Justification::centredLeft);
}

void HeaderBar::resized()
{
    using namespace layout;
    const int y = (getHeight() - headerControl) / 2;
    tabs.setBounds(tabsX, y, tabWidth * 4, headerControl);

    auto right = getLocalBounds().withTrimmedRight(margin).withY(y).withHeight(headerControl);
    settings.setBounds(right.removeFromRight(headerControl));
    right.removeFromRight(space);
    redo.setBounds(right.removeFromRight(headerControl));
    right.removeFromRight(space);
    undo.setBounds(right.removeFromRight(headerControl));

    // A/B と COPY・PASTE（参考画像 1 の右上と同じ並び）。その左にマスターボリューム
    right.removeFromRight(pad);
    paste.setBounds(right.removeFromRight(copyWidth));
    copy.setBounds(right.removeFromRight(copyWidth));
    right.removeFromRight(space);
    ab.setBounds(right.removeFromRight(abWidth));
    right.removeFromRight(pad);
    master->setBounds(right.removeFromRight(smallKnobW).withY((getHeight() - smallKnobW) / 2).withHeight(smallKnobW));

    // プリセットは、タブとマスターボリュームの間の空きの真ん中に置く
    const int groupWidth = headerControl + space + presetWidth + space + headerControl;
    const int freeLeft = tabs.getRight(), freeRight = master->getX();
    const int groupX = ((freeLeft + freeRight - groupWidth) / 2) / space * space;
    auto group = juce::Rectangle<int>(groupX, y, groupWidth, headerControl);
    prevPreset.setBounds(group.removeFromLeft(headerControl));
    group.removeFromLeft(space);
    preset.setBounds(group.removeFromLeft(presetWidth));
    group.removeFromLeft(space);
    nextPreset.setBounds(group);
}

// ---- MadizerKeyboard ----
MadizerKeyboard::MadizerKeyboard(juce::MidiKeyboardState& state)
    : juce::MidiKeyboardComponent(state, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setComponentID("keyboard");
    setAvailableRange(24, 83); // C0〜B4（真ん中の C＝C3 の表記）
    setScrollButtonsVisible(false);
    setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, palette::well());
    setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, palette::accent.withAlpha(0.7f));
    setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, palette::accent.withAlpha(0.25f));
    setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    setColour(juce::MidiKeyboardComponent::whiteNoteColourId, palette::text);
}

void MadizerKeyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour lineColour, juce::Colour textColour)
{
    const auto key = area.reduced(0.5f, 0.0f);
    const auto top = isKeyswitch(note) ? palette::accent.withSaturation(0.3f).brighter(0.9f) : palette::text.brighter(0.3f);
    g.setGradientFill(juce::ColourGradient(top, 0.0f, key.getY(), top.darker(0.25f), 0.0f, key.getBottom(), false));
    g.fillRoundedRectangle(key.withTrimmedTop(-4.0f), 3.0f);
    if (isDown || isOver)
    {
        g.setColour(findColour(isDown ? keyDownOverlayColourId : mouseOverKeyOverlayColourId));
        g.fillRoundedRectangle(key.withTrimmedTop(-4.0f), 3.0f);
    }
    g.setColour(lineColour);
    g.fillRect(area.withWidth(1.0f));
    if (note % 12 == 0)
    {
        g.setColour(textColour.withAlpha(0.6f));
        g.setFont(uiFont(9.5f, true));
        g.drawText(getWhiteNoteText(note), area.removeFromBottom(14.0f), juce::Justification::centred);
    }
}

void MadizerKeyboard::drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour)
{
    auto colour = isKeyswitch(note) ? palette::tabSelected : palette::raised;
    if (isDown)
        colour = palette::accent;
    else if (isOver)
        colour = colour.brighter(0.25f);
    g.setGradientFill(juce::ColourGradient(colour.brighter(0.15f), 0.0f, area.getY(), colour.darker(0.3f), 0.0f,
                                           area.getBottom(), false));
    g.fillRoundedRectangle(area.withTrimmedTop(-3.0f), 2.5f);
}

// ---- BottomBar ----
BottomBar::BottomBar(juce::MidiKeyboardState& state) : keyboard(state)
{
    setComponentID("bottom");
    for (auto* wheel : { &pitchWheel, &modWheel })
    {
        wheel->setSliderStyle(juce::Slider::LinearVertical);
        wheel->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible(wheel);
    }
    pitchWheel.setRange(-1.0, 1.0);
    pitchWheel.setValue(0.0, juce::dontSendNotification);
    pitchWheel.onDragEnd = [this] { pitchWheel.setValue(0.0); }; // 手を離すと真ん中に戻る
    modWheel.setRange(0.0, 1.0);

    for (auto [label, text] : { std::pair { &pitchLabel, "PITCH" }, { &modLabel, "MOD" } })
    {
        setupCaption(*label, text);
        label->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);
    }

    // 演奏中に動かすホイールは A/B の対象にしない
    pitchWheel.getProperties().set("ab-skip", true);
    modWheel.getProperties().set("ab-skip", true);

    glide = std::make_unique<Knob>("GLIDE", 0.0, 2000.0, 0.0, " ms");
    glide->setModTarget("glide");
    for (int n : { 1, 2, 4, 8, 16, 32, 64 })
        voices.addItem(juce::String(n) + " V", n); // 同時発音数
    voices.setTooltip("Voices");
    voices.setSelectedId(16, juce::dontSendNotification);
    voiceMode.addItemList({ "Poly", "Mono", "Legato" }, 1);
    voiceMode.setSelectedItemIndex(0, juce::dontSendNotification);

    addAndMakeVisible(macros);
    addAndMakeVisible(*glide);
    addAndMakeVisible(voices);
    addAndMakeVisible(voiceMode);
    addAndMakeVisible(keyboard);
}

void BottomBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill(juce::ColourGradient(palette::panel.darker(0.05f), 0.0f, 0.0f, palette::window().darker(0.2f), 0.0f,
                                           area.getBottom(), false));
    g.fillRect(area);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawHorizontalLine(0, 0.0f, area.getWidth());
    g.setColour(juce::Colours::white.withAlpha(0.04f));
    g.drawHorizontalLine(1, 0.0f, area.getWidth());

    neu::drawInset(g, keyboard.getBounds().toFloat().expanded(4.0f), 8.0f, palette::well(), 0.6f);
}

void BottomBar::resized()
{
    using namespace layout;
    auto area = getLocalBounds().reduced(margin);

    // 上に見出しの行を取らず、名前はホイールの下・MACRO の左に置く（10 §3.5.1）
    auto wheelColumn = [&](juce::Label& caption, juce::Slider& wheel) {
        auto column = area.removeFromLeft(40);
        caption.setBounds(column.removeFromBottom(label));
        column.removeFromBottom(space);
        wheel.setBounds(column.withSizeKeepingCentre(24, column.getHeight()));
    };
    wheelColumn(pitchLabel, pitchWheel);
    area.removeFromLeft(space);
    wheelColumn(modLabel, modWheel);
    area.removeFromLeft(pad);

    macros.setBounds(area.removeFromLeft(label + space + 4 * smallKnobW + 3 * space));
    area.removeFromLeft(pad);

    auto voice = area.removeFromRight(88 + space + knobW);
    area.removeFromRight(pad);
    keyboard.setBounds(area);
    keyboard.setKeyWidth((float) area.getWidth() / 35.0f); // 白鍵 35 本（C0〜B4）

    glide->setBounds(voice.removeFromRight(knobW).withHeight(knobH));
    voice.removeFromRight(space);
    voices.setBounds(voice.removeFromTop(row));
    voice.removeFromTop(space);
    voiceMode.setBounds(voice.removeFromTop(row));
}

// ---- PlaceholderPage ----
PlaceholderPage::PlaceholderPage(const juce::String& componentId, const juce::String& t, const juce::String& n)
    : title(t), note(n)
{
    setComponentID(componentId);
}

void PlaceholderPage::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().reduced(layout::margin).toFloat();
    neu::drawRaised(g, area, 12.0f, palette::panel, 1.0f);
    g.setColour(palette::accent);
    g.fillRoundedRectangle(area.getX() + layout::pad, area.getY() + 17.0f, 3.0f, 14.0f, 1.5f);
    g.setColour(palette::text);
    g.setFont(uiFont(14.0f, true).withExtraKerningFactor(0.08f));
    g.drawText(title, area.reduced(layout::pad + 12, layout::space).removeFromTop(layout::row), juce::Justification::centredLeft);
    g.setColour(palette::textDim());
    g.setFont(uiFont(14.0f));
    g.drawText(note, area, juce::Justification::centred);
}

// ---- MainPage ----
MainPage::MainPage()
{
    setComponentID("page-main");

    for (juce::Component* c : { (juce::Component*) &layers, (juce::Component*) &layer, (juce::Component*) &waveform,
                                (juce::Component*) &slice, (juce::Component*) &env, (juce::Component*) &lfo,
                                (juce::Component*) &sequence })
        addAndMakeVisible(c);

    layers.onSelect = [this](int index) {
        layer.showLayer(index, layers.getName(index));
        waveform.setLayerName(layers.getName(index));
    };
    waveform.onSliceSelected = [this](int index) { selectSlice(index); };
    // 波形の上で開始位置・ループを動かしたら、SLICE の欄の値（START、LOOP）を合わせる
    waveform.onRegionEdited = [this] {
        const int index = model.getSelected();
        slice.showRegion(index, &model.region(index), model.isWhole());
    };
    // SLICE の欄で開始位置・ループの設定を変えたら、波形を描き直す。ループを Auto にしたら一番よい候補に戻す
    slice.onRegionEdited = [this] {
        const int index = model.getSelected();
        const auto& s = model.region(index).settings;
        if (s.loop == SliceSettings::loopAuto && s.candidate != 0)
            model.useCandidate(index, 0, SliceSettings::loopAuto);
        waveform.refresh();
    };
    slice.onEnvSetChanged = [this] {
        const int index = model.getSelected();
        env.showSet(model.region(index).settings.envSet, index);
    };

    layer.showLayer(0, layers.getName(0));
    selectSlice(model.getSelected());
}

void MainPage::selectSlice(int index)
{
    auto& region = model.region(index);
    slice.showRegion(index, &region, model.isWhole());
    env.showSet(region.settings.envSet, index);
}

juce::var MainPage::saveState() const
{
    return model.toVar();
}

void MainPage::loadState(const juce::var& state)
{
    model.fromVar(state);
    waveform.refresh();
    selectSlice(model.getSelected());
}

void MainPage::paint(juce::Graphics& g)
{
    paintPanelSurfaces(g, *this);
}

void MainPage::resized()
{
    using namespace layout;
    auto area = getLocalBounds().reduced(margin);

    auto left = area.removeFromLeft(leftColumn);
    layers.setBounds(left.removeFromTop(layersPanel));
    left.removeFromTop(gap);
    layer.setBounds(left);
    area.removeFromLeft(gap);

    auto right = area.removeFromRight(rightColumn);
    area.removeFromRight(gap);
    auto centre = area;

    auto lowerCentre = centre.removeFromBottom(lowerRow);
    centre.removeFromBottom(gap);
    waveform.setBounds(centre);
    env.setBounds(lowerCentre.removeFromLeft(envPanel));
    lowerCentre.removeFromLeft(gap);
    lfo.setBounds(lowerCentre);

    auto lowerRight = right.removeFromBottom(lowerRow);
    right.removeFromBottom(gap);
    slice.setBounds(right);
    sequence.setBounds(lowerRight);
}
} // namespace madizer::gui
