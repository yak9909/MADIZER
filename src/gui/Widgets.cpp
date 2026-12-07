#include "gui/Widgets.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"

namespace madizer::gui
{
// ---- Panel ----
Panel::Panel(const juce::String& componentId, const juce::String& t) : title(t)
{
    setComponentID(componentId);
}

void Panel::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(palette::panel);
    g.fillRoundedRectangle(area, 6.0f);
    g.setColour(palette::outline);
    g.drawRoundedRectangle(area, 6.0f, 1.0f);

    if (title.isNotEmpty())
    {
        g.setColour(palette::text);
        g.setFont(uiFont(15.0f, true));
        g.drawText(title, getTitleBarBounds().withTrimmedLeft(14), juce::Justification::centredLeft);
    }
}

juce::Rectangle<int> Panel::getTitleBarBounds() const
{
    return getLocalBounds().removeFromTop(titleHeight);
}

juce::Rectangle<int> Panel::getContentBounds() const
{
    return getLocalBounds().withTrimmedTop(title.isNotEmpty() ? titleHeight : 0).reduced(10, 6);
}

// ---- Knob ----
Knob::Knob(const juce::String& name, double min, double max, double initial, const juce::String& s, int d)
    : suffix(s), decimals(d)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange(min, max, decimals == 0 ? 1.0 : std::pow(10.0, -decimals));
    slider.setValue(initial, juce::dontSendNotification);
    slider.setDoubleClickReturnValue(true, initial);
    slider.onValueChange = [this] {
        updateValueText();
        if (onChange)
            onChange();
    };
    addAndMakeVisible(slider);

    nameLabel.setText(name, juce::dontSendNotification);
    nameLabel.setFont(uiFont(12.5f, true));
    nameLabel.setJustificationType(juce::Justification::centred);
    nameLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(nameLabel);

    valueLabel.setFont(uiFont(12.5f));
    valueLabel.setColour(juce::Label::textColourId, palette::textDim());
    valueLabel.setJustificationType(juce::Justification::centred);
    valueLabel.setEditable(false, true, false);
    valueLabel.onTextChange = [this] {
        slider.setValue(valueLabel.getText().retainCharacters("-0123456789.").getDoubleValue());
        updateValueText();
    };
    addAndMakeVisible(valueLabel);
    updateValueText();
}

void Knob::resized()
{
    auto area = getLocalBounds();
    valueLabel.setBounds(area.removeFromBottom(16));
    nameLabel.setBounds(area.removeFromBottom(16));
    slider.setBounds(area.reduced(2));
}

void Knob::updateValueText()
{
    const auto v = slider.getValue();
    auto text = juce::String(v, decimals);
    if (slider.getMinimum() < 0.0 && v > 0.0)
        text = "+" + text;
    valueLabel.setText(text + suffix, juce::dontSendNotification);
}

// ---- IconButton ----
IconButton::IconButton(const juce::String& name, Icon i) : juce::Button(name), icon(i)
{
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto area = getLocalBounds().toFloat().reduced(6.0f);
    const auto c = area.getCentre();
    const auto r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;

    auto colour = palette::text;
    if (icon == Icon::power)
        colour = getToggleState() ? palette::accent : palette::textDim();
    if (highlighted || down)
        colour = colour.brighter(0.3f);
    g.setColour(colour);

    juce::Path p;
    const juce::PathStrokeType stroke(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    switch (icon)
    {
        case Icon::undo:
        case Icon::redo:
        {
            // 時計の 10 時の位置から 5 時の位置まで回る弧。矢じりは 10 時の側（元に戻す）。やり直すは左右反転。
            const float radius = r * 0.62f;
            const float startAngle = -1.15f, endAngle = 2.5f;
            p.addCentredArc(c.x, c.y, radius, radius, 0.0f, startAngle, endAngle, true);
            const auto tip = c.getPointOnCircumference(radius, startAngle);
            // 反時計回りの進む向き
            const juce::Point<float> forward(-std::cos(startAngle), -std::sin(startAngle));
            for (float side : { 0.6f, -0.6f })
            {
                const auto d = forward.rotatedAboutOrigin(juce::MathConstants<float>::pi + side);
                p.startNewSubPath(tip);
                p.lineTo(tip + d * (r * 0.42f));
            }
            if (icon == Icon::redo)
                p.applyTransform(juce::AffineTransform::scale(-1.0f, 1.0f, c.x, c.y));
            g.strokePath(p, stroke);
            break;
        }
        case Icon::gear:
        {
            for (int i = 0; i < 8; ++i)
            {
                const auto ang = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
                g.drawLine({ c.getPointOnCircumference(r * 0.55f, ang), c.getPointOnCircumference(r * 0.95f, ang) }, 2.4f);
            }
            g.drawEllipse(c.x - r * 0.62f, c.y - r * 0.62f, r * 1.24f, r * 1.24f, 1.6f);
            g.drawEllipse(c.x - r * 0.25f, c.y - r * 0.25f, r * 0.5f, r * 0.5f, 1.4f);
            break;
        }
        case Icon::chevronLeft:
        case Icon::chevronRight:
        {
            const float dir = icon == Icon::chevronLeft ? 1.0f : -1.0f;
            p.startNewSubPath(c.x + dir * r * 0.25f, c.y - r * 0.5f);
            p.lineTo(c.x - dir * r * 0.25f, c.y);
            p.lineTo(c.x + dir * r * 0.25f, c.y + r * 0.5f);
            g.strokePath(p, stroke);
            break;
        }
        case Icon::power:
        {
            p.addCentredArc(c.x, c.y, r * 0.75f, r * 0.75f, 0.0f, 0.6f, juce::MathConstants<float>::twoPi - 0.6f, true);
            g.strokePath(p, stroke);
            g.drawLine(c.x, c.y - r * 0.95f, c.x, c.y - r * 0.15f, 1.6f);
            break;
        }
    }
}

// ---- キーボード入力 ----
void disableKeyboardFocus(juce::Component& root)
{
    root.setWantsKeyboardFocus(false);
    root.setMouseClickGrabsKeyboardFocus(false);
    for (auto* child : root.getChildren())
        disableKeyboardFocus(*child);
}
} // namespace madizer::gui
