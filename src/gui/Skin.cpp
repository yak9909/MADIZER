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

juce::Path panelShape(juce::Rectangle<float> area, float corner)
{
    const float c = corner;   // 斜めに落とす角の大きさ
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

void drawListRow(juce::Graphics& g, juce::Rectangle<int> row, bool selected)
{
    const float corner = 6.0f;
    const auto box = row.toFloat();
    const auto shape = panelShape(box, corner);
    const auto surface = selected ? palette::selection : palette::raised;
    g.setGradientFill(juce::ColourGradient(surface.brighter(0.08f), 0.0f, box.getY(), surface.darker(0.08f), 0.0f, box.getBottom(), false));
    g.fillPath(shape);
    if (selected)
    {
        // 左から右へ薄れる銀色の光
        g.setGradientFill(juce::ColourGradient(palette::accent.withAlpha(0.16f), box.getX(), 0.0f, palette::accent.withAlpha(0.0f),
                                               box.getX() + box.getWidth() * 0.6f, 0.0f, false));
        g.fillPath(shape);
    }
    g.setColour(selected ? palette::accent.withAlpha(0.7f) : palette::edge());
    g.strokePath(shape, juce::PathStrokeType(1.0f));
    if (selected)
    {
        juce::Path bar;
        bar.addRectangle(box.getX() + 1.0f, box.getY() + corner + 1.0f, 2.0f, box.getHeight() - corner - 2.0f);
        fillGlow(g, bar, palette::line, 4.0f);
    }
}

void glowOnly(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float radius)
{
    // 外から内へ、太く薄い線から細く濃い線へ重ねる。重ねた所ほど明るくなり、ぼかしに近い見え方になる
    // （2026-12-08：ユーザーの要望「光っている部分にグローを」。計測は bench の画面全体の描画で確かめる）
    const float base = colour.getFloatAlpha();
    const std::pair<float, float> layers[] = { { 2.0f * radius, 0.07f }, { 1.2f * radius, 0.12f }, { 0.5f * radius, 0.20f } };
    for (auto [extra, alpha] : layers)
    {
        g.setColour(colour.withAlpha(base * alpha));
        g.strokePath(path, juce::PathStrokeType(width + extra, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void strokeGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width)
{
    glowOnly(g, path, colour, width, 5.0f);
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void fillGlow(juce::Graphics& g, const juce::Path& shape, juce::Colour colour, float radius)
{
    glowOnly(g, shape, colour, 0.0f, radius);
    g.setColour(colour);
    g.fillPath(shape);
}
} // namespace madizer::gui::skin
