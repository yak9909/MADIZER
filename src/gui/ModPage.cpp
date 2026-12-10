#include "gui/ModPage.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

namespace madizer::gui
{
namespace
{
// MOD ページの取っ手は MAIN・下段の取っ手と別の ID にする（ID で探すとき、隠れたページの取っ手を拾わないため）
void renameHandle(ModSourceHandle& handle, const juce::String& prefix)
{
    handle.setComponentID(prefix + handle.getSource().removeCharacters(" ").toLowerCase());
}
} // namespace

// ---- SourceChip ----
SourceChip::SourceChip(const juce::String& s) : source(s), handle(s)
{
    setComponentID("mod-chip-" + source.removeCharacters(" ").toLowerCase());
    renameHandle(handle, "mod-chip-handle-");
    addAndMakeVisible(handle);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

SourceChip::~SourceChip()
{
    if (hub != nullptr)
        hub->removeChangeListener(this);
}

void SourceChip::parentHierarchyChanged()
{
    auto* found = findModulationHub(*this);
    if (found == hub)
        return;
    if (hub != nullptr)
        hub->removeChangeListener(this);
    hub = found;
    if (hub != nullptr)
        hub->addChangeListener(this);
}

void SourceChip::setSelected(bool shouldBeSelected)
{
    if (selected != shouldBeSelected)
    {
        selected = shouldBeSelected;
        repaint();
    }
}

void SourceChip::resized()
{
    handle.setBounds(getLocalBounds().removeFromRight(layout::row).reduced(3));
}

void SourceChip::paint(juce::Graphics& g)
{
    skin::drawListRow(g, getLocalBounds(), selected, isMouseOver(true));
    auto area = getLocalBounds().withTrimmedLeft(layout::space).withTrimmedRight(layout::row);
    const int links = hub != nullptr ? (int) hub->matrix.linksFrom(source).size() : 0;
    if (links > 0)
    {
        // つないでいる数（取っ手の左。輪と同じ青）
        g.setColour(palette::modulation);
        g.setFont(uiFont(10.0f, true));
        g.drawText(juce::String(links), area.removeFromRight(16), juce::Justification::centred);
    }
    g.setColour(selected ? palette::line : palette::text);
    g.setFont(uiFont(10.5f, selected).withExtraKerningFactor(0.04f));
    g.drawFittedText(source, area, juce::Justification::centredLeft, 1, 0.8f);
}

void SourceChip::mouseEnter(const juce::MouseEvent&)
{
    if (hub != nullptr)
    {
        hub->focused = source;   // つないだ先のつまみの輪を明るくする（取っ手と同じ）
        hub->changed();
    }
    repaint();
}

void SourceChip::mouseExit(const juce::MouseEvent&)
{
    if (hub != nullptr && hub->focused == source && !isMouseOver(true))
    {
        hub->focused = {};
        hub->changed();
    }
    repaint();
}

void SourceChip::mouseDown(const juce::MouseEvent& e)
{
    if (e.mods.isLeftButtonDown() && onSelect)
        onSelect();
}

void SourceChip::mouseDrag(const juce::MouseEvent& e)
{
    // 札のどこをつかんでも、取っ手と同じようにドラッグしてつなげる
    handle.mouseDrag(e.getEventRelativeTo(&handle));
}

// ---- SourceList ----
SourceList::SourceList() : Panel("mod-sources", "SOURCES")
{
    for (auto& group : modcatalog::sourceGroups())
        for (auto& s : group.items)
        {
            auto chip = std::make_unique<SourceChip>(s);
            chip->onSelect = [this, s] { select(s); };
            addAndMakeVisible(*chip);
            chips.push_back(std::move(chip));
        }
}

SourceChip* SourceList::chipFor(const juce::String& source)
{
    for (auto& c : chips)
        if (c->getSource() == source)
            return c.get();
    return nullptr;
}

void SourceList::select(const juce::String& source)
{
    selected = selected == source ? juce::String() : source;   // もう一度押すと選択を外す
    for (auto& c : chips)
        c->setSelected(c->getSource() == selected);
    if (onSelectionChanged)
        onSelectionChanged(selected);
}

void SourceList::resized()
{
    using namespace layout;
    headings.clear();
    auto area = getContentBounds();
    const int chipW = (area.getWidth() - space) / 2;
    size_t next = 0;
    for (auto& group : modcatalog::sourceGroups())
    {
        headings.push_back({ group.name, area.removeFromTop(label) });
        area.removeFromTop(space);
        for (int i = 0; i < group.items.size(); i += 2)
        {
            auto line = area.removeFromTop(row);
            chips[next++]->setBounds(line.removeFromLeft(chipW));
            if (i + 1 < group.items.size())
                chips[next++]->setBounds(line.removeFromRight(chipW));
            area.removeFromTop(space);
        }
        area.removeFromTop(space);
    }
}

void SourceList::paint(juce::Graphics& g)
{
    Panel::paint(g);
    for (auto& [text, area] : headings)
        skin::drawSectionHeading(g, text, area);
}

// ---- AmountBar ----
AmountBar::AmountBar()
{
    setTooltip("Drag left or right to set the amount. Shift: fine. Double-click: 0");
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
}

void AmountBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced(0.0f, 4.0f);
    skin::drawInset(g, area, 3.0f, palette::well());
    const auto inner = area.reduced(2.0f);
    const float centre = inner.getCentreX();
    const float x = centre + (float) value * inner.getWidth() * 0.5f;

    // 真ん中（0）の線と、0 から値までの帯（つまみの輪と同じ青）
    g.setColour(palette::outline.brighter(0.4f));
    g.drawVerticalLine(juce::roundToInt(centre), inner.getY(), inner.getBottom());
    const auto fill = juce::Rectangle<float>::leftTopRightBottom(juce::jmin(centre, x), inner.getY() + 3.0f, juce::jmax(centre, x),
                                                                 inner.getBottom() - 3.0f);
    // 帯は薄く塗り、値の端に線を引く（上に重ねる数字を読めるように）
    g.setColour(palette::modulation.withAlpha(0.28f));
    g.fillRect(fill);
    g.setColour(palette::modulation);
    g.fillRect(juce::Rectangle<float>(x - 1.0f, inner.getY() + 1.0f, 2.0f, inner.getHeight() - 2.0f));

    const auto text = (value > 0.0 ? "+" : "") + juce::String(juce::roundToInt(value * 100.0)) + " %";
    g.setColour(palette::line);
    g.setFont(uiFont(10.5f, true));
    g.drawText(text, getLocalBounds(), juce::Justification::centred);
}

void AmountBar::mouseDown(const juce::MouseEvent&)
{
    dragStart = value;
}

void AmountBar::mouseDrag(const juce::MouseEvent& e)
{
    // 棒の幅いっぱいで -100 → +100 %。Shift で 1/5
    const double scale = 2.0 / juce::jmax(1, getWidth()) * (e.mods.isShiftDown() ? 0.2 : 1.0);
    setValue(dragStart + e.getDistanceFromDragStartX() * scale);
    if (onChange)
        onChange(value);
}

void AmountBar::mouseDoubleClick(const juce::MouseEvent&)
{
    setValue(0.0);
    if (onChange)
        onChange(value);
}

// ---- MatrixRow ----
MatrixRow::MatrixRow()
{
    // ソース：グループの見出しつき。番号 - 1 が allSources の並び
    int id = 1;
    for (auto& group : modcatalog::sourceGroups())
    {
        source.addSectionHeading(group.name);
        for (auto& s : group.items)
            source.addItem(s, id++);
    }
    id = 1;
    for (auto& group : modcatalog::targetGroups())
    {
        target.addSectionHeading(group.name);
        for (auto& t : group.items)
        {
            target.addItem(group.name == "GLOBAL" ? t.label : group.name + " " + t.label, id++);
            targetIds.add(t.id);
        }
    }
    source.setTooltip("Source");
    target.setTooltip("Destination");
    mode.fontHeight = 10.5f;

    power.setClickingTogglesState(true);
    power.setTooltip("On / bypass");
    remove.setTooltip("Remove this connection");

    source.onChange = [this] {
        if (onRelink)
            onRelink(source.getText(), currentTarget);   // 先は変えない（一覧にない FX のつまみでも）
    };
    target.onChange = [this] {
        if (onRelink)
            onRelink(source.getText(), targetIds[target.getSelectedId() - 1]);
    };
    amount.onChange = [this](double v) {
        if (onAmount)
            onAmount(v);
    };
    mode.onChange = [this](int i) {
        if (onBipolar)
            onBipolar(i == 1);
    };
    power.onClick = [this] {
        if (onBypass)
            onBypass(!power.getToggleState());
    };
    remove.onClick = [this] {
        if (onRemove)
            onRemove();
    };
    for (juce::Component* c : { (juce::Component*) &source, (juce::Component*) &target, (juce::Component*) &amount,
                                (juce::Component*) &mode, (juce::Component*) &power, (juce::Component*) &remove })
        addAndMakeVisible(c);
}

void MatrixRow::show(int newIndex, const ModLink& link, bool shouldHighlight)
{
    index = newIndex;
    highlighted = shouldHighlight;
    const int s = modcatalog::allSources().indexOf(link.source);
    source.setSelectedId(s + 1, juce::dontSendNotification);
    currentTarget = link.target;
    const int t = targetIds.indexOf(link.target);
    target.setSelectedId(t + 1, juce::dontSendNotification);
    if (t < 0)
        target.setText(modcatalog::targetName(link.target), juce::dontSendNotification);   // FX のつまみ（一覧にない先）
    // 自分を動かす組（LFO 2 → LFO 2 RATE など）はつなげないので灰色
    for (int i = 0; i < targetIds.size(); ++i)
        target.setItemEnabled(i + 1, ModMatrix::canConnect(link.source, targetIds[i]));
    amount.setValue(link.amount);
    mode.setSelected(link.bipolar ? 1 : 0);
    power.setToggleState(!link.bypass, juce::dontSendNotification);
    const float alpha = link.bypass ? 0.45f : 1.0f;   // バイパス中は薄く
    for (juce::Component* c : { (juce::Component*) &source, (juce::Component*) &target, (juce::Component*) &amount,
                                (juce::Component*) &mode })
        c->setAlpha(alpha);
    repaint();
}

void MatrixRow::resized()
{
    using namespace layout;
    auto area = getLocalBounds().reduced(0, (layerRow - row) / 2);
    area.removeFromLeft(layerRow);   // 番号
    source.setBounds(area.removeFromLeft(matrixSource));
    area.removeFromLeft(space + space);   // → の印
    target.setBounds(area.removeFromLeft(matrixTarget));
    area.removeFromRight(space);
    remove.setBounds(area.removeFromRight(row));
    area.removeFromRight(space);
    power.setBounds(area.removeFromRight(row));
    area.removeFromRight(space);
    mode.setBounds(area.removeFromRight(matrixMode));
    area.removeFromRight(space);
    area.removeFromLeft(space);
    amount.setBounds(area);
}

void MatrixRow::paint(juce::Graphics& g)
{
    skin::drawListRow(g, getLocalBounds(), highlighted, isMouseOver(true));
    g.setColour(highlighted ? palette::line : palette::textDim());
    g.setFont(uiFont(12.0f, true));
    g.drawText(juce::String(index + 1), getLocalBounds().removeFromLeft(layout::layerRow), juce::Justification::centred);

    // ソースとつなぐ先の間の矢印
    const float x = (float) source.getRight() + (float) layout::space;
    const float y = (float) getHeight() * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath(x - 3.0f, y - 4.0f);
    arrow.lineTo(x + 2.0f, y);
    arrow.lineTo(x - 3.0f, y + 4.0f);
    g.setColour(palette::textDim());
    g.strokePath(arrow, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// ---- MatrixPanel ----
MatrixPanel::MatrixPanel() : Panel("mod-matrix", "MATRIX")
{
    addButton.setComponentID("mod-matrix-add");
    addButton.setTooltip("Add a connection from the selected source");
    addButton.onClick = [this] { showTargetMenu(pendingSource()); };
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(layout::space);
    addAndMakeVisible(addButton);
    addAndMakeVisible(viewport);
}

MatrixPanel::~MatrixPanel()
{
    if (hub != nullptr)
        hub->removeChangeListener(this);
}

void MatrixPanel::parentHierarchyChanged()
{
    auto* found = findModulationHub(*this);
    if (found == hub)
        return;
    if (hub != nullptr)
        hub->removeChangeListener(this);
    hub = found;
    if (hub != nullptr)
        hub->addChangeListener(this);
    sync();
}

juce::String MatrixPanel::pendingSource() const
{
    const auto s = selectedSource ? selectedSource() : juce::String();
    return s.isNotEmpty() ? s : juce::String("MACRO 1");
}

void MatrixPanel::setHighlightSource(const juce::String& source)
{
    highlight = source;
    sync();
}

void MatrixPanel::sync()
{
    const int count = hub != nullptr ? hub->matrix.size() : 0;
    const bool rebuild = count != numRows();
    while (numRows() > count)
        rows.pop_back();
    while (numRows() < count)
    {
        auto r = std::make_unique<MatrixRow>();
        const int i = numRows();
        r->setComponentID("mod-row-" + juce::String(i));
        r->onRelink = [this, i](const juce::String& s, const juce::String& t) {
            if (hub != nullptr)
                hub->matrix.relink(i, s, t);   // つなげない組・ほかの行と同じ組なら変えない（行は元に戻る）
            edited();
        };
        r->onAmount = [this, i](double v) {
            if (auto* l = hub != nullptr ? hub->matrix.at(i) : nullptr)
                l->amount = v;
            edited();
        };
        r->onBipolar = [this, i](bool b) {
            if (auto* l = hub != nullptr ? hub->matrix.at(i) : nullptr)
                l->bipolar = b;
            edited();
        };
        r->onBypass = [this, i](bool b) {
            if (auto* l = hub != nullptr ? hub->matrix.at(i) : nullptr)
                l->bypass = b;
            edited();
        };
        r->onRemove = [this, i] {
            if (hub != nullptr)
                hub->matrix.removeAt(i);
            // 押したボタンの行を消すので、作り直しはあとで（ChangeListener の非同期の通知）
            if (hub != nullptr)
                hub->changed();
        };
        content.addAndMakeVisible(*r);
        disableKeyboardFocus(*r);   // あとから作った ComboBox にもキー入力を奪わせない（D-016）
        rows.push_back(std::move(r));
    }
    for (int i = 0; i < count; ++i)
    {
        const auto& link = *hub->matrix.at(i);
        rows[(size_t) i]->show(i, link, highlight.isNotEmpty() && link.source == highlight);
    }
    if (rebuild)
        resized();
    repaint();
}

void MatrixPanel::edited()
{
    if (hub != nullptr)
        hub->changed();   // つまみの輪、取っ手、SOURCES の数を描き直す（この欄も sync で写し直す）
    sync();
}

juce::PopupMenu MatrixPanel::targetMenu(const juce::String& source) const
{
    juce::PopupMenu menu;
    menu.addSectionHeader(source + "  >");
    int id = 1;
    for (auto& group : modcatalog::targetGroups())
    {
        juce::PopupMenu sub;
        for (auto& t : group.items)
        {
            const bool used = hub != nullptr && hub->matrix.find(source, t.id) != nullptr;
            sub.addItem(id++, t.label, ModMatrix::canConnect(source, t.id) && !used, used);
        }
        menu.addSubMenu(group.name, sub);
    }
    return menu;
}

bool MatrixPanel::connectFromMenu(const juce::String& source, int menuResult)
{
    if (hub == nullptr || menuResult <= 0)
        return false;
    int id = 1;
    for (auto& group : modcatalog::targetGroups())
        for (auto& t : group.items)
            if (id++ == menuResult)
            {
                const bool added = hub->matrix.connect(source, t.id);
                edited();
                return added;
            }
    return false;
}

void MatrixPanel::showTargetMenu(const juce::String& source)
{
    juce::Component::SafePointer<MatrixPanel> safe(this);
    targetMenu(source).showMenuAsync(menuAtMouse(*this), [safe, source](int result) {
        if (safe != nullptr)
            safe->connectFromMenu(source, result);
    });
}

bool MatrixPanel::isInterestedInDragSource(const SourceDetails& details)
{
    return details.description.toString().startsWith(modDragPrefix);
}

void MatrixPanel::itemDragEnter(const SourceDetails&)
{
    dropHover = true;
    repaint();
}

void MatrixPanel::itemDragExit(const SourceDetails&)
{
    dropHover = false;
    repaint();
}

void MatrixPanel::itemDropped(const SourceDetails& details)
{
    // つまみの見えないページなので、落としたらつなぐ先をメニューで選ぶ
    dropHover = false;
    repaint();
    showTargetMenu(details.description.toString().fromFirstOccurrenceOf(modDragPrefix, false, false));
}

void MatrixPanel::resized()
{
    using namespace layout;
    addButton.setBounds(getTitleRow().removeFromRight(2 * knobW + space));
    auto area = getContentBounds();
    area.removeFromTop(label + space);   // 列の名前
    viewport.setBounds(area);
    const int needed = numRows() * (layerRow + space) - space;
    const int width = area.getWidth() - (needed > area.getHeight() ? space + space : 0);   // 入りきらなければスクロールバーの幅を空ける
    content.setSize(width, juce::jmax(0, needed));
    for (int i = 0; i < numRows(); ++i)
        rows[(size_t) i]->setBounds(0, i * (layerRow + space), width, layerRow);
}

void MatrixPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    using namespace layout;
    auto captions = getContentBounds().removeFromTop(label);
    g.setFont(uiFont(10.5f).withExtraKerningFactor(0.14f));
    g.setColour(palette::textDim());
    captions.removeFromLeft(layerRow);
    g.drawText("SOURCE", captions.removeFromLeft(matrixSource), juce::Justification::centredLeft);
    captions.removeFromLeft(space + space);
    g.drawText("DESTINATION", captions.removeFromLeft(matrixTarget), juce::Justification::centredLeft);
    captions.removeFromRight(space + row + space + row + space);
    g.drawText("MODE", captions.removeFromRight(matrixMode), juce::Justification::centred);
    captions.removeFromRight(space);
    captions.removeFromLeft(space);
    g.drawText("AMOUNT", captions, juce::Justification::centred);

    if (numRows() == 0)
    {
        g.setFont(uiFont(11.5f));
        g.drawText("Drag a source onto a knob or here, or press + ADD", viewport.getBounds(), juce::Justification::centred);
    }
}

void MatrixPanel::paintOverChildren(juce::Graphics& g)
{
    // ソースをドラッグしている間、落とせる欄であることを青い縁で出す（つまみの光と同じ色）
    const bool dragging = hub != nullptr && hub->dragging.isNotEmpty();
    if (!dragging && !dropHover)
        return;
    const auto shape = skin::panelShape(getLocalBounds().toFloat().reduced(1.0f));
    skin::strokeGlow(g, shape, palette::modulation.withAlpha(dropHover ? 0.9f : 0.4f), 1.2f, 4.0f);
}

// ---- ModLfoPanel ----
ModLfoPanel::ModLfoPanel(LfoPanel& panel) : Panel("mod-lfo", "LFO"), lfoPanel(panel), editor(panel.shapeOf(0))
{
    editor.setComponentID("mod-lfo-graph");
    preset.addItemList(LfoShape::presetNames(), 1);
    preset.setTextWhenNothingSelected("Custom");
    preset.setTooltip("Load a basic shape");
    preset.onChange = [this] {
        if (preset.getSelectedItemIndex() >= 0)
        {
            lfoPanel.loadPreset(current, preset.getSelectedItemIndex());
            refresh();
        }
    };
    editor.onEdited = [this] {
        lfoPanel.shapeEdited(current);
        preset.setSelectedItemIndex(lfoPanel.presetOf(current), juce::dontSendNotification);
    };
    lfoIndex.onChange = [this](int i) { selectLfo(i); };
    for (juce::Component* c : { (juce::Component*) &lfoIndex, (juce::Component*) &handle, (juce::Component*) &preset,
                                (juce::Component*) &editor })
        addAndMakeVisible(c);
    selectLfo(0);
}

void ModLfoPanel::selectLfo(int index)
{
    current = juce::jlimit(0, LfoPanel::count - 1, index);
    lfoIndex.setSelected(current);
    handle.setSource("LFO " + juce::String(current + 1));
    renameHandle(handle, "mod-page-handle-");
    refresh();
}

void ModLfoPanel::refresh()
{
    editor.setShape(lfoPanel.shapeOf(current));
    const auto grid = lfoPanel.gridOf(current);
    editor.gridX = grid.x;
    editor.gridY = grid.y;
    preset.setSelectedItemIndex(lfoPanel.presetOf(current), juce::dontSendNotification);
    repaint();
}

void ModLfoPanel::resized()
{
    using namespace layout;
    auto titleRow = getTitleRow();
    lfoIndex.setBounds(titleRow.withTrimmedLeft(getTitleTextWidth()).withWidth(6 * 24));
    handle.setBounds(lfoIndex.getRight() + space, titleRow.getY(), row, row);
    preset.setBounds(titleRow.removeFromRight(112));
    editor.setBounds(getContentBounds());
}

void ModLfoPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    // 格子の数と、ほかの設定の置き場所（RATE などは MAIN の LFO の欄）
    const auto grid = lfoPanel.gridOf(current);
    auto info = getTitleRow().withTrimmedLeft(handle.getRight() - getTitleRow().getX() + layout::space)
                    .withTrimmedRight(preset.getWidth() + layout::space);
    g.setFont(uiFont(10.5f).withExtraKerningFactor(0.1f));
    g.setColour(palette::textDim());
    g.drawText("GRID " + juce::String(grid.x) + " x " + juce::String(grid.y) + "   RATE AND MODE ON MAIN", info,
               juce::Justification::centredRight);
}

// ---- ModPage ----
ModPage::ModPage(LfoPanel& lfoPanel) : lfo(lfoPanel)
{
    setComponentID("page-mod");
    for (juce::Component* c : { (juce::Component*) &sources, (juce::Component*) &matrix, (juce::Component*) &lfo })
        addAndMakeVisible(c);
    matrix.selectedSource = [this] { return sources.getSelected(); };
    sources.onSelectionChanged = [this](const juce::String& s) { matrix.setHighlightSource(s); };
    lfoPanel.onStateLoaded = [this] { lfo.refresh(); };
}

void ModPage::paint(juce::Graphics& g)
{
    paintPanelSurfaces(g, *this);
}

void ModPage::resized()
{
    using namespace layout;
    // 左の列の上から下までが SOURCES。右の上に MATRIX、右の下に LFO（高さは MAIN の下段と同じ）
    auto area = getLocalBounds().reduced(margin);
    sources.setBounds(area.removeFromLeft(leftColumn));
    area.removeFromLeft(gap);
    lfo.setBounds(area.removeFromBottom(lowerRow));
    area.removeFromBottom(gap);
    matrix.setBounds(area);
}

void ModPage::visibilityChanged()
{
    if (isVisible())
        refresh();
}

void ModPage::refresh()
{
    matrix.sync();
    lfo.refresh();
}
} // namespace madizer::gui
