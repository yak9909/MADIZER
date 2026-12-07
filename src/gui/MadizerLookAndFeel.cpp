#include "gui/MadizerLookAndFeel.h"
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
    setColourScheme({ background, panel, raised, outline, text, accent, juce::Colours::white, selection, text });

    setColour(juce::ResizableWindow::backgroundColourId, background);
    setColour(juce::TextButton::buttonColourId, raised);
    setColour(juce::TextButton::buttonOnColourId, tabSelected);
    setColour(juce::TextButton::textColourOffId, text);
    setColour(juce::TextButton::textColourOnId, juce::Colours::white);
    setColour(juce::ComboBox::backgroundColourId, raised);
    setColour(juce::ComboBox::outlineColourId, outline);
    setColour(juce::ComboBox::textColourId, text);
    setColour(juce::ComboBox::arrowColourId, text);
    setColour(juce::PopupMenu::backgroundColourId, panel);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, selection);
    setColour(juce::PopupMenu::textColourId, text);
    setColour(juce::Label::textColourId, text);
    setColour(juce::Slider::rotarySliderFillColourId, accent);
    setColour(juce::Slider::rotarySliderOutlineColourId, outline);
    setColour(juce::Slider::thumbColourId, text);
    setColour(juce::Slider::trackColourId, accent);
    setColour(juce::Slider::backgroundColourId, background);
    setColour(juce::TextEditor::backgroundColourId, background);
    setColour(juce::TextEditor::textColourId, text);
    setColour(juce::TextEditor::highlightColourId, selection);
    setColour(juce::TextEditor::outlineColourId, outline);
    setColour(juce::TextEditor::focusedOutlineColourId, accent);
    setColour(juce::CaretComponent::caretColourId, accent);
}

void MadizerLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat().reduced(2.0f);
    const auto size = juce::jmin(bounds.getWidth(), bounds.getHeight());
    const auto area = bounds.withSizeKeepingCentre(size, size);
    const auto centre = area.getCentre();
    const auto arcRadius = size * 0.5f - 2.0f;
    const auto arcThickness = juce::jmax(2.0f, size * 0.07f);
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);

    // 目盛りの溝
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(palette::outline);
    g.strokePath(track, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 値の弧（両側のつまみは中央から）
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto fromAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - fromAngle) > 0.001f)
    {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            juce::jmin(fromAngle, angle), juce::jmax(fromAngle, angle), true);
        g.setColour(slider.isEnabled() ? palette::accent : palette::outline);
        g.strokePath(value, juce::PathStrokeType(arcThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // つまみの本体
    const auto bodyRadius = arcRadius - arcThickness - 2.0f;
    g.setColour(palette::knobBody());
    g.fillEllipse(centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f);
    g.setColour(palette::outline);
    g.drawEllipse(centre.x - bodyRadius, centre.y - bodyRadius, bodyRadius * 2.0f, bodyRadius * 2.0f, 1.0f);

    // 指し示す線
    const auto tip = centre.getPointOnCircumference(bodyRadius * 0.85f, angle);
    const auto base = centre.getPointOnCircumference(bodyRadius * 0.35f, angle);
    g.setColour(palette::text);
    g.drawLine({ base, tip }, juce::jmax(1.5f, size * 0.04f));
}

void MadizerLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float, float, juce::Slider::SliderStyle style, juce::Slider&)
{
    // ピッチ・モジュレーションのホイール用（縦）
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    g.setColour(palette::background);
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(area.reduced(0.5f), 4.0f, 1.0f);

    if (style == juce::Slider::LinearVertical)
    {
        const auto thumb = juce::Rectangle<float>(area.getX() + 3.0f, sliderPos - 4.0f, area.getWidth() - 6.0f, 8.0f);
        g.setColour(palette::raised.brighter(0.3f));
        g.fillRoundedRectangle(thumb, 2.0f);
        g.setColour(palette::accent);
        g.drawLine(thumb.getX() + 2.0f, thumb.getCentreY(), thumb.getRight() - 2.0f, thumb.getCentreY(), 1.5f);
    }
}

void MadizerLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& backgroundColour,
                                              bool highlighted, bool down)
{
    auto area = button.getLocalBounds().toFloat().reduced(0.5f);
    auto colour = button.getToggleState() ? button.findColour(juce::TextButton::buttonOnColourId) : backgroundColour;
    if (down)
        colour = colour.brighter(0.15f);
    else if (highlighted)
        colour = colour.brighter(0.07f);

    g.setColour(colour);
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(button.getToggleState() ? palette::accent.withAlpha(0.6f) : palette::outline);
    g.drawRoundedRectangle(area, 4.0f, 1.0f);
}

juce::Font MadizerLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return uiFont(juce::jmin(14.0f, buttonHeight * 0.5f), true);
}

void MadizerLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto area = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(0.5f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(area, 4.0f);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(area, 4.0f, 1.0f);

    // 下向きの矢印
    const auto cx = (float) width - 14.0f;
    const auto cy = (float) height * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
    arrow.lineTo(cx, cy + 2.0f);
    arrow.lineTo(cx + 4.0f, cy - 2.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId));
    g.strokePath(arrow, juce::PathStrokeType(1.5f));
}

juce::Font MadizerLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return uiFont(juce::jmin(14.0f, box.getHeight() * 0.5f));
}

void MadizerLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(8, 1, box.getWidth() - 28, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

juce::Font MadizerLookAndFeel::getPopupMenuFont()
{
    return uiFont(14.0f);
}

juce::Font MadizerLookAndFeel::getLabelFont(juce::Label& label)
{
    return label.getFont();
}
} // namespace madizer::gui
