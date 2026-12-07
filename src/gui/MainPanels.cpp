#include "gui/MainPanels.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"

namespace madizer::gui
{
namespace
{
void setupCombo(juce::ComboBox& box, const juce::StringArray& items, int selectedIndex)
{
    box.addItemList(items, 1);
    box.setSelectedItemIndex(selectedIndex, juce::dontSendNotification);
}

void setupCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(uiFont(12.0f, true));
    label.setColour(juce::Label::textColourId, palette::textDim());
}

// 横に等しく並べる
template <typename Container>
void layoutRow(juce::Rectangle<int> area, Container& items)
{
    const int n = (int) items.size();
    const int w = area.getWidth() / n;
    for (auto& item : items)
        item->setBounds(area.removeFromLeft(w));
}
} // namespace

// ---- LayerList ----
LayerList::LayerList() : Panel("layers", "LAYERS")
{
    for (size_t i = 0; i < powerButtons.size(); ++i)
    {
        powerButtons[i] = std::make_unique<IconButton>("power", IconButton::Icon::power);
        powerButtons[i]->setClickingTogglesState(true);
        powerButtons[i]->setToggleState(rows[i].used, juce::dontSendNotification);
        addAndMakeVisible(*powerButtons[i]);
    }
}

juce::Rectangle<int> LayerList::rowBounds(int index) const
{
    return getContentBounds().withHeight(40).translated(0, index * 44);
}

void LayerList::paint(juce::Graphics& g)
{
    Panel::paint(g);
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto row = rowBounds(i);
        const bool isSelected = i == selected;
        g.setColour(isSelected ? palette::selection : palette::raised);
        g.fillRoundedRectangle(row.toFloat(), 4.0f);

        auto numberBox = row.removeFromLeft(34);
        g.setColour(isSelected ? palette::accent.darker(0.35f) : palette::background);
        g.fillRoundedRectangle(numberBox.toFloat(), 4.0f);
        g.setColour(palette::text);
        g.setFont(uiFont(14.0f, true));
        g.drawText(juce::String(i + 1), numberBox, juce::Justification::centred);

        g.setColour(rows[(size_t) i].used ? palette::text : palette::textDim());
        g.setFont(uiFont(14.0f));
        g.drawText(rows[(size_t) i].name, row.withTrimmedLeft(12).withTrimmedRight(36), juce::Justification::centredLeft);
    }
}

void LayerList::resized()
{
    for (int i = 0; i < (int) powerButtons.size(); ++i)
        powerButtons[(size_t) i]->setBounds(rowBounds(i).removeFromRight(36).reduced(4));
}

void LayerList::mouseDown(const juce::MouseEvent& e)
{
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rowBounds(i).contains(e.getPosition()))
        {
            selected = i;
            if (onSelect)
                onSelect(i);
            repaint();
        }
}

// ---- WaveformView ----
WaveformView::WaveformView() : Panel("waveform", "SAMPLE")
{
    // 見本の波形：言葉が並んだようなかたまりを、決まった式で作る
    const int n = 900;
    peaks.resize((size_t) n);
    const float words[][3] = { { 0.02f, 0.14f, 0.9f }, { 0.17f, 0.27f, 0.7f }, { 0.30f, 0.46f, 1.0f },
                               { 0.49f, 0.58f, 0.6f }, { 0.61f, 0.78f, 0.85f }, { 0.81f, 0.95f, 0.55f } };
    for (int i = 0; i < n; ++i)
    {
        const float t = (float) i / (float) n;
        float env = 0.02f;
        for (auto& w : words)
            if (t >= w[0] && t <= w[1])
            {
                const float u = (t - w[0]) / (w[1] - w[0]);
                env = juce::jmax(env, w[2] * std::pow(std::sin(juce::MathConstants<float>::pi * u), 0.6f));
            }
        const float ripple = 0.75f + 0.25f * std::sin((float) i * 0.37f) * std::sin((float) i * 0.051f);
        peaks[(size_t) i] = env * ripple;
    }
    for (auto& w : words)
        sliceStarts.push_back(w[0]);

    setupCombo(sliceMethod, { "Transient", "Beat", "Equal", "Silence", "Pitch", "Manual" }, 0);
    setupCombo(loopMode, { "Loop: Off", "Loop: Auto", "Loop: Manual" }, 1);
    sensitivity = std::make_unique<Knob>("SENS", 0.0, 100.0, 60.0, " %");
    layerLabel.setText("Layer 1  /  voice_line.wav", juce::dontSendNotification);
    layerLabel.setFont(uiFont(13.0f));
    layerLabel.setColour(juce::Label::textColourId, palette::textDim());
    layerLabel.setJustificationType(juce::Justification::centredRight);

    for (juce::Component* c : { (juce::Component*) &sliceMethod, (juce::Component*) &loopMode,
                                (juce::Component*) sensitivity.get(), (juce::Component*) &resliceButton,
                                (juce::Component*) &layerLabel })
        addAndMakeVisible(c);
}

juce::Rectangle<int> WaveformView::waveBounds() const
{
    return getContentBounds().withTrimmedBottom(82);
}

void WaveformView::paint(juce::Graphics& g)
{
    Panel::paint(g);
    const auto area = waveBounds();
    g.setColour(palette::background);
    g.fillRoundedRectangle(area.toFloat(), 4.0f);

    const auto toX = [&](float t) { return (float) area.getX() + t * (float) area.getWidth(); };
    const float midY = (float) area.getCentreY();
    const float half = (float) area.getHeight() * 0.42f;

    // 選んでいるスライスとループの範囲
    const float selStart = sliceStarts[(size_t) selectedSlice];
    const float selEnd = selectedSlice + 1 < (int) sliceStarts.size() ? sliceStarts[(size_t) selectedSlice + 1] : 1.0f;
    g.setColour(palette::selection.withAlpha(0.55f));
    g.fillRect(juce::Rectangle<float>(toX(selStart), (float) area.getY(), toX(selEnd) - toX(selStart), (float) area.getHeight()));

    const float loopStart = selStart + (selEnd - selStart) * 0.45f;
    const float loopEnd = selStart + (selEnd - selStart) * 0.75f;
    const auto loopArea = juce::Rectangle<float>(toX(loopStart), (float) area.getBottom() - 18.0f, toX(loopEnd) - toX(loopStart), 14.0f);
    g.setColour(palette::accent.withAlpha(0.35f));
    g.fillRect(loopArea);
    g.setColour(palette::accent);
    g.setFont(uiFont(11.0f, true));
    g.drawText("LOOP", loopArea, juce::Justification::centred);

    // 中心線と波形
    g.setColour(palette::outline);
    g.drawHorizontalLine((int) midY, (float) area.getX(), (float) area.getRight());
    g.setColour(palette::line);
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float x = toX((float) i / (float) peaks.size());
        g.drawVerticalLine((int) x, midY - peaks[i] * half, midY + peaks[i] * half);
    }

    // 区切りと番号
    g.setFont(uiFont(11.0f, true));
    for (size_t i = 0; i < sliceStarts.size(); ++i)
    {
        const float x = toX(sliceStarts[i]);
        g.setColour(palette::text.withAlpha(0.8f));
        g.drawVerticalLine((int) x, (float) area.getY(), (float) area.getBottom());
        const auto tab = juce::Rectangle<float>(x, (float) area.getY(), 20.0f, 16.0f);
        g.setColour((int) i == selectedSlice ? palette::accent : palette::raised);
        g.fillRect(tab);
        g.setColour(palette::text);
        g.drawText(juce::String((int) i + 1), tab, juce::Justification::centred);
    }
}

void WaveformView::resized()
{
    auto bar = getContentBounds().removeFromBottom(76);
    sliceMethod.setBounds(bar.removeFromLeft(140).withSizeKeepingCentre(140, 28));
    bar.removeFromLeft(8);
    sensitivity->setBounds(bar.removeFromLeft(70));
    bar.removeFromLeft(8);
    resliceButton.setBounds(bar.removeFromLeft(90).withSizeKeepingCentre(90, 28));
    bar.removeFromLeft(16);
    loopMode.setBounds(bar.removeFromLeft(130).withSizeKeepingCentre(130, 28));
    layerLabel.setBounds(bar.withSizeKeepingCentre(bar.getWidth(), 24));
}

void WaveformView::mouseDown(const juce::MouseEvent& e)
{
    const auto area = waveBounds();
    if (!area.contains(e.getPosition()))
        return;
    const float t = (float) (e.x - area.getX()) / (float) area.getWidth();
    for (int i = (int) sliceStarts.size() - 1; i >= 0; --i)
        if (t >= sliceStarts[(size_t) i])
        {
            selectedSlice = i;
            repaint();
            return;
        }
}

// ---- PlayPanel ----
PlayPanel::PlayPanel() : Panel("play", "PLAY")
{
    setupCaption(playbackLabel, "PLAYBACK");
    setupCaption(formantLabel, "FORMANT");
    setupCombo(playback, { "Resample", "PSOLA", "Resynth", "Wavetable" }, 1);
    setupCombo(formantMode, { "Pre", "Post" }, 1);
    oct = std::make_unique<Knob>("OCT", -4.0, 4.0, 0.0);
    sem = std::make_unique<Knob>("SEM", -12.0, 12.0, 0.0);
    fin = std::make_unique<Knob>("FIN", -100.0, 100.0, 0.0);
    crs = std::make_unique<Knob>("CRS", -48.0, 48.0, 0.0);
    keep = std::make_unique<Knob>("KEEP", 0.0, 100.0, 100.0, " %");
    shift = std::make_unique<Knob>("SHIFT", -24.0, 24.0, 0.0, " st", 1);

    for (juce::Component* c : { (juce::Component*) &playbackLabel, (juce::Component*) &playback,
                                (juce::Component*) &formantLabel, (juce::Component*) &formantMode,
                                (juce::Component*) oct.get(), (juce::Component*) sem.get(),
                                (juce::Component*) fin.get(), (juce::Component*) crs.get(),
                                (juce::Component*) keep.get(), (juce::Component*) shift.get() })
        addAndMakeVisible(c);
}

void PlayPanel::resized()
{
    auto area = getContentBounds();
    playbackLabel.setBounds(area.removeFromTop(18));
    playback.setBounds(area.removeFromTop(30));
    area.removeFromTop(6);

    const int knobH = 80;
    std::array<Knob*, 4> pitchKnobs { oct.get(), sem.get(), fin.get(), crs.get() };
    layoutRow(area.removeFromTop(knobH), pitchKnobs);

    area.removeFromTop(10);
    auto formantRow = area.removeFromTop(26);
    formantLabel.setBounds(formantRow.removeFromLeft(80));
    formantMode.setBounds(formantRow.removeFromRight(90));
    auto formantKnobs = area.removeFromTop(knobH);
    keep->setBounds(formantKnobs.removeFromLeft(formantKnobs.getWidth() / 2));
    shift->setBounds(formantKnobs);
}

// ---- SequencePanel ----
SequencePanel::SequencePanel() : Panel("sequence", "SEQUENCE")
{
    addAndMakeVisible(addButton);
    addAndMakeVisible(autoButton);
}

juce::Rectangle<int> SequencePanel::listBounds() const
{
    return getContentBounds().withTrimmedBottom(40);
}

void SequencePanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    auto area = listBounds();
    g.setFont(uiFont(13.5f));
    for (int i = 0; i < steps.size(); ++i)
    {
        auto row = area.removeFromTop(24);
        if (row.getBottom() > listBounds().getBottom())
            break;
        if (i == current)
        {
            g.setColour(palette::selection);
            g.fillRoundedRectangle(row.toFloat(), 3.0f);
        }
        g.setColour(i == current ? palette::accent : palette::textDim());
        g.drawText(juce::String(i + 1), row.removeFromLeft(28), juce::Justification::centred);
        g.setColour(palette::text);
        g.drawText(steps[i], row.withTrimmedLeft(6), juce::Justification::centredLeft);
        area.removeFromTop(2);
    }
}

void SequencePanel::resized()
{
    auto bar = getContentBounds().removeFromBottom(32);
    addButton.setBounds(bar.removeFromLeft(90));
    bar.removeFromLeft(8);
    autoButton.setBounds(bar.removeFromLeft(70));
}

void SequencePanel::mouseDown(const juce::MouseEvent& e)
{
    const auto area = listBounds();
    if (!area.contains(e.getPosition()))
        return;
    const int index = (e.y - area.getY()) / 26;
    if (index >= 0 && index < steps.size())
    {
        current = index;
        repaint();
    }
}

// ---- EnvPanel ----
EnvPanel::EnvPanel() : Panel("env", "ENV")
{
    setupCombo(envIndex, { "ENV 1", "ENV 2", "ENV 3", "ENV 4" }, 0);
    setupCombo(envSet, { "Set A", "Set B", "Global" }, 0);
    a = std::make_unique<Knob>("A", 0.0, 10000.0, 12.0, " ms");
    d = std::make_unique<Knob>("D", 0.0, 10000.0, 320.0, " ms");
    s = std::make_unique<Knob>("S", 0.0, 1.0, 0.72, "", 2);
    r = std::make_unique<Knob>("R", 0.0, 10000.0, 180.0, " ms");
    for (juce::Component* c : { (juce::Component*) &envIndex, (juce::Component*) &envSet, (juce::Component*) a.get(),
                                (juce::Component*) d.get(), (juce::Component*) s.get(), (juce::Component*) r.get() })
        addAndMakeVisible(c);
    for (auto* k : { a.get(), d.get(), s.get(), r.get() })
        k->onChange = [this] { repaint(); };
}

juce::Rectangle<int> EnvPanel::graphBounds() const
{
    auto area = getContentBounds();
    area.removeFromBottom(84);
    return area;
}

void EnvPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    const auto area = graphBounds().toFloat();
    g.setColour(palette::background);
    g.fillRoundedRectangle(area, 4.0f);

    // A・D・R の長さを、全体の幅の割合に直して描く（S の区間は決まった幅）
    const float at = (float) a->getSlider().getValue();
    const float dt = (float) d->getSlider().getValue();
    const float rt = (float) r->getSlider().getValue();
    const float sus = (float) s->getSlider().getValue();
    const float total = juce::jmax(1.0f, at + dt + rt);
    const float usable = area.getWidth() * 0.75f;
    const float x0 = area.getX() + 6.0f;
    const float yTop = area.getY() + 10.0f;
    const float yBottom = area.getBottom() - 8.0f;
    const auto yFor = [&](float level) { return yBottom - level * (yBottom - yTop); };

    const juce::Point<float> p0(x0, yBottom);
    const juce::Point<float> p1(x0 + usable * at / total, yTop);
    const juce::Point<float> p2(p1.x + usable * dt / total, yFor(sus));
    const juce::Point<float> p3(p2.x + area.getWidth() * 0.2f, yFor(sus));
    const juce::Point<float> p4(p3.x + usable * rt / total, yBottom);

    juce::Path fill, curve;
    curve.startNewSubPath(p0);
    curve.lineTo(p1);
    curve.lineTo(p2);
    curve.lineTo(p3);
    curve.lineTo(p4);
    fill = curve;
    fill.lineTo(p0);
    fill.closeSubPath();
    g.setColour(palette::line.withAlpha(0.15f));
    g.fillPath(fill);
    g.setColour(palette::line);
    g.strokePath(curve, juce::PathStrokeType(2.0f));
    for (auto p : { p1, p2, p3 })
        g.fillEllipse(p.x - 3.5f, p.y - 3.5f, 7.0f, 7.0f);
}

void EnvPanel::resized()
{
    auto title = getTitleBarBounds().reduced(6, 3);
    envSet.setBounds(title.removeFromRight(110));
    title.removeFromRight(6);
    envIndex.setBounds(title.removeFromRight(90));

    auto knobs = getContentBounds().removeFromBottom(80);
    std::array<Knob*, 4> row { a.get(), d.get(), s.get(), r.get() };
    layoutRow(knobs, row);
}

// ---- MacroPanel ----
MacroPanel::MacroPanel() : Panel("macros", "MACRO")
{
    for (size_t i = 0; i < macros.size(); ++i)
    {
        macros[i] = std::make_unique<Knob>(juce::String((int) i + 1), 0.0, 100.0, 0.0, " %");
        addAndMakeVisible(*macros[i]);
    }
}

void MacroPanel::resized()
{
    auto area = getContentBounds();
    auto top = area.removeFromTop(area.getHeight() / 2);
    std::array<Knob*, 4> first { macros[0].get(), macros[1].get(), macros[2].get(), macros[3].get() };
    std::array<Knob*, 4> second { macros[4].get(), macros[5].get(), macros[6].get(), macros[7].get() };
    layoutRow(top, first);
    layoutRow(area, second);
}
} // namespace madizer::gui
