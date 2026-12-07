#include "gui/MainPanels.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Neumorph.h"
#include "gui/Palette.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace madizer::gui
{
namespace
{
void setupCombo(juce::ComboBox& box, const juce::StringArray& items, int selectedIndex)
{
    box.addItemList(items, 1);
    box.setSelectedItemIndex(selectedIndex, juce::dontSendNotification);
}

// つまみを左から、決まった幅と layout::space の間隔で並べる
void placeKnobs(juce::Rectangle<int> area, std::initializer_list<Knob*> knobs, int width)
{
    for (auto* k : knobs)
    {
        k->setBounds(area.removeFromLeft(width).withHeight(layout::knobH));
        area.removeFromLeft(layout::space);
    }
}

// 左に小さな見出し、右に部品を置く 1 行
void placeLabelled(juce::Rectangle<int> rowArea, juce::Label& label, juce::Component& control, int labelWidth)
{
    label.setBounds(rowArea.removeFromLeft(labelWidth));
    control.setBounds(rowArea);
}

juce::String noteName(int note)
{
    return juce::MidiMessage::getMidiNoteName(note, true, true, 3);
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
    return getContentBounds().withHeight(layout::row).translated(0, index * (layout::row + layout::space));
}

void LayerList::paint(juce::Graphics& g)
{
    Panel::paint(g);
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto row = rowBounds(i);
        const bool isSelected = i == selected;
        const auto& info = rows[(size_t) i];
        if (isSelected)
            neu::drawInset(g, row.toFloat(), 8.0f, palette::well(), 0.5f);
        else
            neu::drawRaised(g, row.toFloat().reduced(2.0f), 8.0f, palette::raised, 0.25f);

        auto numberBox = row.removeFromLeft(layout::row);
        g.setColour(isSelected ? palette::accent.brighter(0.3f) : palette::textDim());
        g.setFont(uiFont(13.0f, true));
        g.drawText(juce::String(i + 1), numberBox, juce::Justification::centred);

        row.removeFromRight(layout::row); // 電源ボタン
        g.setColour(info.used ? palette::text : palette::textDim());
        g.setFont(uiFont(13.0f, isSelected));
        g.drawText(info.name, row, juce::Justification::centredLeft);
        g.setColour(palette::textDim());
        g.setFont(uiFont(10.5f));
        g.drawText(info.detail, row.withTrimmedRight(layout::space), juce::Justification::centredRight);
    }
}

void LayerList::resized()
{
    for (int i = 0; i < (int) powerButtons.size(); ++i)
        powerButtons[(size_t) i]->setBounds(rowBounds(i).removeFromRight(layout::row));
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

// ---- LayerPanel ----
LayerPanel::LayerPanel() : Panel("layer", "LAYER 1")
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
    vol = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    pan = std::make_unique<Knob>("PAN", -100.0, 100.0, 0.0);
    unison = std::make_unique<Knob>("UNI", 1.0, 16.0, 1.0);
    detune = std::make_unique<Knob>("DET", 0.0, 100.0, 20.0, " %");

    for (juce::Component* c : { (juce::Component*) &playbackLabel, (juce::Component*) &playback,
                                (juce::Component*) &formantLabel, (juce::Component*) &formantMode })
        addAndMakeVisible(c);
    for (auto* k : { oct.get(), sem.get(), fin.get(), crs.get(), keep.get(), shift.get(), vol.get(), pan.get(),
                     unison.get(), detune.get() })
        addAndMakeVisible(k);
}

void LayerPanel::showLayer(int index, const juce::String& name)
{
    setTitle("LAYER " + juce::String(index + 1) + "  " + name.toUpperCase());
}

void LayerPanel::resized()
{
    using namespace layout;
    auto area = getContentBounds();
    placeLabelled(area.removeFromTop(row), playbackLabel, playback, 88);
    area.removeFromTop(space);
    placeKnobs(area.removeFromTop(knobH), { oct.get(), sem.get(), fin.get(), crs.get() }, smallKnobW);
    area.removeFromTop(pad);
    placeLabelled(area.removeFromTop(row), formantLabel, formantMode, 88);
    area.removeFromTop(space);
    placeKnobs(area.removeFromTop(knobH), { keep.get(), shift.get() }, smallKnobW);
    area.removeFromTop(pad);
    placeKnobs(area.removeFromTop(knobH), { vol.get(), pan.get(), unison.get(), detune.get() }, smallKnobW);
}

// ---- WaveformView ----
WaveformView::WaveformView(SampleModel& m) : Panel("waveform", "SAMPLE"), model(m)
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

    setupCaption(sliceByLabel, "SLICE BY");
    setupCombo(sliceMethod, SampleModel::methodNames(), model.getMethod());
    sensitivity = std::make_unique<Knob>("SENS", 0.0, 100.0, 60.0, " %");
    sourceLabel.setFont(uiFont(12.5f));
    sourceLabel.setColour(juce::Label::textColourId, palette::textDim());
    sourceLabel.setJustificationType(juce::Justification::centredRight);
    setupCaption(hintLabel, "CLICK TOP STRIP: START\nCTRL + DRAG: LOOP");
    hintLabel.setJustificationType(juce::Justification::centredRight);

    const auto reslice = [this] {
        model.reslice(sliceMethod.getSelectedItemIndex());
        refresh();
        if (onSliceSelected)
            onSliceSelected(model.getSelected());
    };
    sliceMethod.onChange = reslice;
    resliceButton.onClick = reslice;
    autoLoopButton.onClick = [this] {
        // 全リージョンのループを自動に戻す（04 §3.2.5。見本では範囲の 45〜75% を候補とする）
        for (int i = 0; i < model.size(); ++i)
        {
            auto& r = model.region(i);
            r.settings.loop = SliceSettings::loopAuto;
            r.settings.loopStart = r.start + (r.end - r.start) * 0.45f;
            r.settings.loopEnd = r.start + (r.end - r.start) * 0.75f;
        }
        repaint();
        if (onRegionEdited)
            onRegionEdited();
    };

    for (juce::Component* c : { (juce::Component*) &sliceByLabel, (juce::Component*) &sliceMethod,
                                (juce::Component*) sensitivity.get(), (juce::Component*) &resliceButton,
                                (juce::Component*) &autoLoopButton, (juce::Component*) &sourceLabel,
                                (juce::Component*) &hintLabel })
        addAndMakeVisible(c);
    refresh();
}

void WaveformView::setLayerName(const juce::String& name)
{
    layerName = name;
    const auto count = model.isWhole() ? juce::String("whole sample") : juce::String(model.size()) + " slices";
    sourceLabel.setText(name + "  /  voice_line.wav  /  " + count, juce::dontSendNotification);
}

void WaveformView::refresh()
{
    // 分け方ごとのつまみ：見本では SENS（トランジェント）だけを置き、ほかの分け方では使えない形にする
    sensitivity->setEnabled(model.getMethod() == SampleModel::transient);
    resliceButton.setEnabled(model.getMethod() != SampleModel::none);
    setLayerName(layerName);
    repaint();
}

juce::Rectangle<int> WaveformView::waveBounds() const
{
    return getContentBounds().withTrimmedBottom(layout::knobH + layout::space);
}

juce::Rectangle<int> WaveformView::cursorLane() const
{
    return waveBounds().reduced(2, 0).withTrimmedTop(2).withHeight(layout::label + 4);
}

float WaveformView::toX(float t) const
{
    const auto inner = waveBounds().reduced(layout::space, 0);
    return (float) inner.getX() + t * (float) inner.getWidth();
}

float WaveformView::toTime(int x) const
{
    const auto inner = waveBounds().reduced(layout::space, 0);
    return juce::jlimit(0.0f, 1.0f, (float) (x - inner.getX()) / (float) inner.getWidth());
}

WaveformView::Drag WaveformView::hitTest(juce::Point<int> p) const
{
    if (cursorLane().contains(p))
        return Drag::playStart;
    const auto& s = model.region(model.getSelected()).settings;
    if (s.loop != SliceSettings::loopOff && p.y >= waveBounds().getBottom() - 32)
    {
        if (std::abs((float) p.x - toX(s.loopStart)) <= 6.0f)
            return Drag::loopStart;
        if (std::abs((float) p.x - toX(s.loopEnd)) <= 6.0f)
            return Drag::loopEnd;
    }
    return Drag::none;
}

void WaveformView::paint(juce::Graphics& g)
{
    Panel::paint(g);
    const auto area = waveBounds();
    neu::drawInset(g, area.toFloat(), 10.0f, palette::well(), 1.0f);

    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(area.reduced(2));
    const auto lane = cursorLane().toFloat();
    const float waveTop = lane.getBottom();
    const float midY = (waveTop + (float) area.getBottom()) * 0.5f;
    const float half = ((float) area.getBottom() - waveTop) * 0.40f;

    const int sel = model.getSelected();
    const auto& region = model.region(sel);
    const auto& s = region.settings;

    // 選んでいるスライス（分けないときは塗らない）
    if (!model.isWhole())
    {
        const auto selArea = juce::Rectangle<float>(toX(region.start), waveTop, toX(region.end) - toX(region.start),
                                                    (float) area.getBottom() - waveTop);
        g.setGradientFill(juce::ColourGradient(palette::accent.withAlpha(0.18f), selArea.getTopLeft(),
                                               palette::accent.withAlpha(0.04f), selArea.getBottomLeft(), false));
        g.fillRect(selArea);
    }

    // ループの範囲：全体を薄く塗り、両端に線と、下に動かすための印
    if (s.loop != SliceSettings::loopOff)
    {
        const float x1 = toX(s.loopStart), x2 = toX(s.loopEnd);
        g.setColour(palette::accent.withAlpha(0.10f));
        g.fillRect(juce::Rectangle<float>(x1, waveTop, x2 - x1, (float) area.getBottom() - waveTop));
        g.setColour(palette::accent.withAlpha(0.8f));
        g.drawVerticalLine(juce::roundToInt(x1), waveTop, (float) area.getBottom());
        g.drawVerticalLine(juce::roundToInt(x2), waveTop, (float) area.getBottom());

        const auto bar = juce::Rectangle<float>(x1, (float) area.getBottom() - 22.0f, x2 - x1, 16.0f);
        g.setColour(palette::accent.withAlpha(0.30f));
        g.fillRect(bar);
        for (float x : { x1, x2 })
        {
            g.setColour(palette::accent);
            g.fillRoundedRectangle(juce::Rectangle<float>(x - 3.0f, bar.getY(), 6.0f, bar.getHeight()), 2.0f);
        }
        g.setColour(juce::Colours::white);
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        juce::String text = s.loopDir == 1 ? "PING-PONG" : "LOOP";
        if (s.loop == SliceSettings::loopAuto)
            text << "  AUTO";
        g.drawText(text, bar.reduced(6.0f, 0.0f), juce::Justification::centred);
    }

    // 中心線と波形（選んでいるスライスの中は明るく）
    g.setColour(palette::outline.withAlpha(0.6f));
    g.drawHorizontalLine((int) midY, (float) area.getX(), (float) area.getRight());
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float t = (float) i / (float) peaks.size();
        const bool inSelection = model.isWhole() || (t >= region.start && t < region.end);
        g.setColour(inSelection ? palette::line.brighter(0.15f) : palette::line.withAlpha(0.55f));
        g.drawVerticalLine(juce::roundToInt(toX(t)), midY - peaks[i] * half, midY + peaks[i] * half);
    }

    // 区切りと番号の札
    if (!model.isWhole())
    {
        g.setFont(uiFont(10.5f, true));
        for (int i = 0; i < model.size(); ++i)
        {
            const float x = toX(model.region(i).start);
            const bool isSel = i == sel;
            g.setColour(isSel ? palette::accent : palette::text.withAlpha(0.35f));
            g.drawVerticalLine(juce::roundToInt(x), waveTop, (float) area.getBottom());
            const auto tag = juce::Rectangle<float>(x, waveTop + 4.0f, 22.0f, 16.0f);
            g.setColour(isSel ? palette::accent : palette::raised);
            g.fillRoundedRectangle(tag, 3.0f);
            g.setColour(isSel ? juce::Colours::white : palette::text);
            g.drawText(juce::String(i + 1), tag, juce::Justification::centred);
        }
    }

    // 開始位置のカーソルの帯：各リージョンの開始位置に ▼。選んでいるものは紫で、波形の上まで点線を引く
    g.setColour(palette::well().brighter(0.08f));
    g.fillRect(lane);
    g.setColour(palette::outline);
    g.drawHorizontalLine(juce::roundToInt(lane.getBottom()), lane.getX(), lane.getRight());
    for (int i = 0; i < model.size(); ++i)
    {
        const bool isSel = i == sel;
        const float x = toX(model.region(i).playStart);
        juce::Path marker;
        const float w = isSel ? 6.0f : 4.0f;
        marker.addTriangle(x - w, lane.getY() + 3.0f, x + w, lane.getY() + 3.0f, x, lane.getBottom() - 2.0f);
        g.setColour(isSel ? palette::accent.brighter(0.4f) : palette::textDim());
        g.fillPath(marker);
        if (isSel)
        {
            juce::Path line, dashed;
            line.startNewSubPath(x, lane.getBottom());
            line.lineTo(x, (float) area.getBottom());
            const float dashes[] = { 4.0f, 3.0f };
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, line, dashes, 2);
            g.fillPath(dashed);
            g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
            g.drawText("START", juce::Rectangle<float>(x + 8.0f, lane.getY(), 48.0f, lane.getHeight()),
                       juce::Justification::centredLeft);
        }
    }
}

void WaveformView::resized()
{
    using namespace layout;
    sourceLabel.setBounds(getTitleRow().withTrimmedLeft(160));

    auto bar = getContentBounds().removeFromBottom(knobH);
    auto method = bar.removeFromLeft(144);
    sliceByLabel.setBounds(method.removeFromTop(label));
    method.removeFromTop(space);
    sliceMethod.setBounds(method.removeFromTop(row));
    bar.removeFromLeft(space);
    sensitivity->setBounds(bar.removeFromLeft(knobW));
    bar.removeFromLeft(space);
    const int buttonY = bar.getY() + label + space;
    resliceButton.setBounds(bar.removeFromLeft(112).withY(buttonY).withHeight(row));
    autoLoopButton.setBounds(bar.removeFromRight(144).withY(buttonY).withHeight(row));
    bar.removeFromRight(space);
    hintLabel.setBounds(bar.withY(buttonY).withHeight(row));
}

void WaveformView::mouseDown(const juce::MouseEvent& e)
{
    if (!waveBounds().contains(e.getPosition()))
        return;
    const float t = toTime(e.x);
    const int before = model.getSelected();
    drag = hitTest(e.getPosition());

    if (drag == Drag::playStart)
    {
        model.select(model.regionAt(t));
        model.setPlayStart(model.getSelected(), t);
    }
    else if (drag == Drag::none && e.mods.isCtrlDown())
    {
        model.select(model.regionAt(t));
        dragAnchor = t;
        drag = Drag::loopNew;
        model.setLoop(model.getSelected(), t, t);
    }
    else if (drag == Drag::none)
    {
        model.select(model.regionAt(t));
    }

    if (model.getSelected() != before && onSliceSelected)
        onSliceSelected(model.getSelected());
    if (drag != Drag::none && onRegionEdited)
        onRegionEdited();
    repaint();
}

void WaveformView::mouseDrag(const juce::MouseEvent& e)
{
    const float t = toTime(e.x);
    const int i = model.getSelected();
    const auto& s = model.region(i).settings;
    switch (drag)
    {
        case Drag::playStart: model.setPlayStart(i, t); break;
        case Drag::loopNew:   model.setLoop(i, dragAnchor, t); break;
        case Drag::loopStart: model.setLoop(i, t, s.loopEnd); break;
        case Drag::loopEnd:   model.setLoop(i, s.loopStart, t); break;
        case Drag::none:      return;
    }
    if (onRegionEdited)
        onRegionEdited();
    repaint();
}

void WaveformView::mouseUp(const juce::MouseEvent&)
{
    drag = Drag::none;
}

void WaveformView::mouseMove(const juce::MouseEvent& e)
{
    switch (hitTest(e.getPosition()))
    {
        case Drag::playStart: setMouseCursor(juce::MouseCursor::PointingHandCursor); break;
        case Drag::loopStart:
        case Drag::loopEnd:   setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        default:              setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }
}

// ---- SlicePanel ----
SlicePanel::SlicePanel() : Panel("slice", "SLICE")
{
    setupCaption(envSetLabel, "ENV SET");
    setupCaption(endLabel, "END");
    setupCaption(loopLabel, "LOOP");
    setupCaption(noteOffLabel, "NOTE OFF");
    setupCaption(keyLabel, "KEY");
    setupCombo(envSet, { "Set A", "Set B" }, 0);
    setupCombo(loop, { "Off", "Auto", "Manual" }, 1);
    juce::StringArray keys;
    for (int n = 60; n < 84; ++n)
        keys.add(noteName(n));
    setupCombo(key, keys, 0);
    start = std::make_unique<Knob>("START", 0.0, 100.0, 0.0, " %", 1);
    tune = std::make_unique<Knob>("TUNE", -12.0, 12.0, 0.0, " st", 1);
    vol = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    pan = std::make_unique<Knob>("PAN", -100.0, 100.0, 0.0);

    for (juce::Component* c : { (juce::Component*) &envSetLabel, (juce::Component*) &envSet, (juce::Component*) &endLabel,
                                (juce::Component*) &end, (juce::Component*) &loopLabel, (juce::Component*) &loop,
                                (juce::Component*) &loopDir, (juce::Component*) &noteOffLabel, (juce::Component*) &noteOff,
                                (juce::Component*) &keyLabel, (juce::Component*) &key })
        addAndMakeVisible(c);
    for (auto* k : { start.get(), tune.get(), vol.get(), pan.get() })
        addAndMakeVisible(k);

    const auto edited = [this] {
        if (loading)
            return;
        store();
        if (onRegionEdited)
            onRegionEdited();
    };
    envSet.onChange = [this] {
        store();
        if (onEnvSetChanged)
            onEnvSetChanged();
    };
    loop.onChange = edited;
    key.onChange = [this] { store(); };
    end.onChange = [this](int) { store(); };
    loopDir.onChange = [edited](int) { edited(); };
    noteOff.onChange = [this](int) { store(); };
    // START：再生の開始位置（リージョンの長さに対する %）。波形の上の ▼ と同じ値（Q-419）
    start->onChange = edited;
}

void SlicePanel::showRegion(int index, Region* region, bool whole)
{
    loading = true;
    current = region;
    setTitle(whole ? juce::String("REGION") : "SLICE " + juce::String(index + 1));
    const auto& s = region->settings;
    envSet.setSelectedItemIndex(s.envSet, juce::dontSendNotification);
    loop.setSelectedItemIndex(s.loop, juce::dontSendNotification);
    key.setSelectedItemIndex(s.key, juce::dontSendNotification);
    end.setSelected(s.end);
    loopDir.setSelected(s.loopDir);
    noteOff.setSelected(s.noteOff);
    const float length = juce::jmax(0.0001f, region->end - region->start);
    start->getSlider().setValue(100.0 * (region->playStart - region->start) / length, juce::sendNotificationSync);
    loading = false;
}

void SlicePanel::store()
{
    if (current == nullptr || loading)
        return;
    auto& s = current->settings;
    s.envSet = envSet.getSelectedItemIndex();
    s.loop = loop.getSelectedItemIndex();
    s.key = key.getSelectedItemIndex();
    s.end = end.getSelected();
    s.loopDir = loopDir.getSelected();
    s.noteOff = noteOff.getSelected();
    const float length = current->end - current->start;
    current->playStart = juce::jlimit(current->start, current->end - 0.001f,
                                      current->start + (float) start->getSlider().getValue() / 100.0f * length);
}

void SlicePanel::resized()
{
    using namespace layout;
    auto area = getContentBounds();
    const int labelWidth = 88;
    placeLabelled(area.removeFromTop(row), envSetLabel, envSet, labelWidth);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), endLabel, end, labelWidth);
    area.removeFromTop(space);
    auto loopRow = area.removeFromTop(row);
    loopLabel.setBounds(loopRow.removeFromLeft(labelWidth));
    loopDir.setBounds(loopRow.removeFromRight(80));
    loopRow.removeFromRight(space);
    loop.setBounds(loopRow);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), noteOffLabel, noteOff, labelWidth);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), keyLabel, key, labelWidth);
    area.removeFromTop(pad);
    placeKnobs(area.removeFromTop(knobH), { start.get(), tune.get(), vol.get(), pan.get() }, knobW);
}

// ---- EnvGraph ----
EnvGraph::EnvGraph()
{
    setComponentID("env-graph");
}

void EnvGraph::setEnvelope(const envscale::Adsr& e)
{
    env = e;
    repaint();
}

void EnvGraph::setLocked(bool shouldLock)
{
    if (locked && !shouldLock)
        visibleMs = envscale::clampVisible(envscale::fitVisible(env)); // 外した瞬間の見え方を保つ
    locked = shouldLock;
    repaint();
}

void EnvGraph::beginEdit()
{
    frozenMs = getVisibleMs();
    editing = true;
}

void EnvGraph::endEdit()
{
    editing = false;
    repaint();
}

double EnvGraph::getVisibleMs() const
{
    if (!locked)
        return visibleMs;
    return editing ? frozenMs : envscale::fitVisible(env);
}

juce::Rectangle<float> EnvGraph::plotBounds() const
{
    return getLocalBounds().toFloat().withTrimmedBottom((float) layout::ruler);
}

void EnvGraph::zoomBy(double factor)
{
    if (locked)
    {
        setLocked(false);
        if (onLockChanged)
            onLockChanged(false);
    }
    visibleMs = envscale::clampVisible(visibleMs * factor);
    repaint();
}

void EnvGraph::mouseDown(const juce::MouseEvent&)
{
    dragStartMs = getVisibleMs();
}

void EnvGraph::mouseDrag(const juce::MouseEvent& e)
{
    // 目盛りの欄を上下にドラッグして拡大縮小する（上で拡大）
    if (e.getMouseDownY() < (int) plotBounds().getBottom())
        return;
    if (locked)
    {
        setLocked(false);
        if (onLockChanged)
            onLockChanged(false);
    }
    visibleMs = envscale::clampVisible(dragStartMs * std::pow(2.0, (double) e.getDistanceFromDragStartY() / 60.0));
    repaint();
}

void EnvGraph::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    zoomBy(std::pow(2.0, -(double) wheel.deltaY * 3.0));
}

void EnvGraph::paint(juce::Graphics& g)
{
    const auto plot = plotBounds();
    neu::drawInset(g, plot, 10.0f, palette::well(), 1.0f);

    const double visible = getVisibleMs();
    const auto inner = plot.reduced(12.0f, 14.0f);
    const auto toX = [&](double t) { return inner.getX() + (float) (t / visible) * inner.getWidth(); };
    const auto yFor = [&](double level) { return inner.getBottom() - (float) level * inner.getHeight(); };

    // 背景の縦線と、時間の目盛り
    const double step = envscale::tickStep(visible);
    const auto rulerArea = getLocalBounds().toFloat().withTop(plot.getBottom());
    g.setFont(uiFont(10.5f));
    for (int i = 0;; ++i)
    {
        const double t = step * i;
        if (t > visible + 1e-6)
            break;
        const float x = toX(t);
        g.setColour(palette::outline.withAlpha(i == 0 ? 0.9f : 0.45f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY() + 4.0f, plot.getBottom() - 4.0f);
        g.setColour(palette::textDim());
        g.drawVerticalLine(juce::roundToInt(x), rulerArea.getY() + 2.0f, rulerArea.getY() + 6.0f);
        const auto label = juce::Rectangle<float>(x - 32.0f, rulerArea.getY() + 6.0f, 64.0f, 16.0f);
        g.drawText(envscale::formatTime(t), i == 0 ? label.withX(x - 2.0f) : label,
                   i == 0 ? juce::Justification::centredLeft : juce::Justification::centred);
    }

    // ENV の形
    const double hold = envscale::sustainWidth(locked, visible, env);
    const double t1 = env.attack, t2 = t1 + env.decay, t3 = t2 + hold, t4 = t3 + env.release;
    const juce::Point<float> p0(toX(0.0), yFor(0.0)), p1(toX(t1), yFor(1.0)), p2(toX(t2), yFor(env.sustain)),
        p3(toX(t3), yFor(env.sustain)), p4(toX(t4), yFor(0.0));

    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(plot.reduced(2.0f).toNearestInt());

    juce::Path curve;
    curve.startNewSubPath(p0);
    for (auto p : { p1, p2, p3, p4 })
        curve.lineTo(p);
    juce::Path fill = curve;
    fill.lineTo(p0);
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(palette::line.withAlpha(0.30f), 0.0f, inner.getY(),
                                           palette::line.withAlpha(0.02f), 0.0f, inner.getBottom(), false));
    g.fillPath(fill);
    g.setColour(palette::line.withAlpha(0.25f));
    g.strokePath(curve, juce::PathStrokeType(5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(palette::line);
    g.strokePath(curve, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // ノートを離した位置
    juce::Path offLine;
    offLine.startNewSubPath(p3.x, plot.getY() + 6.0f);
    offLine.lineTo(p3.x, plot.getBottom() - 6.0f);
    juce::Path dashed;
    const float dashes[] = { 3.0f, 3.0f };
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, offLine, dashes, 2);
    g.setColour(palette::textDim());
    g.fillPath(dashed);
    g.setFont(uiFont(10.0f, true));
    g.drawText("NOTE OFF", juce::Rectangle<float>(p3.x + 4.0f, plot.getY() + 4.0f, 64.0f, 14.0f), juce::Justification::centredLeft);

    for (auto p : { p1, p2, p3 })
    {
        g.setColour(palette::well());
        g.fillEllipse(p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f);
        g.setColour(palette::line);
        g.drawEllipse(p.x - 4.0f, p.y - 4.0f, 8.0f, 8.0f, 2.0f);
    }

    // 縮尺の状態（右上）
    g.setColour(locked ? palette::accent.brighter(0.2f) : palette::textDim());
    g.setFont(uiFont(10.5f, true).withExtraKerningFactor(0.06f));
    g.drawText(locked ? "FIT" : "VIEW " + envscale::formatTime(visible),
               plot.reduced(10.0f, 6.0f).removeFromTop(14.0f), juce::Justification::centredRight);
}

// ---- EnvPanel ----
EnvPanel::EnvPanel() : Panel("env", "ENV")
{
    a = std::make_unique<Knob>("ATTACK", 0.0, 10000.0, 12.0, " ms");
    d = std::make_unique<Knob>("DECAY", 0.0, 10000.0, 320.0, " ms");
    s = std::make_unique<Knob>("SUSTAIN", 0.0, 1.0, 0.72, "", 2);
    r = std::make_unique<Knob>("RELEASE", 0.0, 10000.0, 180.0, " ms");
    for (auto* k : { a.get(), d.get(), r.get() })
        k->getSlider().setSkewFactorFromMidPoint(500.0);

    lockButton.raisedStyle = true;
    lockButton.setClickingTogglesState(true);
    lockButton.setTooltip("Fit the envelope to the view");
    lockButton.onClick = [this] { graph.setLocked(lockButton.getToggleState()); };
    graph.onLockChanged = [this](bool isLocked) { lockButton.setToggleState(isLocked, juce::dontSendNotification); };

    for (juce::Component* c : { (juce::Component*) &envIndex, (juce::Component*) &lockButton, (juce::Component*) &graph })
        addAndMakeVisible(c);
    for (auto* k : { a.get(), d.get(), s.get(), r.get() })
    {
        addAndMakeVisible(k);
        k->onChange = [this] { storeKnobs(); };
        k->getSlider().onDragStart = [this] { graph.beginEdit(); };
        k->getSlider().onDragEnd = [this] { graph.endEdit(); };
    }
    loadKnobs();
}

void EnvPanel::loadKnobs()
{
    loading = true;
    const auto& e = sets[(size_t) currentSet];
    a->getSlider().setValue(e.attack, juce::sendNotificationSync);
    d->getSlider().setValue(e.decay, juce::sendNotificationSync);
    s->getSlider().setValue(e.sustain, juce::sendNotificationSync);
    r->getSlider().setValue(e.release, juce::sendNotificationSync);
    loading = false;
    graph.setEnvelope(e);
}

void EnvPanel::storeKnobs()
{
    if (loading)
        return;
    auto& e = sets[(size_t) currentSet];
    e = { a->getSlider().getValue(), d->getSlider().getValue(), s->getSlider().getValue(), r->getSlider().getValue() };
    graph.setEnvelope(e);
}

void EnvPanel::showSet(int setIndex, int sliceIndex)
{
    currentSet = juce::jlimit(0, (int) sets.size() - 1, setIndex);
    currentSlice = sliceIndex;
    loadKnobs();
    repaint();
}

void EnvPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    // どのセットを表示しているか（選んでいるスライスのセット）
    auto info = getTitleRow().withTrimmedLeft(envIndex.getRight() - getTitleRow().getX() + layout::pad)
                    .withTrimmedRight(layout::row + layout::space);
    g.setFont(uiFont(12.0f, true).withExtraKerningFactor(0.06f));
    g.setColour(palette::accent.brighter(0.3f));
    const juce::String setName = "SET " + juce::String::charToString((juce::juce_wchar) ('A' + currentSet));
    g.drawText(setName, info, juce::Justification::centredLeft);
    g.setColour(palette::textDim());
    g.setFont(uiFont(12.0f));
    g.drawText("used by slice " + juce::String(currentSlice + 1),
               info.withTrimmedLeft(juce::roundToInt(juce::GlyphArrangement::getStringWidth(uiFont(12.0f, true), setName)) + 16),
               juce::Justification::centredLeft);
    g.drawText("drag the time ruler or use the wheel to zoom", info, juce::Justification::centredRight);
}

void EnvPanel::resized()
{
    using namespace layout;
    auto titleRow = getTitleRow();
    envIndex.setBounds(titleRow.withTrimmedLeft(getTitleTextWidth()).withWidth(4 * 32));
    lockButton.setBounds(titleRow.removeFromRight(row));

    auto area = getContentBounds();
    auto knobs = area.removeFromRight(envKnobs);
    area.removeFromRight(pad);
    graph.setBounds(area);

    auto top = knobs.removeFromTop(knobH);
    a->setBounds(top.removeFromLeft(knobW));
    d->setBounds(top.removeFromRight(knobW));
    knobs.removeFromTop(space);
    auto bottomRow = knobs.removeFromTop(knobH);
    s->setBounds(bottomRow.removeFromLeft(knobW));
    r->setBounds(bottomRow.removeFromRight(knobW));
}

// ---- SequencePanel ----
SequencePanel::SequencePanel() : Panel("sequence", "MODE")
{
    setupCombo(mode, { "Key Map", "Sequence", "Nearest Pitch" }, 1);
    mode.onChange = [this] {
        const bool isSequence = mode.getSelectedItemIndex() == 1;
        addButton.setVisible(isSequence);
        autoButton.setVisible(isSequence);
        repaint();
    };
    addAndMakeVisible(mode);
    addAndMakeVisible(addButton);
    addAndMakeVisible(autoButton);
}

juce::Rectangle<int> SequencePanel::listBounds() const
{
    return getContentBounds().withTrimmedBottom(layout::row + layout::space);
}

juce::Rectangle<int> SequencePanel::stepRow(int index) const
{
    return listBounds().withHeight(24).translated(0, index * 26);
}

void SequencePanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    const auto list = listBounds();

    if (mode.getSelectedItemIndex() != 1)
    {
        const bool keyMap = mode.getSelectedItemIndex() == 0;
        neu::drawInset(g, getContentBounds().toFloat(), 8.0f, palette::well(), 0.6f);
        g.setColour(palette::textDim());
        g.setFont(uiFont(12.5f));
        g.drawFittedText(keyMap ? "Each slice plays on its own key.\nSlices start at C3. Keyswitches: C0 - B0."
                                : "Each layer plays the slice whose pitch\nis nearest to the key you press.",
                         getContentBounds().reduced(layout::pad), juce::Justification::centred, 3);
        return;
    }

    neu::drawInset(g, list.toFloat().expanded(4.0f, 4.0f), 8.0f, palette::well(), 0.6f);
    g.setFont(uiFont(12.5f));
    for (int i = 0; i < steps.size(); ++i)
    {
        auto row = stepRow(i);
        if (row.getBottom() > list.getBottom())
            break;
        if (i == current)
        {
            g.setColour(palette::selection);
            g.fillRoundedRectangle(row.toFloat(), 6.0f);
        }
        g.setColour(i == current ? palette::accent.brighter(0.3f) : palette::textDim());
        g.drawText(juce::String(i + 1), row.removeFromLeft(28), juce::Justification::centred);
        g.setColour(palette::text);
        g.drawText(steps[i], row.withTrimmedLeft(4), juce::Justification::centredLeft);
    }
}

void SequencePanel::resized()
{
    using namespace layout;
    mode.setBounds(getTitleRow().removeFromRight(168));
    auto bar = getContentBounds().removeFromBottom(row);
    addButton.setBounds(bar.removeFromLeft(96));
    bar.removeFromLeft(space);
    autoButton.setBounds(bar.removeFromLeft(80));
}

void SequencePanel::mouseDown(const juce::MouseEvent& e)
{
    if (mode.getSelectedItemIndex() != 1)
        return;
    for (int i = 0; i < steps.size(); ++i)
        if (stepRow(i).contains(e.getPosition()) && stepRow(i).getBottom() <= listBounds().getBottom())
        {
            current = i;
            repaint();
        }
}

// ---- MacroStrip ----
MacroStrip::MacroStrip()
{
    setComponentID("macros");
    for (size_t i = 0; i < macros.size(); ++i)
    {
        macros[i] = std::make_unique<Knob>(juce::String((int) i + 1), 0.0, 100.0, 0.0, " %");
        macros[i]->setCompact(true);
        macros[i]->setComponentID("macro-" + juce::String((int) i + 1));
        addAndMakeVisible(*macros[i]);
    }
}

void MacroStrip::paint(juce::Graphics& g)
{
    // 見出しは左端に縦書きで置き、上に見出しの行を取らない
    const auto column = getLocalBounds().removeFromLeft(layout::label).toFloat();
    g.setColour(palette::textDim());
    g.setFont(uiFont(11.5f, true).withExtraKerningFactor(0.12f));
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, column.getCentreX(), column.getCentreY()));
    g.drawText("MACRO", column.withSizeKeepingCentre(column.getHeight(), column.getWidth()), juce::Justification::centred);
}

void MacroStrip::resized()
{
    using namespace layout;
    auto area = getLocalBounds();
    area.removeFromLeft(label + space);
    const int cell = smallKnobW; // 幅 48 × 高さ 48（本体 32 ＋ 名前 16）
    for (int i = 0; i < (int) macros.size(); ++i)
    {
        const int column = i % 4, rowIndex = i / 4;
        macros[(size_t) i]->setBounds(area.getX() + column * (cell + space), area.getY() + rowIndex * cell, cell, cell);
    }
}
} // namespace madizer::gui
