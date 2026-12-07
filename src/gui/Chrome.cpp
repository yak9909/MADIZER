#include "gui/Chrome.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"

namespace madizer::gui
{
// ---- HeaderBar ----
HeaderBar::HeaderBar()
{
    setComponentID("header");
    preset.addItemList({ "Init", "Voice Chop", "Talk Lead", "Octave Choir" }, 1);
    preset.setSelectedItemIndex(1, juce::dontSendNotification);
    for (juce::Component* c : { (juce::Component*) &prevPreset, (juce::Component*) &nextPreset, (juce::Component*) &preset,
                                (juce::Component*) &undo, (juce::Component*) &redo, (juce::Component*) &settings })
        addAndMakeVisible(c);
}

void HeaderBar::paint(juce::Graphics& g)
{
    g.setColour(palette::raised);
    g.fillRect(getLocalBounds());
    g.setColour(palette::outline);
    g.drawHorizontalLine(getHeight() - 1, 0.0f, (float) getWidth());

    // ロゴ：小さな波形の印と名前
    auto logo = getLocalBounds().removeFromLeft(240).reduced(18, 0);
    const auto mark = logo.removeFromLeft(26).toFloat().withSizeKeepingCentre(26.0f, 20.0f);
    juce::Path wave;
    const float heights[] = { 0.3f, 0.7f, 1.0f, 0.5f, 0.85f, 0.35f };
    for (int i = 0; i < 6; ++i)
    {
        const float x = mark.getX() + 2.0f + (float) i * 4.2f;
        const float h = heights[i] * mark.getHeight();
        wave.addRoundedRectangle(x, mark.getCentreY() - h * 0.5f, 2.2f, h, 1.0f);
    }
    g.setColour(palette::accent);
    g.fillPath(wave);

    g.setColour(palette::text);
    g.setFont(uiFont(22.0f, true));
    g.drawText("MADIZER", logo.withTrimmedLeft(10), juce::Justification::centredLeft);
}

void HeaderBar::resized()
{
    auto area = getLocalBounds().reduced(10, 9);
    settings.setBounds(area.removeFromRight(34));
    area.removeFromRight(12);
    redo.setBounds(area.removeFromRight(34));
    undo.setBounds(area.removeFromRight(34));

    auto centre = getLocalBounds().withSizeKeepingCentre(420, getHeight()).reduced(0, 9);
    prevPreset.setBounds(centre.removeFromLeft(34));
    nextPreset.setBounds(centre.removeFromRight(34));
    preset.setBounds(centre.reduced(4, 0));
}

// ---- PageTabs ----
PageTabs::PageTabs(const juce::StringArray& pageNames)
{
    setComponentID("tabs");
    for (int i = 0; i < pageNames.size(); ++i)
    {
        auto* b = buttons.add(new juce::TextButton(pageNames[i]));
        b->setClickingTogglesState(true);
        b->setRadioGroupId(1001);
        b->onClick = [this, i] {
            if (buttons[i]->getToggleState() && onChange)
                onChange(i);
        };
        addAndMakeVisible(b);
    }
    buttons[0]->setToggleState(true, juce::dontSendNotification);

    modeLabel.setText("MODE", juce::dontSendNotification);
    modeLabel.setFont(uiFont(12.0f, true));
    modeLabel.setColour(juce::Label::textColourId, palette::textDim());
    modeLabel.setJustificationType(juce::Justification::centredRight);
    mode.addItemList({ "Key Map", "Sequence", "Nearest Pitch" }, 1);
    mode.setSelectedItemIndex(1, juce::dontSendNotification);
    addAndMakeVisible(modeLabel);
    addAndMakeVisible(mode);
}

void PageTabs::setSelected(int index)
{
    buttons[index]->setToggleState(true, juce::dontSendNotification);
}

void PageTabs::paint(juce::Graphics& g)
{
    g.setColour(palette::background);
    g.fillRect(getLocalBounds());
}

void PageTabs::resized()
{
    auto area = getLocalBounds().reduced(10, 6);
    for (auto* b : buttons)
    {
        b->setBounds(area.removeFromLeft(96));
        area.removeFromLeft(4);
    }
    mode.setBounds(area.removeFromRight(160));
    area.removeFromRight(8);
    modeLabel.setBounds(area.removeFromRight(60));
}

// ---- MadizerKeyboard ----
MadizerKeyboard::MadizerKeyboard(juce::MidiKeyboardState& state)
    : juce::MidiKeyboardComponent(state, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setAvailableRange(24, 96);
    setKeyWidth(18.0f);
    setScrollButtonsVisible(false);
    setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, palette::outline);
    setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, palette::accent.withAlpha(0.7f));
    setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, palette::accent.withAlpha(0.25f));
    setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    setColour(juce::MidiKeyboardComponent::upDownButtonBackgroundColourId, palette::raised);
}

void MadizerKeyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour lineColour, juce::Colour textColour)
{
    g.setColour(isKeyswitch(note) ? palette::accent.withSaturation(0.35f).brighter(0.6f) : palette::text.brighter(0.4f));
    g.fillRect(area);
    if (isDown)
    {
        g.setColour(findColour(keyDownOverlayColourId));
        g.fillRect(area);
    }
    else if (isOver)
    {
        g.setColour(findColour(mouseOverKeyOverlayColourId));
        g.fillRect(area);
    }
    g.setColour(lineColour);
    g.fillRect(area.withWidth(1.0f));
    if (note % 12 == 0)
    {
        g.setColour(textColour.withAlpha(0.6f));
        g.setFont(uiFont(10.0f));
        g.drawText(getWhiteNoteText(note), area.removeFromBottom(14.0f), juce::Justification::centred);
    }
}

void MadizerKeyboard::drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour)
{
    g.setColour(isKeyswitch(note) ? palette::tabSelected : palette::background);
    if (isDown)
        g.setColour(palette::accent);
    else if (isOver)
        g.setColour(palette::raised.brighter(0.2f));
    g.fillRoundedRectangle(area.withTrimmedTop(-2.0f), 2.0f);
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

    for (auto [label, text] : { std::pair { &pitchLabel, "PITCH" }, { &modLabel, "MOD" }, { &voicesLabel, "VOICES" } })
    {
        label->setText(text, juce::dontSendNotification);
        label->setFont(uiFont(12.0f, true));
        label->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);
    }

    glide = std::make_unique<Knob>("GLIDE", 0.0, 2000.0, 0.0, " ms");
    for (int n : { 1, 2, 4, 8, 16, 32, 64 })
        voices.addItem(juce::String(n), n);
    voices.setSelectedId(16, juce::dontSendNotification);
    voiceMode.addItemList({ "Poly", "Mono", "Legato" }, 1);
    voiceMode.setSelectedItemIndex(0, juce::dontSendNotification);

    addAndMakeVisible(*glide);
    addAndMakeVisible(voices);
    addAndMakeVisible(voiceMode);
    addAndMakeVisible(keyboard);
}

void BottomBar::paint(juce::Graphics& g)
{
    g.setColour(palette::background);
    g.fillRect(getLocalBounds());
    g.setColour(palette::outline);
    g.drawHorizontalLine(0, 0.0f, (float) getWidth());
}

void BottomBar::resized()
{
    auto area = getLocalBounds().reduced(10, 10);

    auto wheels = area.removeFromLeft(96);
    auto pitchArea = wheels.removeFromLeft(48);
    pitchLabel.setBounds(pitchArea.removeFromTop(18));
    pitchWheel.setBounds(pitchArea.reduced(10, 2));
    modLabel.setBounds(wheels.removeFromTop(18));
    modWheel.setBounds(wheels.reduced(10, 2));
    area.removeFromLeft(10);

    auto controls = area.removeFromLeft(170);
    glide->setBounds(controls.removeFromLeft(74));
    controls.removeFromLeft(8);
    voicesLabel.setBounds(controls.removeFromTop(18));
    voices.setBounds(controls.removeFromTop(28));
    controls.removeFromTop(8);
    voiceMode.setBounds(controls.removeFromTop(28));
    area.removeFromLeft(10);

    keyboard.setBounds(area);
    keyboard.setKeyWidth(juce::jmax(10.0f, (float) area.getWidth() / 42.0f)); // 白鍵 42 本（C1〜C7）
}

// ---- PlaceholderPage ----
PlaceholderPage::PlaceholderPage(const juce::String& componentId, const juce::String& t, const juce::String& n)
    : title(t), note(n)
{
    setComponentID(componentId);
}

void PlaceholderPage::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().reduced(8).toFloat();
    g.setColour(palette::panel);
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(area, 6.0f, 1.0f);
    g.setColour(palette::text);
    g.setFont(uiFont(18.0f, true));
    g.drawText(title, area.reduced(16).removeFromTop(30), juce::Justification::centredLeft);
    g.setColour(palette::textDim());
    g.setFont(uiFont(14.0f));
    g.drawText(note, area, juce::Justification::centred);
}

// ---- MainPage ----
MainPage::MainPage()
{
    setComponentID("page-main");
    for (juce::Component* c : { (juce::Component*) &layers, (juce::Component*) &waveform, (juce::Component*) &play,
                                (juce::Component*) &sequence, (juce::Component*) &env, (juce::Component*) &macros })
        addAndMakeVisible(c);
}

void MainPage::resized()
{
    constexpr int gap = 8;
    auto area = getLocalBounds().reduced(gap);

    auto top = area.removeFromTop((int) ((float) area.getHeight() * 0.57f));
    area.removeFromTop(gap);

    layers.setBounds(top.removeFromLeft(220));
    top.removeFromLeft(gap);
    play.setBounds(top.removeFromRight(250));
    top.removeFromRight(gap);
    waveform.setBounds(top);

    sequence.setBounds(area.removeFromLeft(300));
    area.removeFromLeft(gap);
    macros.setBounds(area.removeFromRight(330));
    area.removeFromRight(gap);
    env.setBounds(area);
}
} // namespace madizer::gui
