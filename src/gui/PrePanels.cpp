#include "gui/PrePanels.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

#include <cmath>

namespace madizer::gui
{
// ---- ChainPanel ----
ChainPanel::ChainPanel(const juce::String& componentId, const juce::String& title, PreStage s)
    : Panel(componentId, title), stage(s)
{
    addAndMakeVisible(addButton);
    addButton.onClick = [this] { showAddMenu(); };

    if (stage == PreStage::slice)
    {
        addAndMakeVisible(prevSlice);
        addAndMakeVisible(nextSlice);
        prevSlice.onClick = [this] { if (onStepSlice) onStepSlice(-1); };
        nextSlice.onClick = [this] { if (onStepSlice) onStepSlice(1); };
    }
}

void ChainPanel::setChain(PreChain* newChain)
{
    // 同じチェーンなら選択を保つ（ページを開き直したとき）
    if (newChain != chain)
        selected = -1;
    chain = newChain;
    if (selected >= size())
        selected = -1;
    dragFrom = dropIndex = -1;
    refreshRows();
}

void ChainPanel::select(int index)
{
    selected = (index >= 0 && index < size()) ? index : -1;
    repaint();
}

void ChainPanel::setSliceLabel(const juce::String& text)
{
    sliceLabel = text;
    repaint();
}

juce::Rectangle<int> ChainPanel::rowBounds(int index) const
{
    return getContentBounds().withHeight(layout::layerRow).translated(0, index * (layout::layerRow + layout::space));
}

juce::Rectangle<int> ChainPanel::gripBounds(int index) const
{
    return rowBounds(index).removeFromLeft(layout::layerRow);
}

juce::Rectangle<int> ChainPanel::sliceLabelBounds() const
{
    auto r = getTitleRow();
    r.removeFromRight(layout::row);   // ▶
    return r.removeFromRight(64);
}

int ChainPanel::insertIndexAt(int y) const
{
    for (int i = 0; i < size(); ++i)
        if (y < rowBounds(i).getCentreY())
            return i;
    return size();
}

void ChainPanel::refreshRows()
{
    const int n = size();
    while ((int) powerButtons.size() > n)
        powerButtons.pop_back();
    while ((int) powerButtons.size() < n)
    {
        auto b = std::make_unique<IconButton>("power", IconButton::Icon::power);
        b->setClickingTogglesState(true);
        b->setWantsKeyboardFocus(false);
        auto* raw = b.get();
        b->onClick = [this, raw] {
            for (int i = 0; i < (int) powerButtons.size(); ++i)
                if (powerButtons[(size_t) i].get() == raw && chain != nullptr)
                {
                    chain->setEnabled(i, raw->getToggleState());
                    changed();
                }
        };
        addAndMakeVisible(*b);
        powerButtons.push_back(std::move(b));
    }
    for (int i = 0; i < n; ++i)
        powerButtons[(size_t) i]->setToggleState(chain->step(i).enabled, juce::dontSendNotification);
    resized();
    repaint();
}

void ChainPanel::changed()
{
    repaint();
    if (onChanged)
        onChanged();
}

void ChainPanel::addOp(PreOp op)
{
    if (chain == nullptr || ! chain->add(op, stage))
        return;
    selected = chain->size() - 1;
    refreshRows();
    changed();
    if (onSelect)
        onSelect(selected);
}

void ChainPanel::removeStep(int index)
{
    if (chain == nullptr || index < 0 || index >= chain->size())
        return;
    chain->remove(index);
    const bool lostSelection = selected == index;
    if (lostSelection)
        selected = -1;
    else if (selected > index)
        --selected;
    refreshRows();
    changed();
    if (lostSelection && onSelect)
        onSelect(-1);
}

void ChainPanel::moveStep(int from, int insertIndex)
{
    if (chain == nullptr || from < 0 || from >= chain->size())
        return;
    const int to = juce::jlimit(0, chain->size() - 1, insertIndex > from ? insertIndex - 1 : insertIndex);
    if (to == from)
        return;
    chain->move(from, to);
    // 選んでいる処理を追いかける
    if (selected == from)
        selected = to;
    else if (from < selected && selected <= to)
        --selected;
    else if (to <= selected && selected < from)
        ++selected;
    refreshRows();
    changed();
    if (onSelect && selected >= 0)
        onSelect(selected);
}

void ChainPanel::showAddMenu()
{
    juce::PopupMenu menu;
    const auto ops = allowedOps(stage);
    for (size_t i = 0; i < ops.size(); ++i)
        menu.addItem((int) i + 1, preOpName(ops[i]));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&addButton),
                       [safe = juce::Component::SafePointer<ChainPanel>(this), ops](int result) {
                           if (safe != nullptr && result > 0)
                               safe->addOp(ops[(size_t) result - 1]);
                       });
}

void ChainPanel::showRowMenu(int index)
{
    juce::PopupMenu menu;
    menu.addItem(1, "Remove");
    menu.addItem(2, "Move up", index > 0);
    menu.addItem(3, "Move down", index < size() - 1);
    menu.showMenuAsync(juce::PopupMenu::Options(),
                       [safe = juce::Component::SafePointer<ChainPanel>(this), index](int result) {
                           if (safe == nullptr)
                               return;
                           if (result == 1)
                               safe->removeStep(index);
                           else if (result == 2)
                               safe->moveStep(index, index - 1);
                           else if (result == 3)
                               safe->moveStep(index, index + 2);
                       });
}

void ChainPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);

    if (stage == PreStage::slice)
    {
        g.setColour(palette::text);
        g.setFont(uiFont(11.5f, true));
        g.drawText(sliceLabel, sliceLabelBounds(), juce::Justification::centred);
    }

    for (int i = 0; i < size(); ++i)
    {
        // LAYERS の行と同じ形の箱。選んだ行は明るい面と縁、左端に銀色の帯
        auto row = rowBounds(i);
        const bool isSelected = i == selected;
        const auto& step = chain->step(i);
        const auto box = row.toFloat().reduced(0.5f);
        g.setColour(isSelected ? palette::selection : palette::raised);
        g.fillRect(box);
        g.setColour(isSelected ? palette::accent.withAlpha(0.7f) : palette::edge());
        g.drawRect(box, 1.0f);
        if (isSelected)
        {
            g.setColour(palette::line);
            g.fillRect(box.withWidth(2.0f));
        }

        // 並べ替えの取っ手（≡）
        const auto grip = row.removeFromLeft(layout::layerRow).toFloat().withSizeKeepingCentre(12.0f, 9.0f);
        g.setColour(isSelected ? palette::line : palette::textDim());
        for (int k = 0; k < 3; ++k)
            g.fillRect(grip.getX(), grip.getY() + (float) k * 4.0f, grip.getWidth(), 1.0f);

        row.removeFromRight(layout::layerRow);   // 電源ボタン
        g.setColour(! step.enabled ? palette::textDim() : (isSelected ? palette::line : palette::text));
        g.setFont(uiFont(12.0f, isSelected));
        g.drawText(preOpName(step.op), row, juce::Justification::centredLeft, true);
    }

    // ドラッグ中：差し込む位置の横線
    if (dragFrom >= 0 && dropIndex >= 0 && size() > 0)
    {
        const int y = dropIndex < size() ? rowBounds(dropIndex).getY() - layout::space / 2
                                         : rowBounds(size() - 1).getBottom() + layout::space / 2;
        const auto content = getContentBounds();
        g.setColour(palette::line);
        g.fillRect(content.getX(), y - 1, content.getWidth(), 2);
    }
}

void ChainPanel::resized()
{
    for (int i = 0; i < (int) powerButtons.size(); ++i)
        powerButtons[(size_t) i]->setBounds(rowBounds(i).removeFromRight(layout::layerRow).withSizeKeepingCentre(layout::row, layout::row));

    addButton.setBounds(rowBounds(size()).withHeight(layout::row));

    if (stage == PreStage::slice)
    {
        auto titleRow = getTitleRow();
        nextSlice.setBounds(titleRow.removeFromRight(layout::row));
        titleRow.removeFromRight(sliceLabelBounds().getWidth());
        prevSlice.setBounds(titleRow.removeFromRight(layout::row));
    }
}

void ChainPanel::mouseDown(const juce::MouseEvent& e)
{
    dragFrom = dropIndex = -1;
    for (int i = 0; i < size(); ++i)
    {
        if (! rowBounds(i).contains(e.getPosition()))
            continue;
        selected = i;
        repaint();
        if (onSelect)
            onSelect(i);
        if (e.mods.isPopupMenu())
            showRowMenu(i);
        else if (gripBounds(i).contains(e.getPosition()))
            dragFrom = i;
        return;
    }
}

void ChainPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (dragFrom < 0)
        return;
    dropIndex = insertIndexAt(e.getPosition().y);
    repaint();
}

void ChainPanel::mouseUp(const juce::MouseEvent&)
{
    const int from = dragFrom, to = dropIndex;
    dragFrom = dropIndex = -1;
    if (from >= 0 && to >= 0)
        moveStep(from, to);
    repaint();
}

// ---- HarmonicEqEditor ----
void HarmonicEqEditor::setGains(harmoniceq::Gains* newGains)
{
    gains = newGains;
    repaint();
}

juce::Rectangle<float> HarmonicEqEditor::plot() const
{
    // 左に dB の目盛り、下に倍音の番号を書く
    return getLocalBounds().toFloat().withTrimmedLeft(28.0f).withTrimmedBottom((float) layout::label).reduced(0.0f, 4.0f);
}

int HarmonicEqEditor::barAt(float x) const
{
    const auto p = plot();
    const float w = p.getWidth() / (float) harmoniceq::count;
    return juce::jlimit(0, harmoniceq::count - 1, (int) std::floor((x - p.getX()) / w));
}

float HarmonicEqEditor::toY(float db) const
{
    const auto p = plot();
    return juce::jmap(db, harmoniceq::maxDb, harmoniceq::minDb, p.getY(), p.getBottom());
}

float HarmonicEqEditor::dbAt(float y) const
{
    const auto p = plot();
    const float db = juce::jmap(y, p.getY(), p.getBottom(), harmoniceq::maxDb, harmoniceq::minDb);
    return juce::jlimit(harmoniceq::minDb, harmoniceq::maxDb, db);
}

void HarmonicEqEditor::drawTo(int bar, float db)
{
    if (gains == nullptr)
        return;
    // 速く動かして飛ばした棒も、間を直線で埋めて描く
    if (lastBar >= 0 && lastBar != bar)
    {
        const int step = bar > lastBar ? 1 : -1;
        for (int b = lastBar + step; b != bar; b += step)
            gains->set(b, juce::jmap((float) (b - lastBar), 0.0f, (float) (bar - lastBar), lastDb, db));
    }
    gains->set(bar, db);
    lastBar = bar;
    lastDb = db;
    repaint();
    if (onEdited)
        onEdited();
}

void HarmonicEqEditor::mouseDown(const juce::MouseEvent& e)
{
    if (gains == nullptr)
        return;
    const int bar = barAt((float) e.x);
    lastBar = -1;
    if (e.mods.isPopupMenu())
    {
        gains->reset(bar);
        repaint();
        if (onEdited)
            onEdited();
        return;
    }
    drawTo(bar, dbAt((float) e.y));
}

void HarmonicEqEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (gains == nullptr || e.mods.isPopupMenu())
        return;
    drawTo(barAt((float) e.x), dbAt((float) e.y));
}

void HarmonicEqEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (gains == nullptr)
        return;
    gains->reset(barAt((float) e.x));
    lastBar = -1;
    repaint();
    if (onEdited)
        onEdited();
}

void HarmonicEqEditor::paint(juce::Graphics& g)
{
    const auto p = plot();
    skin::drawInset(g, p.expanded(0.0f, 4.0f), 6.0f, palette::well(), 1.0f);

    // dB の目盛り：+12・0・-12・-24
    g.setFont(uiFont(10.0f));
    for (float db : { 12.0f, 0.0f, -12.0f, -24.0f })
    {
        const float y = toY(db);
        g.setColour(db == 0.0f ? palette::text.withAlpha(0.45f) : palette::outline.brighter(0.15f));
        g.fillRect(p.getX(), y - (db == 0.0f ? 0.5f : 0.0f), p.getWidth(), db == 0.0f ? 1.0f : 0.6f);
        g.setColour(palette::textDim());
        g.drawText((db > 0.0f ? "+" : "") + juce::String((int) db), juce::Rectangle<float>(0.0f, y - 7.0f, 24.0f, 14.0f),
                   juce::Justification::centredRight);
    }

    const float w = p.getWidth() / (float) harmoniceq::count;
    const float zeroY = toY(0.0f);
    for (int i = 0; i < harmoniceq::count; ++i)
    {
        const float x = p.getX() + w * (float) i;
        const float db = gains != nullptr ? gains->db[(size_t) i] : 0.0f;
        const float y = toY(db);
        const auto bar = juce::Rectangle<float>(x + 2.0f, juce::jmin(y, zeroY), w - 4.0f, juce::jmax(1.5f, std::abs(y - zeroY)));
        g.setColour(db == 0.0f ? palette::text.withAlpha(0.25f) : palette::line.withAlpha(0.75f));
        g.fillRect(bar);
        // 値の先に明るい横線（つまんでいる高さ）
        g.setColour(palette::line);
        g.fillRect(x + 2.0f, y - 1.0f, w - 4.0f, 2.0f);

        // 番号：1 と 4 の倍数だけ
        if (i == 0 || (i + 1) % 4 == 0)
        {
            g.setColour(palette::textDim());
            g.drawText(juce::String(i + 1), juce::Rectangle<float>(x, p.getBottom() + 4.0f, w, (float) layout::label),
                       juce::Justification::centred);
        }
    }
}

// ---- PreEditPanel ----
PreEditPanel::PreEditPanel() : Panel("pre-edit", "EDIT")
{
    center = std::make_unique<Knob>("CENTER", 0.0, 100.0, 80.0, " %");
    drift = std::make_unique<Knob>("DRIFT", 0.0, 100.0, 80.0, " %");
    for (auto* k : { center.get(), drift.get() })
    {
        k->onChange = [this] { storeFlatten(); };
        addChildComponent(*k);   // 事前処理はモジュレーションできない（マスター R-1）。setModTarget は付けない
    }
    addChildComponent(eq);
    addChildComponent(resetButton);
    eq.setGains(&gains);
    eq.onEdited = [this] {
        if (step != nullptr)
            step->params = gains.toVar();
        if (onEdited)
            onEdited();
    };
    resetButton.onClick = [this] {
        gains.resetAll();
        eq.repaint();
        if (step != nullptr)
            step->params = gains.toVar();
        if (onEdited)
            onEdited();
    };
    showStep(nullptr);
}

void PreEditPanel::storeFlatten()
{
    if (loading || step == nullptr || step->op != PreOp::pitchFlatten)
        return;
    flatten.center = (float) center->getSlider().getValue() / 100.0f;
    flatten.drift = (float) drift->getSlider().getValue() / 100.0f;
    step->params = flatten.toVar();
    if (onEdited)
        onEdited();
}

void PreEditPanel::showStep(PreStep* newStep)
{
    step = newStep;
    const auto op = step != nullptr ? step->op : PreOp::normalize;
    const bool isFlatten = step != nullptr && op == PreOp::pitchFlatten;
    const bool isEq = step != nullptr && op == PreOp::harmonicEq;

    setTitle(step != nullptr ? "EDIT: " + preOpName(op).toUpperCase() : "EDIT");

    loading = true;
    if (isFlatten)
    {
        flatten = {};
        flatten.fromVar(step->params);
        step->params = flatten.toVar();   // 設定がまだない処理には初期値を書く
        center->getSlider().setValue(flatten.center * 100.0, juce::sendNotificationSync);
        drift->getSlider().setValue(flatten.drift * 100.0, juce::sendNotificationSync);
    }
    if (isEq)
    {
        gains.fromVar(step->params);
        step->params = gains.toVar();
    }
    loading = false;

    center->setVisible(isFlatten);
    drift->setVisible(isFlatten);
    eq.setVisible(isEq);
    resetButton.setVisible(isEq);
    eq.repaint();
    repaint();
}

juce::Rectangle<int> PreEditPanel::noteArea() const
{
    // Pitch Flatten の説明：つまみの右
    auto area = getContentBounds();
    area.removeFromLeft(2 * layout::layerColumn + layout::space);
    return area.withHeight(layout::knobH);
}

void PreEditPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);

    // 事前処理は鳴らすピッチと一緒に周波数がずれる（マスター R-3）
    if (step != nullptr)
    {
        auto titleRow = getTitleRow();
        if (resetButton.isVisible())
            titleRow.removeFromRight(resetButton.getWidth() + layout::space);
        g.setColour(palette::textDim());
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        g.drawText("MOVES WITH PITCH", titleRow, juce::Justification::centredRight);
    }

    g.setFont(uiFont(12.0f));
    if (step == nullptr)
    {
        g.setColour(palette::textDim());
        g.drawText("Select a process in a chain", getContentBounds(), juce::Justification::centred);
    }
    else if (step->op == PreOp::pitchFlatten)
    {
        g.setColour(palette::textDim());
        g.setFont(uiFont(11.0f));
        g.drawFittedText("CENTER pulls the pitch toward the slice's mean.\n"
                         "DRIFT evens out slow wandering and keeps the vibrato.\n"
                         "The result is drawn in ANALYSIS below.",
                         noteArea(), juce::Justification::centredLeft, 3);
    }
    else if (step->op != PreOp::harmonicEq)
    {
        g.setColour(palette::textDim());
        g.drawText("Settings for " + preOpName(step->op) + " come later", getContentBounds(), juce::Justification::centred);
    }
}

void PreEditPanel::resized()
{
    auto area = getContentBounds();
    auto knobs = area.withHeight(layout::knobH);
    center->setBounds(knobs.removeFromLeft(layout::layerColumn));
    drift->setBounds(knobs.removeFromLeft(layout::layerColumn));
    eq.setBounds(area);
    resetButton.setBounds(getTitleRow().removeFromRight(64));
}

// ---- AnalysisView ----
AnalysisView::AnalysisView(SampleModel& m) : Panel("pre-analysis", "ANALYSIS"), model(m), peaks(SampleModel::demoPeaks())
{
}

void AnalysisView::showFlatten(const pitchflatten::Params* params)
{
    hasFlatten = params != nullptr;
    if (params != nullptr)
        flatten = *params;
    repaint();
}

void AnalysisView::setNormalized(bool shouldBeNormalized)
{
    normalized = shouldBeNormalized;
    repaint();
}

juce::Rectangle<int> AnalysisView::plotBounds() const
{
    return getContentBounds();
}

float AnalysisView::toX(float t) const
{
    const auto inner = plotBounds().reduced(layout::space, 0);
    return (float) inner.getX() + (t - viewStart) / viewLength * (float) inner.getWidth();
}

void AnalysisView::setView(float start, float length)
{
    viewLength = juce::jlimit(minViewLength, 1.0f, length);
    viewStart = juce::jlimit(0.0f, 1.0f - viewLength, start);
    repaint();
}

void AnalysisView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! e.mods.isCtrlDown() || ! plotBounds().contains(e.getPosition()))
    {
        Component::mouseWheelMove(e, wheel);
        return;
    }
    // マウスの下の位置が動かないように拡大縮小する（WaveformView と同じ式）
    const auto inner = plotBounds().reduced(layout::space, 0);
    const float frac = juce::jlimit(0.0f, 1.0f, (float) (e.x - inner.getX()) / (float) inner.getWidth());
    const float anchor = viewStart + frac * viewLength;
    const float newLength = juce::jlimit(minViewLength, 1.0f, viewLength * std::pow(2.0f, -wheel.deltaY * 4.0f));
    setView(anchor - frac * newLength, newLength);
}

void AnalysisView::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown() && plotBounds().contains(e.getPosition()))
    {
        scrolling = true;
        scrollStartView = viewStart;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    }
}

void AnalysisView::mouseDrag(const juce::MouseEvent& e)
{
    if (! scrolling)
        return;
    const float width = (float) plotBounds().reduced(layout::space, 0).getWidth();
    setView(scrollStartView - (float) e.getDistanceFromDragStartX() / width * viewLength, viewLength);
}

void AnalysisView::mouseUp(const juce::MouseEvent&)
{
    if (scrolling)
        setMouseCursor(juce::MouseCursor::NormalCursor);
    scrolling = false;
}

void AnalysisView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
        setView(0.0f, 1.0f);
}

void AnalysisView::paint(juce::Graphics& g)
{
    Panel::paint(g);

    // 見出しの行に凡例
    g.setColour(palette::textDim().withAlpha(0.6f));
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.06f));
    g.drawText(hasFlatten ? "DIM: BEFORE   BRIGHT: AFTER   THIN: PITCH   THICK: FLATTENED"
                          : "DIM: BEFORE   BRIGHT: AFTER",
               getTitleRow().withTrimmedLeft(getTitleTextWidth() + layout::space), juce::Justification::centredLeft);

    auto area = plotBounds();
    const int waveH = (area.getHeight() - layout::space) * 2 / 3;
    const auto waveArea = area.removeFromTop(waveH);
    area.removeFromTop(layout::space);
    const auto pitchArea = area;

    skin::drawInset(g, waveArea.toFloat(), 10.0f, palette::well(), 1.0f);
    skin::drawInset(g, pitchArea.toFloat(), 10.0f, palette::well(), 1.0f);

    const int sel = model.getSelected();
    const auto& region = model.region(sel);

    // 選んでいるスライスの範囲を明るくする（MAIN と同じ）
    for (auto r : { waveArea, pitchArea })
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(r.reduced(2));
        if (! model.isWhole())
        {
            const auto selArea = juce::Rectangle<float>(toX(region.start), (float) r.getY(), toX(region.end) - toX(region.start),
                                                        (float) r.getHeight());
            g.setColour(palette::accent.withAlpha(0.12f));
            g.fillRect(selArea);
            g.setColour(palette::accent.withAlpha(0.6f));
            g.drawVerticalLine(juce::roundToInt(selArea.getX()), (float) r.getY(), (float) r.getBottom());
            g.drawVerticalLine(juce::roundToInt(selArea.getRight()), (float) r.getY(), (float) r.getBottom());
        }
    }

    // 波形：処理前を薄く、処理後を重ねる。見本は音を処理しないので、Normalize がオンのときだけ処理後を大きく描く
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(waveArea.reduced(2));
        const float midY = (float) waveArea.getCentreY();
        const float half = (float) waveArea.getHeight() * 0.40f;
        const float gain = normalized ? 1.15f : 1.0f;
        juce::RectangleList<float> before, after;
        before.ensureStorageAllocated((int) peaks.size());
        after.ensureStorageAllocated((int) peaks.size());
        const float peakWidth = juce::jmax(1.0f, toX(1.0f / (float) peaks.size()) - toX(0.0f));
        const float barW = peakWidth > 1.0f ? std::ceil(peakWidth) : 1.0f;
        for (size_t i = 0; i < peaks.size(); ++i)
        {
            const float t = (float) i / (float) peaks.size();
            const float x = (float) juce::roundToInt(toX(t));
            if (x + peakWidth < (float) waveArea.getX() || x > (float) waveArea.getRight())
                continue;
            const float hBefore = juce::jmax(1.0f, peaks[i] * half * 2.0f);
            const float hAfter = juce::jmin(half * 2.2f, hBefore * gain);
            before.addWithoutMerging({ x, midY - hBefore * 0.5f, barW, hBefore });
            after.addWithoutMerging({ x, midY - hAfter * 0.5f, barW, hAfter });
        }
        g.setColour(palette::line.withAlpha(0.85f));
        g.fillRectList(after);
        g.setColour(palette::text.withAlpha(0.35f));
        g.fillRectList(before);
        g.setColour(palette::textDim());
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        g.drawText("WAVE", waveArea.reduced(layout::space, 4).withHeight(layout::label), juce::Justification::topLeft);
    }

    // ピッチ曲線：声のある所だけ（波形の山が小さい所は切る）。縦は ±1.2 半音
    {
        juce::Graphics::ScopedSaveState clip(g);
        g.reduceClipRegion(pitchArea.reduced(2));
        const float midY = (float) pitchArea.getCentreY();
        const float scale = (float) pitchArea.getHeight() * 0.42f / 1.2f;
        g.setColour(palette::outline.brighter(0.2f));
        g.drawHorizontalLine(juce::roundToInt(midY), (float) pitchArea.getX(), (float) pitchArea.getRight());

        const auto inner = pitchArea.reduced(layout::space, 0);
        juce::Path original;
        bool drawing = false;
        for (int px = inner.getX(); px <= inner.getRight(); ++px)
        {
            const float t = viewStart + (float) (px - inner.getX()) / (float) inner.getWidth() * viewLength;
            const size_t pi = (size_t) juce::jlimit(0, (int) peaks.size() - 1, (int) (t * (float) peaks.size()));
            if (peaks[pi] < 0.08f)
            {
                drawing = false;
                continue;
            }
            const float y = midY - pitchflatten::samplePitch(t) * scale;
            if (drawing)
                original.lineTo((float) px, y);
            else
                original.startNewSubPath((float) px, y);
            drawing = true;
        }
        g.setColour(palette::text.withAlpha(hasFlatten ? 0.45f : 0.8f));
        g.strokePath(original, juce::PathStrokeType(1.0f));

        if (hasFlatten)
        {
            juce::Path flat;
            bool started = false;
            const float x1 = juce::jmax((float) inner.getX(), toX(region.start));
            const float x2 = juce::jmin((float) inner.getRight(), toX(region.end));
            for (float px = x1; px <= x2; px += 1.0f)
            {
                const float t = viewStart + (px - (float) inner.getX()) / (float) inner.getWidth() * viewLength;
                const float y = midY - pitchflatten::smoothed(t, region.start, region.end, flatten.center, flatten.drift) * scale;
                if (started)
                    flat.lineTo(px, y);
                else
                    flat.startNewSubPath(px, y);
                started = true;
            }
            skin::strokeGlow(g, flat, palette::line, 2.2f);
        }

        g.setColour(palette::textDim());
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        g.drawText("PITCH", pitchArea.reduced(layout::space, 4).withHeight(layout::label), juce::Justification::topLeft);
    }

    // 拡大しているとき：下の端に、全体のどこを見ているかを細い帯で出す（MAIN と同じ）
    if (viewLength < 0.999f)
    {
        const auto track = juce::Rectangle<float>((float) pitchArea.getX() + 4.0f, (float) pitchArea.getBottom() - 6.0f,
                                                  (float) pitchArea.getWidth() - 8.0f, 3.0f);
        g.setColour(palette::outline.brighter(0.2f));
        g.fillRect(track);
        g.setColour(palette::line.withAlpha(0.7f));
        g.fillRect(track.withX(track.getX() + viewStart * track.getWidth()).withWidth(juce::jmax(4.0f, viewLength * track.getWidth())));
    }
}
} // namespace madizer::gui
