#include "gui/Neumorph.h"
#include "gui/Palette.h"

namespace madizer::gui::neu
{
namespace
{
int scaled(float base, float depth)
{
    return juce::jmax(1, juce::roundToInt(base * depth));
}
} // namespace

float shadowRoom(float depth)
{
    return 3.0f + 6.0f * depth;
}

void drawRaised(juce::Graphics& g, const juce::Path& shape, juce::Colour surface, float depth)
{
    const auto b = shape.getBounds();

    juce::DropShadow(palette::shadow(), scaled(12.0f, depth), { scaled(4.0f, depth), scaled(5.0f, depth) }).drawForPath(g, shape);
    juce::DropShadow(palette::light(), scaled(10.0f, depth), { -scaled(3.0f, depth), -scaled(3.0f, depth) }).drawForPath(g, shape);

    g.setGradientFill(juce::ColourGradient(surface.brighter(0.07f), b.getTopLeft(), surface.darker(0.18f), b.getBottomRight(), false));
    g.fillPath(shape);

    // 縁：左上は明るく、右下は暗く
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.11f), b.getTopLeft(),
                                           juce::Colours::black.withAlpha(0.35f), b.getBottomRight(), false));
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void drawRaised(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour surface, float depth)
{
    juce::Path p;
    p.addRoundedRectangle(area, radius);
    drawRaised(g, p, surface, depth);
}

void drawInset(juce::Graphics& g, const juce::Path& shape, juce::Colour well, float depth)
{
    const auto b = shape.getBounds();
    g.setColour(well);
    g.fillPath(shape);

    // 形の外側をふちどる輪を作り、その影を形の内側にだけ落とす
    juce::Path ring;
    ring.addRectangle(b.expanded(24.0f));
    ring.addPath(shape);
    ring.setUsingNonZeroWinding(false);

    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(shape);
    juce::DropShadow(juce::Colours::black.withAlpha(0.75f), scaled(9.0f, depth), { scaled(3.0f, depth), scaled(3.0f, depth) }).drawForPath(g, ring);
    juce::DropShadow(juce::Colours::white.withAlpha(0.07f), scaled(7.0f, depth), { -scaled(2.0f, depth), -scaled(2.0f, depth) }).drawForPath(g, ring);
}

void drawInset(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour well, float depth)
{
    juce::Path p;
    p.addRoundedRectangle(area, radius);
    drawInset(g, p, well, depth);
}
} // namespace madizer::gui::neu
