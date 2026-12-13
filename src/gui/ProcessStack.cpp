#include "gui/ProcessStack.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

namespace madizer::gui
{
namespace
{
// つまみの一覧（FxParams.h）を持つ処理：FX と、Normalize・Fade などの事前処理（D-110）
bool hasKnobs(PreOp op)
{
    return ! fxparams::paramsOf(op).empty();
}

bool hasBody(const PreStep& step)
{
    return step.enabled && (step.op == PreOp::pitchFlatten || step.op == PreOp::harmonicEq || hasKnobs(step.op));
}

constexpr int flattenNoteLines = 3;   // Pitch Flatten の説明の行数（つまみの下）
} // namespace

// ---- 帯（処理 1 つ） ----
class ProcessStack::Strip : public juce::Component
{
public:
    Strip(ProcessStack& o, PreStep& s, PreStage st, int i) : owner(o), step(s), stage(st), index(i)
    {
        power.setClickingTogglesState(true);
        power.setToggleState(step.enabled, juce::dontSendNotification);
        power.onClick = [this] { owner.toggled(stage, index, power.getToggleState()); };
        power.addMouseListener(this, false);   // ホバーの印のため（mouseMove の注）
        reset.addMouseListener(this, false);
        addAndMakeVisible(power);

        if (!step.enabled)
            return;
        if (step.op == PreOp::pitchFlatten)
        {
            // 設定がまだないステップには初期値を書く（前の EDIT と同じ）
            flatten.fromVar(step.params);
            step.params = flatten.toVar();
            center = std::make_unique<Knob>("CENTER", 0.0, 100.0, flatten.center * 100.0, " %");
            drift = std::make_unique<Knob>("DRIFT", 0.0, 100.0, flatten.drift * 100.0, " %");
            for (auto* k : { center.get(), drift.get() })
            {
                k->onChange = [this] { storeFlatten(); };
                // スクロールする欄の中なので、ホイールはつまみではなく欄のスクロールに渡す
                k->getSlider().setScrollWheelEnabled(false);
                addAndMakeVisible(*k);   // 事前処理はモジュレーションできない（マスター R-1）。setModTarget は付けない
            }
        }
        else if (step.op == PreOp::harmonicEq)
        {
            gains.fromVar(step.params);
            step.params = gains.toVar();
            eq = std::make_unique<HarmonicEqEditor>();
            eq->setGains(&gains);
            eq->onEdited = [this] {
                step.params = gains.toVar();
                owner.edited(stage, index);
            };
            addAndMakeVisible(*eq);
            reset.onClick = [this] {
                gains.resetAll();
                eq->repaint();
                step.params = gains.toVar();
                owner.edited(stage, index);
            };
            addAndMakeVisible(reset);
        }
        else if (hasKnobs(step.op))
        {
            // FX のつまみ（D-079）。ボイスFX・マスターFX はモジュレーションでつなげる（マスター R-1）。
            // 事前処理（Normalize・Fade など。D-110）はオフラインなので、つなぐ先を持たない
            for (auto& p : fxparams::paramsOf(step.op))
            {
                auto k = std::make_unique<Knob>(p.name, p.min, p.max, fxparams::valueOf(step.params, p), p.suffix, p.decimals);
                if (p.skewMid > 0.0)
                    k->getSlider().setSkewFactorFromMidPoint(p.skewMid);
                k->getSlider().setDoubleClickReturnValue(true, p.initial);
                k->getSlider().setScrollWheelEnabled(false);
                if (fxparams::isFx(step.op))
                    k->setModTarget(fxparams::modTarget(stage, step.uid, p));
                k->onChange = [this, p, knob = k.get()] {
                    if (loading)
                        return;
                    step.params = fxparams::withValue(step.params, p, knob->getSlider().getValue());
                    owner.edited(stage, index);
                };
                addAndMakeVisible(*k);
                fxKnobs.push_back(std::move(k));
            }
        }
        loading = false;
    }

    juce::Rectangle<int> headerBounds() const
    {
        return getLocalBounds().reduced(layout::pad).removeFromTop(layout::row);
    }

    juce::Rectangle<int> bodyBounds() const
    {
        return getLocalBounds().reduced(layout::pad).withTrimmedTop(layout::row + layout::space);
    }

    void paint(juce::Graphics& g) override
    {
        skin::drawListRow(g, getLocalBounds(), selected, headerHovered);

        // 並べ替えの取っ手（≡）：CHAIN の行と同じ描き方
        const auto grip = gripBounds().toFloat().withSizeKeepingCentre(12.0f, 9.0f);
        g.setColour(selected ? palette::line : palette::textDim());
        for (int k = 0; k < 3; ++k)
            g.fillRect(grip.getX(), grip.getY() + (float) k * 4.0f, grip.getWidth(), 1.0f);

        auto header = headerBounds();
        header.removeFromLeft(gripBounds().getWidth());
        header.removeFromRight(layout::row + layout::space);   // 電源
        if (reset.isVisible())
            header.removeFromRight(reset.getWidth() + layout::space);
        if (owner.linkCountOf)
            header = skin::drawLinkBadge(g, header, owner.linkCountOf(step), palette::textDim());
        g.setColour(step.enabled ? (selected ? palette::line : palette::text) : palette::textDim());
        g.setFont(uiFont(11.5f, true).withExtraKerningFactor(0.08f));
        g.drawText(preOpName(step.op).toUpperCase(), header, juce::Justification::centredLeft, true);

        if (step.op != PreOp::pitchFlatten && step.op != PreOp::harmonicEq && ! hasKnobs(step.op))
        {
            // 設定のない処理（Reverse・DC Remove）と、まだ作っていない処理（D-110 の段階 5）
            g.setColour(palette::textDim().withMultipliedAlpha(0.8f));
            g.setFont(uiFont(10.5f));
            g.drawText(step.op == PreOp::reverse || step.op == PreOp::dcRemove ? "no settings"
                       : step.op == PreOp::harmonicMorph                        ? "coming later (needs a target)"
                                                                                 : "no settings yet",
                       header, juce::Justification::centredRight);
        }

        if (center != nullptr)
        {
            // Pitch Flatten の説明：つまみの下に 3 行（2026-12-09 の配置で PROCESS が細くなり、つまみの右には入らない）
            auto note = bodyBounds().withTrimmedTop(layout::knobH + layout::space).withHeight(flattenNoteLines * layout::label);
            g.setColour(palette::textDim());
            g.setFont(uiFont(11.0f));
            g.drawFittedText("CENTER pulls the pitch toward the slice's median.\n"
                             "DRIFT evens out slow wandering and keeps the vibrato.\n"
                             "The result is drawn in ANALYSIS.",
                             note, juce::Justification::topLeft, flattenNoteLines);
        }
    }

    void resized() override
    {
        auto header = headerBounds();
        power.setBounds(header.removeFromRight(layout::row));
        header.removeFromRight(layout::space);
        if (eq != nullptr)
        {
            reset.setBounds(header.removeFromRight(64));
            eq->setBounds(bodyBounds());
        }
        if (center != nullptr)
        {
            auto knobs = bodyBounds().withHeight(layout::knobH);
            center->setBounds(knobs.removeFromLeft(layout::layerColumn));
            drift->setBounds(knobs.removeFromLeft(layout::layerColumn));
        }
        auto fxRow = bodyBounds().withHeight(layout::knobH);
        for (auto& k : fxKnobs)
            k->setBounds(fxRow.removeFromLeft(layout::layerColumn));
    }

    // 見出しの行の左の取っ手。ここをつかむと並べ替えのドラッグ（同じ段の中だけ）
    juce::Rectangle<int> gripBounds() const
    {
        return getLocalBounds().withTrimmedTop(layout::pad).withHeight(layout::row).withWidth(layout::layerRow);
    }

    bool isHeaderPoint(juce::Point<int> p) const { return headerBounds().contains(p) || gripBounds().contains(p); }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.eventComponent != this || ! isHeaderPoint(e.getPosition()))
            return;   // 電源・RESET のクリック（ホバーのために通知を受け取っている）と中身では選ばない
        const bool popup = e.mods.isPopupMenu();
        const bool onGrip = gripBounds().contains(e.getPosition()) && ! popup;
        // 左クリックではスクロールしない（一部だけ見えている帯が、つかんだ瞬間にカーソルの下から逃げるため）。
        // 見出しの名前の上をクリックして離したときは、mouseUp で見える位置までスクロールする
        owner.clickHeader(position, popup);
        pressedHeader = false;
        if (popup)
        {
            if (owner.onHeaderMenu)
                owner.onHeaderMenu(stage, index);
            return;
        }
        if (onGrip)
            startDrag(e.y);
        else
            pressedHeader = true;   // 名前の上：少し動いたら並べ替え（2026-12-09 の要望）
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (e.eventComponent != this)
            return;
        if (pressedHeader && std::abs(e.getDistanceFromDragStartY()) >= layout::dragStart)
        {
            pressedHeader = false;
            startDrag(e.getMouseDownY());
        }
        if (owner.dragStrip == position)
            owner.dragStripTo(getY() + e.y);
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (e.eventComponent == this && pressedHeader)
        {
            // 動かさずに離した：クリック。選んだ帯を見える位置までスクロールする
            pressedHeader = false;
            owner.setSelected(stage, index, true);
            return;
        }
        if (e.eventComponent != this || owner.dragStrip != position)
            return;
        // 離したら並べ替える。並べ替えると帯を作り直す（この帯も消える）ので、このマウスの処理が終わってから行う
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ProcessStack>(&owner)] {
            if (safe != nullptr)
                safe->endStripDrag();
        });
    }

    // クリックできるのは見出しの行だけなので、ホバーの印もその上にいるときだけ。
    // 見出しの行の電源・RESET のマウスの通知も受け取る（コンストラクタの addMouseListener）。JUCE は、ボタンから外へ
    // 直接出たとき、ボタンにだけ mouseExit を送るので、帯だけでは印が残ってしまう
    void mouseMove(const juce::MouseEvent& e) override { setHeaderHovered(isHeaderPoint(e.getEventRelativeTo(this).getPosition())); }
    void mouseEnter(const juce::MouseEvent& e) override { mouseMove(e); }
    void mouseExit(const juce::MouseEvent&) override { setHeaderHovered(false); }   // ボタンへ移ったときは、すぐあとに mouseEnter が来る

    void setHeaderHovered(bool shouldBeHovered)
    {
        if (shouldBeHovered == headerHovered)
            return;
        headerHovered = shouldBeHovered;
        repaint();
    }

    ProcessStack& owner;
    PreStep& step;
    const PreStage stage;
    const int index;
    int position = 0;   // 欄の中の何番目の帯か
    bool selected = false;
    bool headerHovered = false;

private:
    void startDrag(int grabY)
    {
        owner.beginStripDrag(position, getY() + grabY);   // 帯は中身（content）の子なので、getY() を足すと中身の座標
        beginDragAutoRepeat(50);   // 欄の端でマウスを止めても、自動のスクロールが続くように
    }

    bool pressedHeader = false;   // 見出しの名前の上で押した（layout::dragStart 動いたら並べ替え）

    void storeFlatten()
    {
        if (loading)
            return;
        flatten.center = (float) center->getSlider().getValue() / 100.0f;
        flatten.drift = (float) drift->getSlider().getValue() / 100.0f;
        step.params = flatten.toVar();
        owner.edited(stage, index);
    }

public:
    // 帯を作り直さずに、params を読み直してつまみ・棒を直す（Linked の相手の設定が変わったとき。
    // 回している最中のつまみを消さないため）
    void reload()
    {
        loading = true;
        if (center != nullptr)
        {
            flatten.fromVar(step.params);
            // 値の文字も直すので通知する（loading の間は storeFlatten が何もしない）
            center->getSlider().setValue(flatten.center * 100.0, juce::sendNotificationSync);
            drift->getSlider().setValue(flatten.drift * 100.0, juce::sendNotificationSync);
        }
        if (eq != nullptr)
        {
            gains.fromVar(step.params);
            eq->repaint();
        }
        const auto params = fxparams::paramsOf(step.op);
        for (size_t i = 0; i < fxKnobs.size() && i < params.size(); ++i)
            fxKnobs[i]->getSlider().setValue(fxparams::valueOf(step.params, params[i]), juce::sendNotificationSync);
        loading = false;
        repaint();   // 見出しの Linked の印（組の数）も描き直す
    }

private:

    IconButton power { "power", IconButton::Icon::power };
    juce::TextButton reset { "RESET" };
    std::unique_ptr<Knob> center, drift;
    std::unique_ptr<HarmonicEqEditor> eq;
    std::vector<std::unique_ptr<Knob>> fxKnobs;
    pitchflatten::Params flatten;
    harmoniceq::Gains gains;
    bool loading = true;
};

// ---- 中身（スクロールする部品）：段の見出しと、空のときの文字 ----
void ProcessStack::Content::paint(juce::Graphics& g)
{
    for (auto& [text, area] : owner.headings)
        skin::drawSectionHeading(g, text, area);

    // 並べ替えのドラッグ中：差し込む位置の横線（CHAIN と同じ）
    if (owner.dragStrip >= 0 && owner.dropIndex >= 0)
    {
        const auto list = owner.stageStrips(owner.strips[(size_t) owner.dragStrip]->stage);
        if (! list.empty())
        {
            const int y = owner.dropIndex < (int) list.size()
                              ? owner.strips[(size_t) list[(size_t) owner.dropIndex]]->getY() - layout::space / 2
                              : owner.strips[(size_t) list.back()]->getBottom() + layout::space / 2;
            g.setColour(palette::line);
            g.fillRect(0, y - 1, getWidth(), 2);
        }
    }
    if (owner.strips.empty())
    {
        g.setColour(palette::textDim());
        g.setFont(uiFont(12.0f));
        g.drawText("Add a process with + ADD", getLocalBounds(), juce::Justification::centred);
    }
}

// ---- ProcessStack ----
ProcessStack::ProcessStack(const juce::String& componentId, const juce::String& title) : Panel(componentId, title)
{
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(layout::space);
    addAndMakeVisible(viewport);
}

ProcessStack::~ProcessStack() = default;

void ProcessStack::setStages(PreStage first, const juce::String& label, PreStage second)
{
    firstStage = first;
    firstLabel = label;
    secondStage = second;
}

int ProcessStack::stripHeight(const PreStep& step)
{
    int h = layout::pad + layout::row + layout::pad;
    if (hasBody(step))
        h += layout::space + (step.op == PreOp::pitchFlatten ? layout::knobH + layout::space + flattenNoteLines * layout::label
                              : hasKnobs(step.op)            ? layout::knobH
                                                             : layout::eqPlot + layout::label);
    return h;
}

void ProcessStack::setChains(PreChain* newSource, PreChain* newSlice, const juce::String& newSliceLabel)
{
    source = newSource;
    slice = newSlice;
    sliceLabel = newSliceLabel;
    rebuild();
}

void ProcessStack::rebuild()
{
    // ドラッグの途中で作り直したら、ドラッグはやめる（動かす帯がなくなる）
    cancelStripDrag();
    // 古い帯は古い PreStep を指しているので、先にすべて消す
    strips.clear();
    for (auto [chain, stage] : { std::pair { source, firstStage }, { slice, secondStage } })
        if (chain != nullptr)
            for (int i = 0; i < chain->size(); ++i)
            {
                auto strip = std::make_unique<Strip>(*this, chain->step(i), stage, i);
                strip->position = (int) strips.size();
                content.addAndMakeVisible(*strip);
                disableKeyboardFocus(*strip);   // エディタの一括処理のあとに作るので、ここで外す（D-016）
                strips.push_back(std::move(strip));
            }

    // 選択は、同じ段・番号の帯が残っていれば保つ
    bool found = false;
    for (auto& s : strips)
    {
        s->selected = selectedIndex >= 0 && s->stage == selectedStage && s->index == selectedIndex;
        found = found || s->selected;
    }
    if (!found)
        selectedIndex = -1;
    layoutStrips();
}

void ProcessStack::layoutStrips()
{
    headings.clear();
    const int width = juce::jmax(0, viewport.getWidth() - viewport.getScrollBarThickness() - layout::space);
    int y = 0;
    for (auto stage : { firstStage, secondStage })
    {
        bool first = true;
        for (auto& s : strips)
        {
            if (s->stage != stage)
                continue;
            if (first)
            {
                headings.push_back({ stage == firstStage ? firstLabel : sliceLabel, { 0, y, width, layout::label } });
                y += layout::label + layout::space;
                first = false;
            }
            const int h = stripHeight(s->step);
            s->setBounds(0, y, width, h);
            y += h + layout::space;
        }
    }
    const int contentHeight = strips.empty() ? viewport.getHeight() : y - layout::space;
    content.setSize(strips.empty() ? viewport.getWidth() : width, juce::jmax(0, contentHeight));
    content.repaint();
}

void ProcessStack::setSelected(PreStage stage, int index, bool scrollIntoView)
{
    selectedStage = stage;
    selectedIndex = index;
    juce::Component* chosen = nullptr;
    for (auto& s : strips)
    {
        s->selected = index >= 0 && s->stage == stage && s->index == index;
        if (s->selected)
            chosen = s.get();
        s->repaint();
    }
    if (chosen == nullptr)
    {
        selectedIndex = -1;
        return;
    }
    // 見えていなければ、帯の上端が見える位置までスクロールする
    if (scrollIntoView && !viewport.getViewArea().contains(chosen->getBounds()))
        viewport.setViewPosition(0, chosen->getY());
}

bool ProcessStack::isOnHeader(const juce::MouseEvent& e) const
{
    for (auto& s : strips)
        if (e.eventComponent == s.get() || s->isParentOf(e.eventComponent))
        {
            // 中身のつまみ・棒は見出しの行の外にあるので、位置だけで決まる
            return s->isHeaderPoint(e.getEventRelativeTo(s.get()).getPosition());
        }
    return false;
}

void ProcessStack::clickHeader(int strip, bool scrollIntoView)
{
    if (strip < 0 || strip >= stripCount())
        return;
    const auto stage = strips[(size_t) strip]->stage;
    const int index = strips[(size_t) strip]->index;
    setSelected(stage, index, scrollIntoView);
    if (onSelect)
        onSelect(stage, index);
}

void ProcessStack::toggled(PreStage stage, int index, bool enabled)
{
    auto* chain = stage == firstStage ? source : slice;
    if (chain == nullptr || index < 0 || index >= chain->size())
        return;
    chain->setEnabled(index, enabled);
    // 押された電源ボタンの帯を、そのクリックの中で消さないよう、作り直しは後に回す
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ProcessStack>(this)] {
        if (safe == nullptr)
            return;
        safe->rebuild();
        if (safe->onToggled)
            safe->onToggled();
    });
}

void ProcessStack::toggleStrip(int strip, bool enabled)
{
    if (strip < 0 || strip >= stripCount())
        return;
    auto* chain = strips[(size_t) strip]->stage == firstStage ? source : slice;
    if (chain == nullptr)
        return;
    chain->setEnabled(strips[(size_t) strip]->index, enabled);
    rebuild();
    if (onToggled)
        onToggled();
}

void ProcessStack::edited(PreStage stage, int index)
{
    if (onEdited)
        onEdited(stage, index);
}

void ProcessStack::refreshValues(const PreStep* except)
{
    for (auto& s : strips)
        if (&s->step != except)
            s->reload();
}

std::vector<int> ProcessStack::stageStrips(PreStage stage) const
{
    std::vector<int> list;
    for (int i = 0; i < stripCount(); ++i)
        if (strips[(size_t) i]->stage == stage)
            list.push_back(i);
    return list;
}

void ProcessStack::beginStripDrag(int strip, int contentY)
{
    if (strip < 0 || strip >= stripCount())
        return;
    cancelStripDrag();
    dragStrip = strip;
    auto& s = *strips[(size_t) strip];
    ghost.start(content, s.createComponentSnapshot(s.getLocalBounds(), true), s.getBounds(), contentY);
    s.setAlpha(DragGhost::sourceOpacity);   // 元の帯は薄くして、どこから動かしたかを残す
}

void ProcessStack::dragStripTo(int contentY)
{
    if (dragStrip < 0)
        return;
    // 差し込む位置：同じ段の帯の真ん中の高さで決める。段の外は段の端に寄せる（段をまたいでは動かせない）
    const auto list = stageStrips(strips[(size_t) dragStrip]->stage);
    dropIndex = (int) list.size();
    for (int k = 0; k < (int) list.size(); ++k)
        if (contentY < strips[(size_t) list[(size_t) k]]->getBounds().getCentreY())
        {
            dropIndex = k;
            break;
        }
    ghost.follow(contentY);
    // カーソルが欄の上下の端に近いときは欄をスクロールする
    viewport.autoScroll(viewport.getWidth() / 2, contentY - viewport.getViewPositionY(), layout::row, layout::space);
    content.repaint();
}

void ProcessStack::endStripDrag()
{
    if (dragStrip < 0 || dropIndex < 0)
    {
        cancelStripDrag();
        return;
    }
    const auto stage = strips[(size_t) dragStrip]->stage;
    const int from = strips[(size_t) dragStrip]->index;
    const int to = dropIndex;
    cancelStripDrag();
    if (onMove)
        onMove(stage, from, to);
}

void ProcessStack::cancelStripDrag()
{
    if (dragStrip >= 0 && dragStrip < stripCount())
        strips[(size_t) dragStrip]->setAlpha(1.0f);
    dragStrip = dropIndex = -1;
    ghost.stop();
    content.repaint();
}

PreStage ProcessStack::stripStage(int strip) const
{
    return strips[(size_t) strip]->stage;
}

int ProcessStack::stripStepIndex(int strip) const
{
    return strips[(size_t) strip]->index;
}

bool ProcessStack::isStripSelected(int strip) const
{
    return strip >= 0 && strip < stripCount() && strips[(size_t) strip]->selected;
}

bool ProcessStack::isStripHeaderHovered(int strip) const
{
    return strip >= 0 && strip < stripCount() && strips[(size_t) strip]->headerHovered;
}

juce::Rectangle<int> ProcessStack::stripBounds(int strip) const
{
    return strips[(size_t) strip]->getBounds();
}

juce::Component* ProcessStack::stripComponent(int strip) const
{
    return strips[(size_t) strip].get();
}

void ProcessStack::paint(juce::Graphics& g)
{
    Panel::paint(g);
    // 事前処理は鳴らすピッチと一緒に周波数がずれる（マスター R-3）。FX（ボイスFX・マスターFX）はずれないので出さない
    if (firstStage != PreStage::source)
        return;
    g.setColour(palette::textDim());
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
    g.drawText("MOVES WITH PITCH", getTitleRow(), juce::Justification::centredRight);
}

void ProcessStack::resized()
{
    viewport.setBounds(getContentBounds());
    layoutStrips();
}
} // namespace madizer::gui
