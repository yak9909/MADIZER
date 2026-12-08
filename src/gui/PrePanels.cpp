#include "gui/PrePanels.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"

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
    chain = newChain;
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
} // namespace madizer::gui
