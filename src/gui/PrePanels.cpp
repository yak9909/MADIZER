#include "gui/PrePanels.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"
#include "gui/WaveView.h"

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
    endDrag();   // ドラッグの途中で差し替わったら、ドラッグはやめる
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
        b->addMouseListener(this, false);   // ホバーの印のため（mouseMove の注）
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
    menu.showMenuAsync(menuAtMouse(*this),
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
        // LAYERS の行と同じ形の箱
        auto row = rowBounds(i);
        const bool isSelected = i == selected;
        const auto& step = chain->step(i);
        // ドラッグ中は元の行を薄くして、どこから動かしたかを残す（写しはカーソルについて動く）
        const bool fading = i == dragFrom && ghost.isVisible();
        if (fading)
            g.beginTransparencyLayer(DragGhost::sourceOpacity);
        skin::drawListRow(g, row, isSelected, i == hovered);

        // 並べ替えの取っ手（≡）
        const auto grip = row.removeFromLeft(layout::layerRow).toFloat().withSizeKeepingCentre(12.0f, 9.0f);
        g.setColour(isSelected ? palette::line : palette::textDim());
        for (int k = 0; k < 3; ++k)
            g.fillRect(grip.getX(), grip.getY() + (float) k * 4.0f, grip.getWidth(), 1.0f);

        row.removeFromRight(layout::layerRow);   // 電源ボタン
        if (linkCountOf)
            row = skin::drawLinkBadge(g, row, linkCountOf(step), palette::textDim());
        g.setColour(! step.enabled ? palette::textDim() : (isSelected ? palette::line : palette::text));
        g.setFont(uiFont(12.0f, isSelected));
        g.drawText(preOpName(step.op), row, juce::Justification::centredLeft, true);
        if (fading)
            g.endTransparencyLayer();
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
    if (e.eventComponent != this)
        return;   // 電源ボタンのクリック（ホバーのために通知を受け取っている）では行を選ばない
    dragFrom = dropIndex = pressedRow = -1;
    for (int i = 0; i < size(); ++i)
    {
        if (! rowBounds(i).contains(e.getPosition()))
            continue;
        selected = i;
        repaint();
        if (onSelect)
            onSelect(i);
        if (e.mods.isPopupMenu())
        {
            if (! (onRowMenu && onRowMenu(i)))
                showRowMenu(i);
        }
        else if (gripBounds(i).contains(e.getPosition()))
            dragFrom = i;   // ≡ はすぐに並べ替えを始める
        else
            pressedRow = i;   // 名前の上：少し動いたら並べ替え（2026-12-09 の要望）
        return;
    }
}

void ChainPanel::mouseDrag(const juce::MouseEvent& e)
{
    if (e.eventComponent != this)
        return;
    if (dragFrom < 0 && pressedRow >= 0 && std::abs(e.getDistanceFromDragStartY()) >= layout::dragStart)
        dragFrom = pressedRow;
    if (dragFrom < 0 || dragFrom >= size())
        return;
    if (! ghost.isVisible())
    {
        // 動かし始め：行（電源ボタンも含む）の絵を写しにする。絵は今の見た目のまま撮る
        const auto row = rowBounds(dragFrom);
        ghost.start(*this, createComponentSnapshot(row, true), row, e.getMouseDownY());
        if (dragFrom < (int) powerButtons.size())
            powerButtons[(size_t) dragFrom]->setAlpha(DragGhost::sourceOpacity);
    }
    ghost.follow(e.y);
    dropIndex = insertIndexAt(e.getPosition().y);
    repaint();
}

void ChainPanel::endDrag()
{
    if (dragFrom >= 0 && dragFrom < (int) powerButtons.size())
        powerButtons[(size_t) dragFrom]->setAlpha(1.0f);
    ghost.stop();
}

void ChainPanel::mouseUp(const juce::MouseEvent& e)
{
    if (e.eventComponent != this)
        return;
    const int from = dragFrom, to = dropIndex;
    endDrag();
    dragFrom = dropIndex = pressedRow = -1;
    if (from >= 0 && to >= 0)
        moveStep(from, to);
    repaint();
}

int ChainPanel::rowAt(juce::Point<int> p) const
{
    for (int i = 0; i < size(); ++i)
        if (rowBounds(i).contains(p))
            return i;
    return -1;
}

void ChainPanel::setHovered(int index)
{
    if (index == hovered)
        return;
    hovered = index;
    repaint();
}

// ホバー：行の中の電源ボタンのマウスの通知も受け取る（refreshRows の addMouseListener）。
// JUCE は、電源ボタンから外へ直接出たとき、ボタンにだけ mouseExit を送るので、親だけでは印が残ってしまう
void ChainPanel::mouseMove(const juce::MouseEvent& e)
{
    setHovered(rowAt(e.getEventRelativeTo(this).getPosition()));
}

void ChainPanel::mouseEnter(const juce::MouseEvent& e)
{
    mouseMove(e);
}

void ChainPanel::mouseExit(const juce::MouseEvent&)
{
    // 自分から電源ボタンへ移ったときは、すぐあとにボタンの mouseEnter が来て行を求め直す
    setHovered(-1);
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
        // 値の先に明るい横線（つまんでいる高さ）。動かした棒は光らせる
        juce::Path tip;
        tip.addRectangle(x + 2.0f, y - 1.0f, w - 4.0f, 2.0f);
        if (db != 0.0f)
            skin::fillGlow(g, tip, palette::line, 4.0f);
        else
        {
            g.setColour(palette::line);
            g.fillPath(tip);
        }

        // 番号：1 と 4 の倍数だけ
        if (i == 0 || (i + 1) % 4 == 0)
        {
            g.setColour(palette::textDim());
            // 棒の幅より広い枠に書く（PROCESS が細いと棒の幅では 2 桁が入らず「...」になる）
            g.drawText(juce::String(i + 1), juce::Rectangle<float>(x + w * 0.5f - (float) layout::row * 0.5f, p.getBottom() + 4.0f,
                                                                   (float) layout::row, (float) layout::label),
                       juce::Justification::centred, false);
        }
    }
}

// ---- AnalysisView ----
AnalysisView::AnalysisView(SampleModel& m) : Panel("pre-analysis", "ANALYSIS"), model(m), peaks(m.peaks)
{
}

void AnalysisView::showFlatten(const pitchflatten::Params* params)
{
    hasFlatten = params != nullptr;
    if (params != nullptr)
        flatten = *params;
    repaint();
}

void AnalysisView::setPitchSource(PitchSource source)
{
    pitchSource = std::move(source);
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

void AnalysisView::setBeforePitchSource(PitchSource source)
{
    beforePitch = std::move(source);
    repaint();
}

void AnalysisView::setWaveSources(madizer::WaveformPyramidPtr before, madizer::WaveformPyramidPtr after)
{
    waveBefore = std::move(before);
    waveAfter = std::move(after);
    repaint();
}

// 本物の波形（D-110）：処理後（鳴らしている素材）を明るく、処理前（PRE を通す前。通していなければ描かない）を薄く重ねる。
// 列ごとの最小・最大を正負つきで（SAMPLE と同じ表）。高さは処理前のピークにそろえる（Normalize などの大きさの変化が見える）
void AnalysisView::paintRealWave(juce::Graphics& g, juce::Rectangle<int> waveArea)
{
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(waveArea.reduced(2));
    const float midY = (float) waveArea.getCentreY();
    const float half = (float) waveArea.getHeight() * 0.45f;
    const auto& reference = waveBefore != nullptr ? *waveBefore : *waveAfter;
    const float scale = half / juce::jmax(0.05f, juce::jmax(reference.peak(), waveAfter->peak()));
    const auto inner = plotBounds().reduced(layout::space, 0);
    const auto columns = [&](const madizer::WaveformPyramid& w, juce::RectangleList<float>& list) {
        const double n = w.numSamples();
        for (int x = juce::jmax(inner.getX(), waveArea.getX()); x < juce::jmin(inner.getRight(), waveArea.getRight()); ++x)
        {
            const double t0 = viewStart + (double) (x - inner.getX()) / inner.getWidth() * viewLength;
            const double t1 = viewStart + (double) (x + 1 - inner.getX()) / inner.getWidth() * viewLength;
            float lo = 0.0f, hi = 0.0f;
            w.query(t0 * n - 1.0, t1 * n + 1.0, 1, &lo, &hi);
            const float top = midY - hi * scale;
            list.addWithoutMerging({ (float) x, top, 1.0f, juce::jmax(1.0f, (hi - lo) * scale) });
        }
    };
    juce::RectangleList<float> after, before;
    columns(*waveAfter, after);
    if (waveBefore != nullptr)
        columns(*waveBefore, before);
    g.setColour(palette::line.withAlpha(0.85f));
    g.fillRectList(after);
    g.setColour(palette::text.withAlpha(0.35f));
    g.fillRectList(before);
    g.setColour(palette::textDim());
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
    g.drawText(waveBefore != nullptr ? "WAVE  (DIM: BEFORE PRE)" : "WAVE  (NO PRE)", waveArea.reduced(layout::space, 4).withHeight(layout::label),
               juce::Justification::topLeft);
}

float AnalysisView::toX(float t) const
{
    const auto inner = plotBounds().reduced(layout::space, 0);
    return (float) inner.getX() + (t - viewStart) / viewLength * (float) inner.getWidth();
}

void AnalysisView::setView(float start, float length)
{
    const auto v = waveview::clamp({ start, length }, minViewLength);
    viewStart = v.start;
    viewLength = v.length;
    repaint();
}

void AnalysisView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! plotBounds().contains(e.getPosition()))
    {
        Component::mouseWheelMove(e, wheel);
        return;
    }
    // WaveformView と同じ式
    const auto inner = plotBounds().reduced(layout::space, 0);
    const auto view = waveview::applyWheel({ viewStart, viewLength }, (float) (e.x - inner.getX()) / (float) inner.getWidth(), wheel,
                                           e.mods.isShiftDown(), minViewLength);
    setView(view.start, view.length);
}

int AnalysisView::xOf(float t) const
{
    return juce::roundToInt(toX(t));
}

int AnalysisView::sliceAt(juce::Point<int> p) const
{
    const auto inner = plotBounds().reduced(layout::space, 0);
    if (model.isWhole() || ! plotBounds().contains(p) || inner.getWidth() <= 0)
        return -1;
    const float t = juce::jlimit(0.0f, 1.0f, viewStart + (float) (p.x - inner.getX()) / (float) inner.getWidth() * viewLength);
    return model.regionAt(t);
}

void AnalysisView::setHoveredSlice(int index)
{
    if (index == hoveredSlice)
        return;
    hoveredSlice = index;
    repaint(plotBounds());
}

void AnalysisView::mouseMove(const juce::MouseEvent& e)
{
    setHoveredSlice(sliceAt(e.getPosition()));
}

void AnalysisView::mouseExit(const juce::MouseEvent&)
{
    setHoveredSlice(-1);
}

void AnalysisView::mouseDown(const juce::MouseEvent& e)
{
    if (! plotBounds().contains(e.getPosition()))
        return;
    if (e.mods.isMiddleButtonDown())
    {
        scrolling = true;
        scrollStartView = viewStart;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    // 左クリック：その位置のスライスを選ぶ（MAIN の選択と SLICE CHAIN も変わる。分けないときは何もしない）
    if (e.mods.isLeftButtonDown())
        if (const int i = sliceAt(e.getPosition()); i >= 0 && onSliceClicked)
            onSliceClicked(i);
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
        // カーソルの下のスライス（選んでいないもの）：クリックで選べることがわかるよう、うっすら明るくする（SAMPLE と同じ）
        if (hoveredSlice >= 0 && hoveredSlice != sel && hoveredSlice < model.size())
        {
            const auto& h = model.region(hoveredSlice);
            g.setColour(palette::accent.withAlpha(0.06f));
            g.fillRect(juce::Rectangle<float>(toX(h.start), (float) r.getY(), toX(h.end) - toX(h.start), (float) r.getHeight()));
        }
    }

    // 波形：処理前を薄く、処理後を重ねる。素材があれば本物（D-110）、なければ見本（Normalize がオンのときだけ処理後を大きく描く）
    if (waveAfter != nullptr)
        paintRealWave(g, waveArea);
    else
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
        // 本物のピッチ曲線があればそれを使う（無声は NaN）。なければ見本の式（波形の山が小さい所は切る）
        std::vector<float> real;
        if (pitchSource)   // 点 k は左端から k 画素目（from〜to を等しく分ける）
            real = pitchSource(viewStart, viewStart + viewLength, inner.getWidth() + 1, region.start, region.end);
        for (int px = inner.getX(); px <= inner.getRight(); ++px)
        {
            const float t = viewStart + (float) (px - inner.getX()) / (float) inner.getWidth() * viewLength;
            float semitones = 0.0f;
            if (pitchSource)
            {
                const size_t k = (size_t) (px - inner.getX());
                semitones = k < real.size() ? real[k] : std::numeric_limits<float>::quiet_NaN();
                if (std::isnan(semitones))
                {
                    drawing = false;
                    continue;
                }
                semitones = juce::jlimit(-1.3f, 1.3f, semitones);   // 縦の目盛り（±1.2 半音）の外は端に寄せる
            }
            else
            {
                const size_t pi = (size_t) juce::jlimit(0, (int) peaks.size() - 1, (int) (t * (float) peaks.size()));
                if (peaks[pi] < 0.08f)
                {
                    drawing = false;
                    continue;
                }
                semitones = pitchflatten::samplePitch(t);
            }
            const float y = midY - semitones * scale;
            if (drawing)
                original.lineTo((float) px, y);
            else
                original.startNewSubPath((float) px, y);
            drawing = true;
        }
        // 本物の処理前のピッチ（PRE を通しているとき）：細い線。処理後（今の解析）は太い線（D-110）
        if (beforePitch)
        {
            const auto before = beforePitch(viewStart, viewStart + viewLength, inner.getWidth() + 1, region.start, region.end);
            juce::Path thin;
            bool on = false;
            for (int px = inner.getX(); px <= inner.getRight(); ++px)
            {
                const size_t k = (size_t) (px - inner.getX());
                const float s = k < before.size() ? before[k] : std::numeric_limits<float>::quiet_NaN();
                if (std::isnan(s))
                {
                    on = false;
                    continue;
                }
                const float y = midY - juce::jlimit(-1.3f, 1.3f, s) * scale;
                if (on)
                    thin.lineTo((float) px, y);
                else
                    thin.startNewSubPath((float) px, y);
                on = true;
            }
            g.setColour(palette::text.withAlpha(0.45f));
            g.strokePath(thin, juce::PathStrokeType(1.0f));
            skin::strokeGlow(g, original, palette::line, 2.2f);
        }
        else
        {
            g.setColour(palette::text.withAlpha(hasFlatten ? 0.45f : 0.8f));
            g.strokePath(original, juce::PathStrokeType(1.0f));
        }

        // 見本の Pitch Flatten の曲線（作った式）は、本物のピッチがないときだけ
        if (hasFlatten && ! pitchSource)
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
