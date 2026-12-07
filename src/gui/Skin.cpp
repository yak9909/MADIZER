#include "gui/Skin.h"
#include "gui/Palette.h"

namespace madizer::gui::skin
{
void drawRaised(juce::Graphics& g, const juce::Path& shape, juce::Colour surface, float)
{
    const auto b = shape.getBounds();
    g.setGradientFill(juce::ColourGradient(surface.brighter(0.06f), 0.0f, b.getY(), surface.darker(0.1f), 0.0f, b.getBottom(), false));
    g.fillPath(shape);
    g.setColour(palette::edge());
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void drawRaised(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour surface, float depth)
{
    juce::Path p;
    p.addRoundedRectangle(area.reduced(0.5f), juce::jmin(radius, 4.0f));
    drawRaised(g, p, surface, depth);
}

void drawInset(juce::Graphics& g, const juce::Path& shape, juce::Colour well, float)
{
    g.setColour(well);
    g.fillPath(shape);
    g.setColour(palette::outline);
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void drawInset(juce::Graphics& g, juce::Rectangle<float> area, float radius, juce::Colour well, float depth)
{
    juce::Path p;
    p.addRoundedRectangle(area.reduced(0.5f), juce::jmin(radius, 3.0f));
    drawInset(g, p, well, depth);
}

juce::Path panelShape(juce::Rectangle<float> area)
{
    const float c = 10.0f;   // 斜めに落とす角の大きさ
    const auto a = area.reduced(0.5f);
    juce::Path p;
    p.startNewSubPath(a.getX() + c, a.getY());
    p.lineTo(a.getRight(), a.getY());
    p.lineTo(a.getRight(), a.getBottom() - c);
    p.lineTo(a.getRight() - c, a.getBottom());
    p.lineTo(a.getX(), a.getBottom());
    p.lineTo(a.getX(), a.getY() + c);
    p.closeSubPath();
    return p;
}

void drawPanel(juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto shape = panelShape(area);
    g.setGradientFill(juce::ColourGradient(palette::panel.brighter(0.05f), 0.0f, area.getY(), palette::panel, 0.0f,
                                           area.getY() + 120.0f, false));
    g.fillPath(shape);
    g.setColour(palette::outline.brighter(0.25f));
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void drawSelectedTab(juce::Graphics& g, juce::Rectangle<float> area)
{
    const float slant = juce::jmin(8.0f, area.getHeight() * 0.35f);
    juce::Path p;
    p.startNewSubPath(area.getX() + slant, area.getY());
    p.lineTo(area.getRight(), area.getY());
    p.lineTo(area.getRight() - slant, area.getBottom());
    p.lineTo(area.getX(), area.getBottom());
    p.closeSubPath();
    g.setGradientFill(juce::ColourGradient(palette::tabSelected.brighter(0.15f), 0.0f, area.getY(), palette::tabSelected.darker(0.15f),
                                           0.0f, area.getBottom(), false));
    g.fillPath(p);
}

void strokeGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width)
{
    g.setColour(colour.withAlpha(0.10f));
    g.strokePath(path, juce::PathStrokeType(width + 6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colour.withAlpha(0.22f));
    g.strokePath(path, juce::PathStrokeType(width + 2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
} // namespace madizer::gui::skin
