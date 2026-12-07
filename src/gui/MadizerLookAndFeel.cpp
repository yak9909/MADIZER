#include "gui/MadizerLookAndFeel.h"
#include "gui/Neumorph.h"
#include "gui/Palette.h"

namespace madizer::gui
{
juce::Font uiFont(float height, bool bold)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

MadizerLookAndFeel::MadizerLookAndFeel()
{
    using namespace palette;
    setColourScheme({ window(), panel, raised, outline, text, accent, juce::Colours::white, selection, text });

    setColour(juce::ResizableWindow::backgroundColourId, window());
    setColour(juce::TextButton::buttonColourId, raised);
    setColour(juce::TextButton::buttonOnColourId, well());
    setColour(juce::TextButton::textColourOffId, text);
    setColour(juce::TextButton::textColourOnId, accent.brighter(0.35f));
    setColour(juce::ComboBox::backgroundColourId, raised);
    setColour(juce::ComboBox::outlineColourId, outline);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, accent.brighter(0.2f));
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, selection);
    setColour(juce::PopupMenu::textColourId, text);
    setColour(juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour(juce::Label::textColourId, text);
    setColour(juce::Slider::rotarySliderFillColourId, accent);
    setColour(juce::Slider::rotarySliderOutlineColourId, outline);
    setColour(juce::Slider::thumbColourId, text);
    setColour(juce::Slider::trackColourId, accent);
    setColour(juce::Slider::backgroundColourId, well());
    setColour(juce::TextEditor::backgroundColourId, well());
    setColour(juce::TextEditor::textColourId, text);
    setColour(juce::TextEditor::highlightColourId, selection);
    setColour(juce::TextEditor::outlineColourId, outline);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::CaretComponent::caretColourId, accent);
}

void MadizerLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
    const auto size = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto area = bounds.withSizeKeepingCentre(size, size);
    const auto centre = area.getCentre();
    const auto thickness = juce::jmax(4.0f, size * 0.13f);
    const auto arcRadius = size * 0.5f - thickness * 0.5f - 1.0f;
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);

    // へこんだ溝
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    juce::Path groove;
    juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath(groove, track);
    neu::drawInset(g, groove, palette::well(), 0.35f);

    // 値の弧（両側のつまみは中央から）。下に薄い光を重ねる
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto fromAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - fromAngle) > 0.001f && slider.isEnabled())
    {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            juce::jmin(fromAngle, angle), juce::jmax(fromAngle, angle), true);
        g.setColour(palette::accent.withAlpha(0.22f));
        g.strokePath(value, juce::PathStrokeType(thickness + 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour(palette::accent);
        g.strokePath(value, juce::PathStrokeType(thickness - 2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 浮いた本体
    const auto bodyRadius = arcRadius - thickness * 0.5f - 3.0f;
    juce::Path body;
    body.addEllipse(centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f);
    neu::drawRaised(g, body, palette::knobBody(), 0.3f);

    // 指し示す点
    const auto tip = centre.getPointOnCircumference(bodyRadius * 0.62f, angle);
    g.setColour(palette::text);
    g.fillEllipse(tip.x - 2.0f, tip.y - 2.0f, 4.0f, 4.0f);
}

void MadizerLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float, float, juce::Slider::SliderStyle style, juce::Slider&)
{
    // ピッチ・モジュレーションのホイール用（縦）
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    neu::drawInset(g, area, 6.0f, palette::well(), 0.5f);

    if (style == juce::Slider::LinearVertical)
    {
        const auto thumb = juce::Rectangle<float>(area.getX() + 3.0f, sliderPos - 6.0f, area.getWidth() - 6.0f, 12.0f);
        neu::drawRaised(g, thumb, 3.0f, palette::raised, 0.25f);
        g.setColour(palette::accent);
        g.drawLine(thumb.getX() + 4.0f, thumb.getCentreY(), thumb.getRight() - 4.0f, thumb.getCentreY(), 1.5f);
    }
}

void MadizerLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool highlighted, bool down)
{
    const auto area = button.getLocalBounds().toFloat().reduced(2.0f);
    if (down || button.getToggleState())
    {
        neu::drawInset(g, area, 8.0f, palette::well(), 0.5f);
        return;
    }
    neu::drawRaised(g, area, 8.0f, highlighted ? palette::raised.brighter(0.08f) : palette::raised, 0.3f);
}

juce::Font MadizerLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return uiFont(juce::jmin(13.0f, (float) buttonHeight * 0.45f), true).withExtraKerningFactor(0.04f);
}

void MadizerLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int,
                                      juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(2.0f);
    if (isButtonDown || box.isPopupActive())
        neu::drawInset(g, area, 8.0f, palette::well(), 0.5f);
    else
        neu::drawRaised(g, area, 8.0f, box.isMouseOver(true) ? palette::raised.brighter(0.08f) : palette::raised, 0.3f);

    // 右端のへこんだ丸の中に、下向きの矢印
    const float d = area.getHeight() - 10.0f;
    const auto socket = juce::Rectangle<float>(area.getRight() - d - 5.0f, area.getCentreY() - d * 0.5f, d, d);
    juce::Path circle;
    circle.addEllipse(socket);
    neu::drawInset(g, circle, palette::well(), 0.3f);

    const auto c = socket.getCentre();
    juce::Path arrow;
    arrow.startNewSubPath(c.x - 3.5f, c.y - 1.5f);
    arrow.lineTo(c.x, c.y + 2.0f);
    arrow.lineTo(c.x + 3.5f, c.y - 1.5f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font MadizerLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return uiFont(juce::jmin(13.5f, (float) box.getHeight() * 0.45f));
}

void MadizerLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(10, 2, box.getWidth() - box.getHeight() - 10, box.getHeight() - 4);
    label.setFont(getComboBoxFont(box));
}

juce::Font MadizerLookAndFeel::getPopupMenuFont()
{
    return uiFont(13.5f);
}

void MadizerLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto area = juce::Rectangle<int>(0, 0, width, height).toFloat();
    g.setColour(palette::panel);
    g.fillRect(area);
    g.setColour(palette::accent.withAlpha(0.35f));
    g.drawRect(area, 1.0f);
}

void MadizerLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator,
                                           bool isActive, bool isHighlighted, bool isTicked, bool, const juce::String& text,
                                           const juce::String&, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour(palette::outline);
        g.fillRect(area.withSizeKeepingCentre(area.getWidth() - 16, 1));
        return;
    }

    auto r = area.reduced(4, 1);
    if (isHighlighted && isActive)
    {
        g.setColour(palette::selection);
        g.fillRoundedRectangle(r.toFloat(), 6.0f);
    }
    if (isTicked)
    {
        const auto dot = r.removeFromLeft(20).toFloat().withSizeKeepingCentre(6.0f, 6.0f);
        g.setColour(palette::accent);
        g.fillEllipse(dot);
    }
    else
    {
        r.removeFromLeft(20);
    }
    g.setColour(isActive ? (isHighlighted ? juce::Colours::white : palette::text) : palette::textDim());
    g.setFont(getPopupMenuFont());
    g.drawText(text, r, juce::Justification::centredLeft);
}

void MadizerLookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool isSeparator, int, int& idealWidth,
                                                   int& idealHeight)
{
    idealHeight = isSeparator ? 8 : 32;
    idealWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(getPopupMenuFont(), text)) + 48;
}

juce::Font MadizerLookAndFeel::getLabelFont(juce::Label& label)
{
    return label.getFont();
}
} // namespace madizer::gui
