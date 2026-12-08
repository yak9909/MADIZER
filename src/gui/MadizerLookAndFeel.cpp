#include "gui/MadizerLookAndFeel.h"
#include "gui/Skin.h"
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

    // reference-4 のつまみ：暗い丸の本体、外に細い溝と銀色の値の弧、中心から外へ白い針
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
    g.setColour(palette::outline.brighter(0.4f));
    g.strokePath(track, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 値の弧（両側のつまみは中央から）
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto fromAngle = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs(angle - fromAngle) > 0.001f && slider.isEnabled())
    {
        juce::Path value;
        value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f,
                            juce::jmin(fromAngle, angle), juce::jmax(fromAngle, angle), true);
        // 光は Knob::paint が本体の外まで描く（ここで描くと本体の枠で切れる）
        g.setColour(palette::line);
        g.strokePath(value, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 本体：暗い丸と細い縁
    const auto bodyRadius = arcRadius - thickness * 0.5f - 1.5f;
    const auto body = juce::Rectangle<float>(bodyRadius * 2.0f, bodyRadius * 2.0f).withCentre(centre);
    g.setGradientFill(juce::ColourGradient(palette::raised.brighter(0.12f), body.getTopLeft(), palette::background,
                                           body.getBottomRight(), false));
    g.fillEllipse(body);
    g.setColour(palette::edge());
    g.drawEllipse(body, 1.0f);

    // 針
    juce::Path needle;
    needle.startNewSubPath(centre.getPointOnCircumference(bodyRadius * 0.3f, angle));
    needle.lineTo(centre.getPointOnCircumference(bodyRadius * 0.95f, angle));
    g.setColour(slider.isEnabled() ? palette::line : palette::textDim());
    g.strokePath(needle, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MadizerLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float, float, juce::Slider::SliderStyle style, juce::Slider&)
{
    // ピッチ・モジュレーションのホイール用（縦）
    const auto area = juce::Rectangle<int>(x, y, width, height).toFloat();
    skin::drawInset(g, area, 2.0f, palette::well());

    if (style == juce::Slider::LinearVertical)
    {
        // 銀色のつまみ（reference-4 のホイール）
        const auto thumb = juce::Rectangle<float>(area.getX() + 2.0f, sliderPos - 5.0f, area.getWidth() - 4.0f, 10.0f);
        g.setGradientFill(juce::ColourGradient(palette::whiteKey.brighter(0.2f), 0.0f, thumb.getY(), palette::whiteKey.darker(0.4f),
                                               0.0f, thumb.getBottom(), false));
        g.fillRect(thumb);
    }
}

void MadizerLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool highlighted, bool down)
{
    // reference-4 の SYNC：暗い面に細い縁。オンのときは縁と文字を明るくする
    const auto area = button.getLocalBounds().toFloat().reduced(1.0f);
    const bool on = down || button.getToggleState();
    g.setColour(on ? palette::selection : (highlighted ? skin::hoverLift(palette::raised) : palette::raised));
    g.fillRect(area);
    g.setColour(on ? palette::line.withAlpha(0.8f) : (highlighted ? palette::edge().brighter(0.3f) : palette::edge()));
    g.drawRect(area, 1.0f);
}

juce::Font MadizerLookAndFeel::getTextButtonFont(juce::TextButton&, int buttonHeight)
{
    return uiFont(juce::jmin(11.5f, (float) buttonHeight * 0.5f)).withExtraKerningFactor(0.12f);
}

void MadizerLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int,
                                      juce::ComboBox& box)
{
    // reference-4 のドロップダウン：暗い面、細い縁、右に細い山形の矢印
    const auto area = juce::Rectangle<int>(0, 0, width, height).toFloat().reduced(0.5f);
    const bool active = isButtonDown || box.isPopupActive();
    const bool hovered = box.isMouseOver(true);
    g.setColour(active ? palette::selection : (hovered ? skin::hoverLift(palette::raised) : palette::raised));
    g.fillRect(area);
    g.setColour(active ? palette::line.withAlpha(0.6f) : (hovered ? palette::edge().brighter(0.3f) : palette::edge()));
    g.drawRect(area, 1.0f);

    const juce::Point<float> c(area.getRight() - 12.0f, area.getCentreY());
    juce::Path arrow;
    arrow.startNewSubPath(c.x - 4.0f, c.y - 2.0f);
    arrow.lineTo(c.x, c.y + 2.0f);
    arrow.lineTo(c.x + 4.0f, c.y - 2.0f);
    g.setColour(palette::text);
    g.strokePath(arrow, juce::PathStrokeType(1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font MadizerLookAndFeel::getComboBoxFont(juce::ComboBox& box)
{
    return uiFont(juce::jmin(12.0f, (float) box.getHeight() * 0.5f));
}

void MadizerLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBounds(6, 1, box.getWidth() - 26, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
}

juce::Font MadizerLookAndFeel::getPopupMenuFont()
{
    return uiFont(12.5f);
}

void MadizerLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto area = juce::Rectangle<int>(0, 0, width, height).toFloat();
    g.setColour(palette::panel);
    g.fillRect(area);
    g.setColour(palette::edge());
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
