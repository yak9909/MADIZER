#include "gui/Widgets.h"
#include "gui/HostFocus.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Skin.h"
#include "gui/Palette.h"

namespace madizer::gui
{
// ---- Panel ----
Panel::Panel(const juce::String& componentId, const juce::String& t) : title(t)
{
    setComponentID(componentId);
}

void Panel::setTitle(const juce::String& newTitle)
{
    title = newTitle;
    repaint();
}

void Panel::paint(juce::Graphics& g)
{
    if (title.isEmpty())
        return;

    // 見出し：細い大文字を字間を空けて書く（reference-4 の FILTER・FX と同じ）
    g.setColour(palette::text);
    g.setFont(titleFont());
    g.drawText(title, getTitleRow().withTrimmedLeft(4), juce::Justification::centredLeft);
}

juce::Font Panel::titleFont()
{
    return uiFont(12.5f).withExtraKerningFactor(0.16f);
}

int Panel::getTitleTextWidth() const
{
    return 4 + juce::roundToInt(juce::GlyphArrangement::getStringWidth(titleFont(), title)) + 12;
}

juce::Rectangle<int> Panel::getTitleRow() const
{
    return { layout::pad, layout::space, getWidth() - 2 * layout::pad, layout::row };
}

juce::Rectangle<int> Panel::getContentBounds() const
{
    auto area = getLocalBounds();
    area.removeFromTop(title.isNotEmpty() ? layout::titleBar + layout::space : layout::pad);
    return area.withTrimmedLeft(layout::pad).withTrimmedRight(layout::pad).withTrimmedBottom(layout::pad);
}

void paintPanelSurfaces(juce::Graphics& g, juce::Component& parent)
{
    for (auto* child : parent.getChildren())
        if (child->isVisible() && dynamic_cast<Panel*>(child) != nullptr)
            skin::drawPanel(g, child->getBounds().toFloat());
}

// ---- Knob のモジュレーションの輪 ----
namespace
{
constexpr int ringRoom = 4;   // 輪を描くために、本体のまわりに空けておく幅

// LookAndFeel の drawRotarySlider と同じ寸法（溝の半径と太さ）
struct DialGeometry
{
    juce::Point<float> centre;
    float size, thickness, trackRadius, ringRadius;

    explicit DialGeometry(juce::Rectangle<int> sliderBounds)
    {
        const auto b = sliderBounds.toFloat();
        centre = b.getCentre();
        size = juce::jmin(b.getWidth(), b.getHeight());
        thickness = juce::jmax(4.0f, size * 0.13f);
        trackRadius = size * 0.5f - thickness * 0.5f - 1.0f;
        ringRadius = size * 0.5f + 1.5f;
    }
};

juce::String percent(double amount)
{
    return (amount > 0.0 ? "+" : "") + juce::String(juce::roundToInt(amount * 100.0)) + "%";
}
} // namespace

// 外周の輪の上だけでマウスを受け取る部品。輪を上下にドラッグして、量を変える（Serum と同じ）
class Knob::ModRing : public juce::Component
{
public:
    explicit ModRing(Knob& k) : knob(k)
    {
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity(false);
    }

    // 輪の線の上だけではつかみにくい（2026-12-09 の指摘）ので、本体の円の外なら、名前の行より上のどこでもつかめる（D-074）
    bool hitTest(int x, int y) override
    {
        if (knob.hub == nullptr || knob.ringSource().isEmpty())
            return false;
        const DialGeometry geo(knob.slider.getBounds());
        const auto p = juce::Point<float>((float) x, (float) y) + getPosition().toFloat();
        if (p.y >= (float) knob.nameLabel.getY())
            return false;   // 名前と値の行（値はダブルクリックで入力する）
        if (knob.numberBox)   // 数字の欄：箱の外（下の帯のあたり）で量を変える
            return ! knob.boxBounds().contains(p);
        return p.getDistanceFrom(geo.centre) >= geo.trackRadius - geo.thickness * 0.5f;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu())
        {
            knob.showModMenu();
            return;
        }
        source = knob.ringSource();
        if (auto* link = knob.hub->matrix.find(source, knob.modTarget))
            startAmount = link->amount;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (source.isEmpty() || e.mods.isPopupMenu())
            return;
        knob.dragAmount(source, startAmount, e);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        source = {};
        knob.updateValueText();
    }

    // ダブルクリックで量を 0 に戻す（Ctrl ＋クリックで初期値に戻す、と同じ考え方）
    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        const auto s = knob.ringSource();
        knob.hub->matrix.setAmount(s, knob.modTarget, 0.0);
        knob.hub->changed();
    }

private:
    Knob& knob;
    juce::String source;
    double startAmount = 0.0;
};

// ---- Knob ----
juce::TextEditor* ValueLabel::createEditorComponent()
{
    // Label::showEditor は、これを呼んだあとで入力欄にキーを取らせる。取られる前の窓をここで覚える
    rememberHostFocus(*this);
    return juce::Label::createEditorComponent();
}

Knob::Knob(const juce::String& n, double min, double max, double initial, const juce::String& s, int d)
    : name(n), suffix(s), decimals(d)
{
    slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange(min, max, decimals == 0 ? 1.0 : std::pow(10.0, -decimals));
    slider.setValue(initial, juce::dontSendNotification);
    slider.setDoubleClickReturnValue(true, initial);
    slider.onValueChange = [this] {
        updateValueText();
        repaintRing();   // 値の弧の光と、つないでいるときの輪は本体の外にはみ出すので、まわりも描き直す
        if (onChange)
            onChange();
    };
    addAndMakeVisible(slider);

    nameLabel.setText(name, juce::dontSendNotification);
    nameLabel.setFont(uiFont(10.5f).withExtraKerningFactor(0.12f));
    nameLabel.setJustificationType(juce::Justification::centred);
    nameLabel.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(nameLabel);

    valueLabel.setFont(uiFont(10.5f));
    valueLabel.setColour(juce::Label::textColourId, palette::textDim());
    valueLabel.setJustificationType(juce::Justification::centred);
    valueLabel.setEditable(false, true, false);
    valueLabel.onTextChange = [this] {
        slider.setValue(valueLabel.getText().retainCharacters("-0123456789.").getDoubleValue());
        updateValueText();
    };
    // Enter・Esc・外のクリックのどれで閉じても、入力欄が消えたあとにキーを DAW に返す（D-016）
    valueLabel.onEditorHide = [this] { giveBackHostFocusAsync(*this); };
    addAndMakeVisible(valueLabel);
    updateValueText();

    // 小さな形のとき、触っている間だけ名前の位置に値を出す
    slider.addMouseListener(this, false);
    slider.onDragStart = [this] { showValueInName(true); };
    slider.onDragEnd = [this] {
        if (!slider.isMouseOver())
            showValueInName(false);
    };

    ring = std::make_unique<ModRing>(*this);
    addAndMakeVisible(*ring);

    // Alt ＋本体のドラッグ：輪に出ている接続の量を変える（D-074）。つないでいなければふつうのドラッグ
    slider.onAltDown = [this](const juce::MouseEvent&) {
        altSource = ringSource();
        const auto* link = altSource.isNotEmpty() ? hub->matrix.find(altSource, modTarget) : nullptr;
        if (link == nullptr)
            return false;
        altStartAmount = link->amount;
        return true;
    };
    slider.onAltDrag = [this](const juce::MouseEvent& e) { dragAmount(altSource, altStartAmount, e); };
    slider.onAltUp = [this](const juce::MouseEvent&) {
        altSource = {};
        updateValueText();
    };
}

void Knob::dragAmount(const juce::String& source, double startAmount, const juce::MouseEvent& e)
{
    if (hub == nullptr || source.isEmpty())
        return;
    const double perPixel = e.mods.isShiftDown() ? 1.0 / 600.0 : 1.0 / 120.0;   // Shift で細かく
    hub->matrix.setAmount(source, modTarget, startAmount - perPixel * e.getDistanceFromDragStartY());
    if (auto* link = hub->matrix.find(source, modTarget))
        valueLabel.setText(source + " " + percent(link->amount), juce::dontSendNotification);
    hub->changed();
}

// ---- KnobSlider ----
void KnobSlider::mouseDown(const juce::MouseEvent& e)
{
    altDragging = e.mods.isAltDown() && ! e.mods.isPopupMenu() && onAltDown && onAltDown(e);
    if (! altDragging)
        juce::Slider::mouseDown(e);
}

void KnobSlider::mouseDrag(const juce::MouseEvent& e)
{
    if (altDragging)
    {
        if (onAltDrag)
            onAltDrag(e);
        return;
    }
    juce::Slider::mouseDrag(e);
}

void KnobSlider::mouseUp(const juce::MouseEvent& e)
{
    if (altDragging)
    {
        altDragging = false;
        if (onAltUp)
            onAltUp(e);
        return;
    }
    juce::Slider::mouseUp(e);
}

Knob::~Knob()
{
    if (hub != nullptr)
        hub->removeChangeListener(this);
}

void Knob::setCompact(bool shouldBeCompact)
{
    compact = shouldBeCompact;
    valueLabel.setVisible(!compact);
    resized();
}

void Knob::setNumberBox(bool shouldBeBox)
{
    numberBox = shouldBeBox;
    slider.setAlpha(numberBox ? 0.0f : 1.0f);   // ドラッグは本体の上下ドラッグのまま。見た目はこの部品が描く
    valueLabel.setVisible(! numberBox && ! compact);
    resized();
    repaint();
}

juce::Rectangle<float> Knob::boxBounds() const
{
    auto area = getLocalBounds().withTrimmedBottom(layout::label).toFloat();
    return area.withSizeKeepingCentre(juce::jmin(area.getWidth() - 4.0f, 52.0f), (float) layout::row);
}

void Knob::setModTarget(const juce::String& targetId)
{
    modTarget = targetId;
    resized();
    repaint();
}

void Knob::parentHierarchyChanged()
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

// ハブが変わるたびに全部のつまみを描き直すと、画面のほぼ全体の描き直しになって重い。
// 輪の見た目を決めるもの（つなげるか・接続の中身・注目しているソース）を文字列にまとめ、変わったときだけ輪のまわりを描き直す。
juce::String Knob::ringSignature() const
{
    if (hub == nullptr || modTarget.isEmpty())
        return {};
    juce::String sig;
    if (hub->dragging.isNotEmpty() && ModMatrix::canConnect(hub->dragging, modTarget))
        sig << "drag;";
    const auto links = hub->matrix.linksTo(modTarget);
    for (auto& l : links)
        sig << l.source << ':' << l.amount << ':' << (int) l.bipolar << (int) l.bypass << ';';
    if (!links.empty())
        sig << "focus=" << hub->focused;
    return sig;
}

void Knob::repaintRing()
{
    repaint(slider.getBounds().expanded(ringRoom + 8));   // 輪と光の広がりまで
}

void Knob::changeListenerCallback(juce::ChangeBroadcaster*)
{
    auto sig = ringSignature();
    if (sig == lastRingSignature)
        return;
    lastRingSignature = std::move(sig);
    repaintRing();
}

juce::String Knob::sourceOf(const SourceDetails& details) const
{
    const auto text = details.description.toString();
    return text.startsWith(modDragPrefix) ? text.substring(modDragPrefix.length()) : juce::String();
}

juce::String Knob::ringSource() const
{
    if (hub == nullptr || modTarget.isEmpty())
        return {};
    const auto links = hub->matrix.linksTo(modTarget);
    if (links.empty())
        return {};
    // 取っ手にマウスを乗せているソースがつながっていれば、それを出す。なければ最後につないだもの
    for (auto& l : links)
        if (l.source == hub->focused)
            return l.source;
    return links.back().source;
}

bool Knob::isInterestedInDragSource(const SourceDetails& details)
{
    return isEnabled() && ModMatrix::canConnect(sourceOf(details), modTarget);
}

void Knob::itemDragEnter(const SourceDetails&)
{
    dropHover = true;
    repaintRing();
}

void Knob::itemDragExit(const SourceDetails&)
{
    dropHover = false;
    repaintRing();
}

void Knob::itemDropped(const SourceDetails& details)
{
    dropHover = false;
    if (hub != nullptr && hub->matrix.connect(sourceOf(details), modTarget))
        hub->changed();
    repaint();
}

void Knob::mouseDown(const juce::MouseEvent& e)
{
    // つまみ（本体）を右クリック：つないだソースの一覧
    if (e.mods.isPopupMenu() && hub != nullptr && !hub->matrix.linksTo(modTarget).empty())
        showModMenu();
}

void Knob::showModMenu()
{
    if (hub == nullptr)
        return;
    const auto links = hub->matrix.linksTo(modTarget);
    juce::PopupMenu menu;
    for (int i = 0; i < (int) links.size(); ++i)
    {
        const auto& l = links[(size_t) i];
        juce::PopupMenu sub;
        sub.addItem(i * 10 + 1, "Bipolar", true, l.bipolar);
        sub.addItem(i * 10 + 2, "Bypass", true, l.bypass);
        sub.addSeparator();
        sub.addItem(i * 10 + 3, "Remove");
        menu.addSubMenu(l.source + "   " + percent(l.amount), sub);
    }
    menu.addSeparator();
    menu.addItem(1000, "Remove all modulation");

    juce::Component::SafePointer<Knob> safe(this);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe, links](int result) {
        if (safe == nullptr || safe->hub == nullptr || result == 0)
            return;
        auto& matrix = safe->hub->matrix;
        if (result == 1000)
            matrix.removeAllTo(safe->modTarget);
        else if (const auto index = (size_t) (result / 10); index < links.size())
        {
            const auto& l = links[index];
            if (auto* link = matrix.find(l.source, l.target))
                switch (result % 10)
                {
                    case 1: link->bipolar = !link->bipolar; break;
                    case 2: link->bypass = !link->bypass; break;
                    case 3: matrix.remove(l.source, l.target); break;
                    default: break;
                }
        }
        safe->hub->changed();
    });
}

void Knob::paint(juce::Graphics& g)
{
    if (numberBox)
    {
        // 数字の欄：沈んだ箱に値（Serum の数字の欄と同じ形）
        const auto box = boxBounds();
        skin::drawInset(g, box, 4.0f, palette::well(), 1.0f);
        g.setColour(slider.isEnabled() ? palette::text : palette::textDim());
        g.setFont(uiFont(12.0f, true));
        g.drawText(valueLabel.getText(), box, juce::Justification::centred);
        return;
    }
    // 値の弧と針の光（D-071）。本体（juce::Slider）は 24 px 四方ほどしかなく、そこで描くと光が枠で切れる。
    // 一回り大きいこの部品で、本体の下に描く。寸法は LookAndFeel の drawRotarySlider と同じ
    if (!slider.isEnabled())
        return;
    const DialGeometry geo(slider.getBounds());
    const auto params = slider.getRotaryParameters();
    const auto angleOf = [&](double p) { return params.startAngleRadians + (float) p * (params.endAngleRadians - params.startAngleRadians); };
    const auto c = geo.centre;
    const float angle = angleOf(slider.valueToProportionOfLength(slider.getValue()));
    const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const float from = bipolar ? (params.startAngleRadians + params.endAngleRadians) * 0.5f : params.startAngleRadians;

    if (std::abs(angle - from) <= 0.001f)
        return;
    juce::Path lit;   // 針は本体の暗い丸に隠れるので、弧だけを光らせる
    lit.addCentredArc(c.x, c.y, geo.trackRadius, geo.trackRadius, 0.0f, juce::jmin(from, angle), juce::jmax(from, angle), true);
    skin::glowOnly(g, lit, palette::line, 1.8f, 4.5f);   // 広がり約 8 px：描き直す範囲（repaintRing）に収まる
}

void Knob::paintOverChildren(juce::Graphics& g)
{
    if (hub == nullptr || modTarget.isEmpty())
        return;
    if (numberBox)
    {
        // 数字の欄：つなげるときは箱を光らせ、つないだら箱の下に値が動く範囲を細い帯で出す
        const auto box = boxBounds();
        if (hub->dragging.isNotEmpty() && ModMatrix::canConnect(hub->dragging, modTarget) && isEnabled())
        {
            g.setColour(palette::modulation.withAlpha(dropHover ? 1.0f : 0.45f));
            g.drawRoundedRectangle(box.expanded(1.5f), 4.0f, dropHover ? 2.0f : 1.2f);
        }
        const auto shown = ringSource();
        for (const auto& l : hub->matrix.linksTo(modTarget))
            if (l.source == shown)
            {
                const auto value = slider.valueToProportionOfLength(slider.getValue());
                const auto range = ModMatrix::sweep(value, l);
                const auto bar = juce::Rectangle<float>(box.getX(), box.getBottom() + 2.0f, box.getWidth(), 2.0f);
                g.setColour(palette::modulation.withAlpha(0.15f));
                g.fillRect(bar);
                g.setColour(l.bypass ? palette::textDim() : palette::modulation);
                g.fillRect(bar.withX(bar.getX() + bar.getWidth() * (float) range.getStart())
                              .withWidth(juce::jmax(1.5f, bar.getWidth() * (float) range.getLength())));
            }
        return;
    }
    const DialGeometry geo(slider.getBounds());
    const auto c = geo.centre;
    const auto params = slider.getRotaryParameters();

    // ドラッグ中：つなげるつまみを光らせ、指している先をもっと明るくする（Vital と同じ）
    if (hub->dragging.isNotEmpty() && ModMatrix::canConnect(hub->dragging, modTarget) && isEnabled())
    {
        g.setColour(palette::modulation.withAlpha(dropHover ? 0.22f : 0.08f));
        g.fillEllipse(juce::Rectangle<float>(geo.ringRadius * 2.0f, geo.ringRadius * 2.0f).withCentre(c));
        g.setColour(palette::modulation.withAlpha(dropHover ? 1.0f : 0.45f));
        g.drawEllipse(juce::Rectangle<float>(geo.ringRadius * 2.0f, geo.ringRadius * 2.0f).withCentre(c), dropHover ? 2.0f : 1.2f);
    }

    const auto links = hub->matrix.linksTo(modTarget);
    if (links.empty())
        return;
    const auto shown = ringSource();
    const ModLink* link = nullptr;
    for (auto& l : links)
        if (l.source == shown)
            link = &l;
    if (link == nullptr)
        return;

    // 輪：値が動く範囲。ほかのソースに注目しているときは薄くする
    const bool dim = hub->focused.isNotEmpty() && hub->focused != link->source;
    const auto value = slider.valueToProportionOfLength(slider.getValue());
    const auto range = ModMatrix::sweep(value, *link);
    const auto angleOf = [&](double p) { return params.startAngleRadians + (float) p * (params.endAngleRadians - params.startAngleRadians); };

    juce::Path track;
    track.addCentredArc(c.x, c.y, geo.ringRadius, geo.ringRadius, 0.0f, params.startAngleRadians, params.endAngleRadians, true);
    g.setColour(palette::modulation.withAlpha(0.12f));
    g.strokePath(track, juce::PathStrokeType(2.0f));

    const auto colour = link->bypass ? palette::textDim() : palette::modulation.withAlpha(dim ? 0.35f : 1.0f);
    if (range.getLength() > 0.0005)
    {
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, geo.ringRadius, geo.ringRadius, 0.0f, angleOf(range.getStart()), angleOf(range.getEnd()), true);
        skin::strokeGlow(g, arc, colour, 2.5f, 4.5f);
    }
    // 量の向きの印：値の位置から、動く先の端に小さな点
    const auto tipAngle = angleOf(link->bipolar ? range.getEnd() : juce::jlimit(0.0, 1.0, value + link->amount));
    const auto tip = c.getPointOnCircumference(geo.ringRadius, tipAngle);
    juce::Path tipDot;
    tipDot.addEllipse(tip.x - 2.5f, tip.y - 2.5f, 5.0f, 5.0f);
    skin::fillGlow(g, tipDot, colour, 4.0f);

    // 2 つ以上つないでいるときは数を右上に出す
    if (links.size() > 1)
    {
        const auto badge = juce::Rectangle<float>(14.0f, 12.0f).withCentre({ c.x + geo.ringRadius, c.y - geo.ringRadius + 2.0f });
        g.setColour(palette::modulation);
        g.fillRoundedRectangle(badge, 6.0f);
        g.setColour(palette::well());
        g.setFont(uiFont(9.5f, true));
        g.drawText(juce::String((int) links.size()), badge, juce::Justification::centred);
    }
}

void Knob::mouseEnter(const juce::MouseEvent&)
{
    showValueInName(true);
}

void Knob::mouseExit(const juce::MouseEvent&)
{
    if (!slider.isMouseButtonDown())
        showValueInName(false);
}

void Knob::showValueInName(bool show)
{
    showingValue = compact && show;
    nameLabel.setText(showingValue ? valueLabel.getText() : name, juce::dontSendNotification);
    nameLabel.setColour(juce::Label::textColourId, showingValue ? palette::line : palette::text);
}

void Knob::resized()
{
    auto area = getLocalBounds();
    if (numberBox)
    {
        // 名前は下、箱は残りの真ん中。ドラッグは箱の上で受ける（本体は見えないが、箱と同じ所に置く）
        nameLabel.setBounds(area.removeFromBottom(layout::label));
        slider.setBounds(boxBounds().toNearestInt());
        ring->setBounds(getLocalBounds());
        return;
    }
    if (!compact)
        valueLabel.setBounds(area.removeFromBottom(layout::label));
    nameLabel.setBounds(area.removeFromBottom(layout::label));
    slider.setBounds(reservesRing() ? area.reduced(ringRoom) : area);
    ring->setBounds(getLocalBounds());
}

void Knob::updateValueText()
{
    const auto v = slider.getValue();
    juce::String text;
    if (textFromValue)
        text = textFromValue(v);
    else
    {
        text = juce::String(v, decimals);
        if (slider.getMinimum() < 0.0 && v > 0.0)
            text = "+" + text;
        text += suffix;
    }
    valueLabel.setText(text, juce::dontSendNotification);
    if (showingValue)
        nameLabel.setText(valueLabel.getText(), juce::dontSendNotification);
}

// ---- Segmented ----
Segmented::Segmented(const juce::StringArray& o, int s) : options(o), selected(s)
{
}

// 全体を 1 つの平行四辺形とみなし、項目ごとに同じ傾きの境目で切り分ける。
// 隣どうしが斜めの辺を共有するので、選んだ項目の塗りと隣の項目の間に隙間ができない（reference-4 のタブ）。
float Segmented::slant() const
{
    return juce::jmin(8.0f, (float) getHeight() * 0.35f);
}

juce::Path Segmented::segmentShape(int index) const
{
    const auto area = getLocalBounds().toFloat().withTrimmedBottom(1.0f);   // 下の 1 px は細い線
    const float s = slant();
    const float step = (area.getWidth() - s) / (float) options.size();
    const auto top = [&](int k) { return area.getX() + s + step * (float) k; };
    const auto bottom = [&](int k) { return area.getX() + step * (float) k; };
    juce::Path p;
    p.startNewSubPath(top(index), area.getY());
    p.lineTo(top(index + 1), area.getY());
    p.lineTo(bottom(index + 1), area.getBottom());
    p.lineTo(bottom(index), area.getBottom());
    p.closeSubPath();
    return p;
}

juce::Rectangle<float> Segmented::segmentBounds(int index) const
{
    // 文字とクリックの範囲：平行四辺形の上下の真ん中の幅
    const auto area = getLocalBounds().toFloat();
    const float s = slant();
    const float step = (area.getWidth() - s) / (float) options.size();
    return { area.getX() + s * 0.5f + step * (float) index, area.getY(), step, area.getHeight() };
}

void Segmented::paint(juce::Graphics& g)
{
    // 選んでいるものは銀色の面に暗い文字。ほかは暗い面に薄い文字。下に細い線
    const auto area = getLocalBounds().toFloat();
    g.setColour(palette::outline.brighter(0.3f));
    g.fillRect(area.withTop(area.getBottom() - 1.0f));

    g.setFont(uiFont(fontHeight).withExtraKerningFactor(0.1f));
    for (int i = 0; i < options.size(); ++i)
    {
        const bool on = i == selected;
        const auto shape = segmentShape(i);
        if (on)
        {
            g.setGradientFill(juce::ColourGradient(palette::tabSelected.brighter(0.15f), 0.0f, area.getY(),
                                                   palette::tabSelected.darker(0.15f), 0.0f, area.getBottom(), false));
            g.fillPath(shape);
        }
        else
        {
            g.setColour(i == hovered ? skin::hoverLift(palette::raised) : palette::raised);
            g.fillPath(shape);
        }
        g.setColour(on ? palette::textOnTab() : (i == hovered ? palette::text : palette::textDim()));
        g.drawText(options[i], segmentBounds(i).toNearestInt(), juce::Justification::centred);
    }

    // 選んでいる項目の下の線を光らせる（光は部品の中に収まるよう、上に向かって広がる）
    if (juce::isPositiveAndBelow(selected, options.size()))
    {
        const float s = slant();
        const float step = (area.getWidth() - s) / (float) options.size();
        const float y = area.getBottom() - 0.5f;
        juce::Path underline;
        underline.startNewSubPath(area.getX() + step * (float) selected + 1.0f, y);
        underline.lineTo(area.getX() + step * (float) (selected + 1) - 1.0f, y);
        skin::strokeGlow(g, underline, palette::line, 1.0f);
    }
}

void Segmented::mouseDown(const juce::MouseEvent& e)
{
    if (const int i = segmentAt(e.position); i >= 0)
        setSelected(i, true);
}

int Segmented::segmentAt(juce::Point<float> p) const
{
    for (int i = 0; i < options.size(); ++i)
        if (segmentBounds(i).contains(p))
            return i;
    return -1;
}

void Segmented::mouseMove(const juce::MouseEvent& e)
{
    if (const int i = segmentAt(e.position); i != hovered)
    {
        hovered = i;
        repaint();
    }
}

void Segmented::mouseExit(const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

void Segmented::setSelected(int index, bool notify)
{
    if (index == selected)
        return;
    selected = index;
    repaint();
    if (notify && onChange)
        onChange(selected);
}

// ---- DragGhost ----
DragGhost::DragGhost()
{
    setInterceptsMouseClicks(false, false);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
    setVisible(false);
}

void DragGhost::paint(juce::Graphics& g)
{
    g.setOpacity(opacity);
    g.drawImageAt(image, 0, 0);
}

void DragGhost::start(juce::Component& parent, juce::Image newImage, juce::Rectangle<int> from, int grabY)
{
    if (getParentComponent() != &parent)
        parent.addChildComponent(this);
    image = std::move(newImage);
    grabOffset = grabY - from.getY();
    setBounds(from);
    toFront(false);
    setVisible(true);
    repaint();
}

void DragGhost::follow(int mouseY)
{
    setTopLeftPosition(getX(), mouseY - grabOffset);
}

void DragGhost::stop()
{
    setVisible(false);
    image = {};
}

// ---- IconButton ----
IconButton::IconButton(const juce::String& name, Icon i) : juce::Button(name), icon(i)
{
}

void IconButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    auto box = getLocalBounds().toFloat();
    if (raisedStyle)
    {
        const auto shape = box.reduced(3.0f);
        if (down || getToggleState())
            skin::drawInset(g, shape, 8.0f, palette::well(), 0.5f);
        else
            skin::drawRaised(g, shape, 8.0f, highlighted ? skin::hoverLift(palette::raised) : palette::raised, 0.3f);
    }
    else if (highlighted && !down)
    {
        // 面のないアイコン（電源、◀ ▶ など）も、押せることがわかるよう薄い面を出す（2026-12-09）
        g.setColour(skin::hoverLift(palette::raised).withAlpha(0.8f));
        g.fillRoundedRectangle(box.reduced(2.0f), 4.0f);
    }

    const auto area = box.reduced(raisedStyle ? 10.0f : 6.0f);
    const auto c = area.getCentre();
    const auto r = juce::jmin(area.getWidth(), area.getHeight()) * 0.5f;

    auto colour = palette::text;
    if (icon == Icon::power || icon == Icon::lock)
        colour = getToggleState() ? palette::accent.brighter(0.2f) : palette::textDim();
    if (highlighted && !down)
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
            p.startNewSubPath(c.x, c.y - r * 0.95f);
            p.lineTo(c.x, c.y - r * 0.15f);
            if (getToggleState())
                skin::strokeGlow(g, p, colour, 1.6f, 3.5f);   // オンの電源は光らせる（ボタンの枠で切れない広さ）
            else
                g.strokePath(p, stroke);
            break;
        }
        case Icon::cross:
        {
            // 消すボタン（MOD の MATRIX の行）
            p.startNewSubPath(c.x - r * 0.45f, c.y - r * 0.45f);
            p.lineTo(c.x + r * 0.45f, c.y + r * 0.45f);
            p.startNewSubPath(c.x + r * 0.45f, c.y - r * 0.45f);
            p.lineTo(c.x - r * 0.45f, c.y + r * 0.45f);
            g.strokePath(p, stroke);
            break;
        }
        case Icon::lock:
        {
            // 南京錠：四角い本体と、上の輪（外しているときは輪を右にずらして開いた形にする）
            const auto body = juce::Rectangle<float>(c.x - r * 0.62f, c.y - r * 0.05f, r * 1.24f, r * 0.95f);
            g.fillRoundedRectangle(body, 2.0f);
            const float shackleX = getToggleState() ? c.x : c.x + r * 0.45f;
            const float shackleBottom = getToggleState() ? body.getY() : body.getY() - r * 0.25f;
            p.startNewSubPath(shackleX - r * 0.38f, shackleBottom);
            p.lineTo(shackleX - r * 0.38f, c.y - r * 0.45f);
            p.addCentredArc(shackleX, c.y - r * 0.45f, r * 0.38f, r * 0.38f, 0.0f, -juce::MathConstants<float>::halfPi,
                            juce::MathConstants<float>::halfPi);
            p.lineTo(shackleX + r * 0.38f, body.getY());
            g.strokePath(p, stroke);
            break;
        }
    }
}

// ---- 小さな見出し ----
void setupCaption(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(uiFont(10.5f).withExtraKerningFactor(0.14f));
    label.setColour(juce::Label::textColourId, palette::textDim());
    label.setBorderSize({ 0, 0, 0, 0 });
}

juce::PopupMenu::Options menuAtMouse(juce::Component& target)
{
    return juce::PopupMenu::Options().withTargetComponent(&target).withMousePosition();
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
