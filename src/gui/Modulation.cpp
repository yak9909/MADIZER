#include "gui/Modulation.h"
#include "gui/HostFocus.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

namespace madizer::gui
{
ModulationHub* findModulationHub(juce::Component& c)
{
    if (auto* host = dynamic_cast<ModulationHost*>(&c))
        return &host->getModulationHub();
    if (auto* host = c.findParentComponentOfClass<ModulationHost>())
        return &host->getModulationHub();
    return nullptr;
}

ModSourceHandle::ModSourceHandle(const juce::String& s)
{
    setSource(s);
    setMouseCursor(juce::MouseCursor::DraggingHandCursor);
}

ModSourceHandle::~ModSourceHandle()
{
    if (hub != nullptr)
        hub->removeChangeListener(this);
}

void ModSourceHandle::parentHierarchyChanged()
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

void ModSourceHandle::setSource(const juce::String& newSource)
{
    source = newSource;
    setComponentID("mod-handle-" + source.removeCharacters(" ").toLowerCase());
    setTooltip("Drag " + source + " onto a knob to modulate it");
    repaint();
}

void ModSourceHandle::paint(juce::Graphics& g)
{
    // 十字の矢印（Vital・Serum のドラッグの印と同じ形）
    const auto area = getLocalBounds().toFloat();
    const auto c = area.getCentre();
    const float r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f - 1.0f;
    const bool active = isMouseOver() || (hub != nullptr && hub->dragging == source);
    const bool linked = hub != nullptr && !hub->matrix.linksFrom(source).empty();

    if (active)
    {
        g.setColour(palette::modulation.withAlpha(0.18f));
        g.fillEllipse(area.withSizeKeepingCentre(r * 2.0f + 2.0f, r * 2.0f + 2.0f));
    }

    const auto colour = active || linked ? palette::modulation : palette::textDim();
    g.setColour(colour);
    juce::Path p;
    const float arm = r * 0.78f, head = r * 0.32f;
    for (int i = 0; i < 4; ++i)
    {
        const float ang = juce::MathConstants<float>::halfPi * (float) i;
        const juce::Point<float> dir(std::cos(ang), std::sin(ang));
        const juce::Point<float> side(-dir.y, dir.x);
        const auto tip = c + dir * arm;
        p.startNewSubPath(c);
        p.lineTo(tip);
        p.startNewSubPath(tip - dir * head + side * head);
        p.lineTo(tip);
        p.lineTo(tip - dir * head - side * head);
    }
    if (active || linked)
        skin::strokeGlow(g, p, colour, 1.4f, 2.0f);   // つないでいる取っ手は光らせる（小さな部品なので光も小さく）
    else
        g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void ModSourceHandle::mouseEnter(const juce::MouseEvent&)
{
    if (hub != nullptr)
    {
        hub->focused = source;
        hub->changed();
    }
    repaint();
}

void ModSourceHandle::mouseExit(const juce::MouseEvent&)
{
    if (hub != nullptr && hub->focused == source)
    {
        hub->focused = {};
        hub->changed();
    }
    repaint();
}

void ModSourceHandle::mouseDrag(const juce::MouseEvent& e)
{
    auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this);
    if (container == nullptr || hub == nullptr || container->isDragAndDropActive() || e.getDistanceFromDragStart() < 4)
        return;

    // ドラッグ中に指先に付ける札：ソースの名前
    const auto text = source;
    const auto font = uiFont(11.5f, true);
    const int w = juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, text)) + 20;
    juce::Image image(juce::Image::ARGB, w, 22, true);
    {
        juce::Graphics g(image);
        g.setColour(palette::modulation.withAlpha(0.9f));
        g.fillRoundedRectangle(image.getBounds().toFloat().reduced(1.0f), 10.0f);
        g.setColour(palette::well());
        g.setFont(font);
        g.drawText(text, image.getBounds(), juce::Justification::centred);
    }

    hub->dragging = source;
    hub->changed();
    const juce::Point<int> offset(-w / 2, -30);
    // JUCE のドラッグの写しは Esc を受けるためにキーボードのフォーカスを取る（juce_DragAndDropContainer.cpp）。
    // 取る前の DAW の窓を覚えておき、ドラッグが終わったら返す（D-016。エディタの dragOperationEnded）
    rememberHostFocus(*this);
    container->startDragging(modDragPrefix + source, this, juce::ScaledImage(image), false, &offset);
}
} // namespace madizer::gui
