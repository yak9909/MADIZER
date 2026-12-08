#include "gui/Skin.h"
#include "gui/Palette.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Layout.h"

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

void drawSectionHeading(juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area)
{
    const auto font = uiFont(10.5f).withExtraKerningFactor(0.14f);
    g.setFont(font);
    const float textWidth = juce::GlyphArrangement::getStringWidth(font, text);
    g.setColour(palette::textDim());
    g.drawText(text, area, juce::Justification::centredLeft);
    const float x = (float) area.getX() + textWidth + (float) layout::space;
    if (x < (float) area.getRight())
    {
        g.setColour(palette::outline.brighter(0.3f));
        g.drawHorizontalLine(area.getCentreY(), x, (float) area.getRight());
    }
}

juce::Colour hoverLift(juce::Colour surface)
{
    // クリックできるものにカーソルを合わせたときの明るさ（2026-12-09 の要望「押せることがわかるように」）。量はここだけで決める
    return surface.brighter(0.1f);
}

void drawListRow(juce::Graphics& g, juce::Rectangle<int> row, bool selected, bool hovered)
{
    const float corner = 6.0f;
    const auto box = row.toFloat();
    const auto shape = panelShape(box, corner);
    const auto surface = selected ? palette::selection : (hovered ? hoverLift(palette::raised) : palette::raised);
    g.setGradientFill(juce::ColourGradient(surface.brighter(0.08f), 0.0f, box.getY(), surface.darker(0.08f), 0.0f, box.getBottom(), false));
    g.fillPath(shape);
    if (selected)
    {
        // 左から右へ薄れる銀色の光
        g.setGradientFill(juce::ColourGradient(palette::accent.withAlpha(0.16f), box.getX(), 0.0f, palette::accent.withAlpha(0.0f),
                                               box.getX() + box.getWidth() * 0.6f, 0.0f, false));
        g.fillPath(shape);
        // 選んだ印は縁全体を光らせる。左端の帯は斜めの角で途切れて見えたのでやめた（2026-12-09 にユーザーが選んだ）
        strokeGlow(g, shape, palette::line.withAlpha(0.85f), 1.0f, 4.0f);
        return;
    }
    g.setColour(hovered ? palette::edge().brighter(0.3f) : palette::edge());
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

juce::Rectangle<int> drawLinkBadge(juce::Graphics& g, juce::Rectangle<int> area, int count, juce::Colour colour)
{
    if (count < 2)
        return area;
    const auto font = uiFont(10.5f);
    const auto text = juce::String(count);
    const int textWidth = (int) std::ceil(juce::GlyphArrangement::getStringWidth(font, text));
    auto badge = area.removeFromRight(12 + 3 + textWidth);
    area.removeFromRight(layout::space / 2);

    // 鎖：斜めに傾けた 2 つの輪を半分ずつ重ねる
    const auto icon = badge.removeFromLeft(12).toFloat().withSizeKeepingCentre(12.0f, 12.0f);
    juce::Path chain;
    chain.addRoundedRectangle(-5.5f, -2.0f, 7.0f, 4.0f, 2.0f);
    chain.addRoundedRectangle(-1.5f, -2.0f, 7.0f, 4.0f, 2.0f);
    chain.applyTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::pi / 4.0f)
                             .translated(icon.getCentreX(), icon.getCentreY()));
    g.setColour(colour);
    g.strokePath(chain, juce::PathStrokeType(1.2f));

    badge.removeFromLeft(3);
    g.setFont(font);
    g.drawText(text, badge, juce::Justification::centredLeft, false);
    return area;
}

void glowOnly(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float radius)
{
    // 外から内へ、太く薄い線から細く濃い線へ重ねる。重ねた所ほど明るくなり、ぼかしに近い見え方になる
    // （2026-12-08：ユーザーの要望「光っている部分にグローを」。計測は bench の画面全体の描画で確かめる）
    // 2026-12-08 の 2 回目の指摘「範囲が狭すぎる。もっと広く、主張は弱めてうっすら」で、広げて薄くし、4 段にして境目をなだらかにした
    // 2026-12-09 の要望「もっと広く、もっと薄く」：広がりを 1.5 倍（1.8 → 2.7）、中心の濃さの合計を 0.6 倍にした。
    // 太い線ほど塗る面積が増えて重くなる（4 段のままでは画面全体の描画が約 15 ms 増えた）ので、3 段に減らした
    const float base = colour.getFloatAlpha();
    const float r = radius * 2.7f;
    const std::pair<float, float> layers[] = { { 2.0f * r, 0.016f }, { 1.0f * r, 0.026f }, { 0.4f * r, 0.046f } };
    for (auto [extra, alpha] : layers)
    {
        g.setColour(colour.withAlpha(base * alpha));
        g.strokePath(path, juce::PathStrokeType(width + extra, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void strokeGlow(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float width, float radius)
{
    glowOnly(g, path, colour, width, radius);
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
