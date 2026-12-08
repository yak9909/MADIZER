#include "gui/ProcessStack.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

namespace madizer::gui
{
namespace
{
bool hasBody(const PreStep& step)
{
    return step.enabled && (step.op == PreOp::pitchFlatten || step.op == PreOp::harmonicEq);
}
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
                owner.edited();
            };
            addAndMakeVisible(*eq);
            reset.onClick = [this] {
                gains.resetAll();
                eq->repaint();
                step.params = gains.toVar();
                owner.edited();
            };
            addAndMakeVisible(reset);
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

        auto header = headerBounds();
        header.removeFromLeft(layout::space);
        header.removeFromRight(layout::row + layout::space);   // 電源
        if (reset.isVisible())
            header.removeFromRight(reset.getWidth() + layout::space);
        g.setColour(step.enabled ? (selected ? palette::line : palette::text) : palette::textDim());
        g.setFont(uiFont(11.5f, true).withExtraKerningFactor(0.08f));
        g.drawText(preOpName(step.op).toUpperCase(), header, juce::Justification::centredLeft, true);

        if (step.op != PreOp::pitchFlatten && step.op != PreOp::harmonicEq)
        {
            g.setColour(palette::textDim().withMultipliedAlpha(0.8f));
            g.setFont(uiFont(10.5f));
            g.drawText("no settings yet", header, juce::Justification::centredRight);
        }

        if (center != nullptr)
        {
            // Pitch Flatten の説明：つまみの右（前の EDIT と同じ文）
            auto note = bodyBounds();
            note.removeFromLeft(2 * layout::layerColumn + layout::space);
            g.setColour(palette::textDim());
            g.setFont(uiFont(11.0f));
            g.drawFittedText("CENTER pulls the pitch toward the slice's mean.\n"
                             "DRIFT evens out slow wandering and keeps the vibrato.\n"
                             "The result is drawn in ANALYSIS below.",
                             note, juce::Justification::centredLeft, 3);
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
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (headerBounds().contains(e.getPosition()))
            owner.clickHeader(position);
    }

    // クリックできるのは見出しの行だけなので、ホバーの印もその上にいるときだけ
    void mouseMove(const juce::MouseEvent& e) override { setHeaderHovered(headerBounds().contains(e.getPosition())); }
    void mouseExit(const juce::MouseEvent&) override
    {
        // 見出しの行の電源ボタンに移ったときも mouseExit が来る。まだこの帯の上なら見出しの行かを見直す
        setHeaderHovered(isMouseOver(true) && headerBounds().contains(getMouseXYRelative()));
    }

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
    void storeFlatten()
    {
        if (loading)
            return;
        flatten.center = (float) center->getSlider().getValue() / 100.0f;
        flatten.drift = (float) drift->getSlider().getValue() / 100.0f;
        step.params = flatten.toVar();
        owner.edited();
    }

    IconButton power { "power", IconButton::Icon::power };
    juce::TextButton reset { "RESET" };
    std::unique_ptr<Knob> center, drift;
    std::unique_ptr<HarmonicEqEditor> eq;
    pitchflatten::Params flatten;
    harmoniceq::Gains gains;
    bool loading = true;
};

// ---- 中身（スクロールする部品）：段の見出しと、空のときの文字 ----
void ProcessStack::Content::paint(juce::Graphics& g)
{
    for (auto& [text, area] : owner.headings)
        skin::drawSectionHeading(g, text, area);
    if (owner.strips.empty())
    {
        g.setColour(palette::textDim());
        g.setFont(uiFont(12.0f));
        g.drawText("Add a process with + ADD", getLocalBounds(), juce::Justification::centred);
    }
}

// ---- ProcessStack ----
ProcessStack::ProcessStack() : Panel("pre-process", "PROCESS")
{
    viewport.setViewedComponent(&content, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollBarThickness(layout::space);
    addAndMakeVisible(viewport);
}

ProcessStack::~ProcessStack() = default;

int ProcessStack::stripHeight(const PreStep& step)
{
    int h = layout::pad + layout::row + layout::pad;
    if (hasBody(step))
        h += layout::space + (step.op == PreOp::pitchFlatten ? layout::knobH : layout::eqPlot + layout::label);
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
    // 古い帯は古い PreStep を指しているので、先にすべて消す
    strips.clear();
    for (auto [chain, stage] : { std::pair { source, PreStage::source }, { slice, PreStage::slice } })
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
    for (auto stage : { PreStage::source, PreStage::slice })
    {
        bool first = true;
        for (auto& s : strips)
        {
            if (s->stage != stage)
                continue;
            if (first)
            {
                headings.push_back({ stage == PreStage::source ? juce::String("SOURCE") : sliceLabel, { 0, y, width, layout::label } });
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

void ProcessStack::setSelected(PreStage stage, int index)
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
    if (!viewport.getViewArea().contains(chosen->getBounds()))
        viewport.setViewPosition(0, chosen->getY());
}

void ProcessStack::clickHeader(int strip)
{
    if (strip < 0 || strip >= stripCount())
        return;
    const auto stage = strips[(size_t) strip]->stage;
    const int index = strips[(size_t) strip]->index;
    setSelected(stage, index);
    if (onSelect)
        onSelect(stage, index);
}

void ProcessStack::toggled(PreStage stage, int index, bool enabled)
{
    auto* chain = stage == PreStage::source ? source : slice;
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
    auto* chain = strips[(size_t) strip]->stage == PreStage::source ? source : slice;
    if (chain == nullptr)
        return;
    chain->setEnabled(strips[(size_t) strip]->index, enabled);
    rebuild();
    if (onToggled)
        onToggled();
}

void ProcessStack::edited()
{
    if (onEdited)
        onEdited();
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
    // 事前処理は鳴らすピッチと一緒に周波数がずれる（マスター R-3）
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
