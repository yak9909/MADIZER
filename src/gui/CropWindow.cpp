#include "gui/CropWindow.h"
#include "gui/HostFocus.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Palette.h"
#include "gui/Skin.h"

namespace madizer::gui
{
namespace
{
constexpr int panelW = 768, panelH = 336;
constexpr int edgeGrab = 6;   // 範囲の端をつかめる幅（画素）

juce::String seconds(juce::int64 samples, double rate)
{
    return juce::String((double) samples / rate, 3) + " s";
}
} // namespace

// 中央のパネル（見出しは CROP と素材の名前）
class CropWindow::Body : public Panel
{
public:
    Body() : Panel("crop-panel", "CROP") {}
    using Panel::getContentBounds;
    using Panel::setTitle;
};

// ---- Wave ----
CropWindow::Wave::Wave(CropWindow& o) : owner(o)
{
    setComponentID("crop-wave");
}

juce::int64 CropWindow::Wave::positionAt(int x) const
{
    const auto length = owner.source.length;
    if (getWidth() <= 0 || length <= 0)
        return 0;
    return juce::jlimit<juce::int64>(0, length, (juce::int64) std::llround((double) x / getWidth() * (double) length));
}

float CropWindow::Wave::xOf(juce::int64 pos) const
{
    const auto length = owner.source.length;
    return length > 0 ? (float) ((double) pos / (double) length * getWidth()) : 0.0f;
}

void CropWindow::Wave::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    skin::drawInset(g, area, 6.0f, palette::well(), 1.0f);
    const auto& peaks = owner.source.peaks;
    const float midY = area.getCentreY(), half = area.getHeight() * 0.45f;
    const float x1 = xOf(owner.range.getStart()), x2 = xOf(owner.range.getEnd());

    // 選んだ範囲の外を暗く、中を明るく
    g.setColour(palette::accent.withAlpha(0.10f));
    g.fillRect(juce::Rectangle<float>(x1, area.getY(), x2 - x1, area.getHeight()));
    juce::RectangleList<float> inside, outside;
    const float barW = juce::jmax(1.0f, area.getWidth() / juce::jmax(1.0f, (float) peaks.size()));
    for (size_t i = 0; i < peaks.size(); ++i)
    {
        const float x = (float) i / (float) peaks.size() * area.getWidth();
        const float h = juce::jmax(1.0f, peaks[i] * half * 2.0f);
        (x + barW > x1 && x < x2 ? inside : outside).addWithoutMerging({ x, midY - h * 0.5f, barW, h });
    }
    g.setColour(palette::text.withAlpha(0.25f));
    g.fillRectList(outside);
    g.setColour(palette::line.withAlpha(0.85f));
    g.fillRectList(inside);
    g.setColour(palette::accent);
    g.drawVerticalLine(juce::roundToInt(x1), area.getY(), area.getBottom());
    g.drawVerticalLine(juce::roundToInt(x2) - 1, area.getY(), area.getBottom());
}

void CropWindow::Wave::mouseMove(const juce::MouseEvent& e)
{
    const bool nearEdge = std::abs(e.x - xOf(owner.range.getStart())) <= edgeGrab
                          || std::abs(e.x - xOf(owner.range.getEnd())) <= edgeGrab;
    setMouseCursor(nearEdge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::IBeamCursor);
}

void CropWindow::Wave::mouseDown(const juce::MouseEvent& e)
{
    const float xs = xOf(owner.range.getStart()), xe = xOf(owner.range.getEnd());
    if (std::abs(e.x - xe) <= edgeGrab && std::abs(e.x - xe) <= std::abs(e.x - xs))
        grab = Grab::end;
    else if (std::abs(e.x - xs) <= edgeGrab)
        grab = Grab::start;
    else
    {
        grab = Grab::fresh;   // 新しく引く（押した所が片方の端）
        anchor = positionAt(e.x);
    }
}

void CropWindow::Wave::mouseDrag(const juce::MouseEvent& e)
{
    const auto pos = positionAt(e.x);
    switch (grab)
    {
        case Grab::start: owner.setRange(pos, owner.range.getEnd(), true); break;
        case Grab::end: owner.setRange(owner.range.getStart(), pos, true); break;
        case Grab::fresh:
            if (std::abs(e.getDistanceFromDragStartX()) >= 2)
                owner.setRange(juce::jmin(anchor, pos), juce::jmax(anchor, pos), true);
            break;
        case Grab::none: break;
    }
}

// ---- CropWindow ----
CropWindow::CropWindow() : body(std::make_unique<Body>())
{
    setComponentID("crop-window");
    setVisible(false);
    addAndMakeVisible(*body);
    for (juce::Component* c : { (juce::Component*) &wave, (juce::Component*) &info, (juce::Component*) &snapButton,
                                (juce::Component*) &trimButton, (juce::Component*) &wholeButton,
                                (juce::Component*) &cancelButton, (juce::Component*) &okButton })
        body->addAndMakeVisible(c);

    info.setFont(uiFont(12.0f));
    info.setColour(juce::Label::textColourId, palette::text);
    snapButton.setComponentID("crop-snap");
    trimButton.setComponentID("crop-trim");
    wholeButton.setComponentID("crop-whole");
    cancelButton.setComponentID("crop-cancel");
    okButton.setComponentID("crop-ok");
    snapButton.setClickingTogglesState(true);
    snapButton.setToggleState(true, juce::dontSendNotification);
    snapButton.setTooltip("Move the edges to the nearest zero crossing (within 5 ms)");
    trimButton.setTooltip("Remove silence (below -50 dB) at both ends of the range");
    wholeButton.setTooltip("Use the whole file");

    trimButton.onClick = [this] {
        if (source.trim)
        {
            const auto trimmed = source.trim(range);
            setRange(trimmed.getStart(), trimmed.getEnd(), false);
        }
    };
    wholeButton.onClick = [this] { setRange(0, source.length, false); };
    cancelButton.onClick = [this] { close(false); };
    okButton.onClick = [this] { close(true); };

    // 中の部品はキーを受け取らない（D-016）。窓そのものは開いている間だけ受け取る（open）
    disableKeyboardFocus(*this);
}

CropWindow::~CropWindow() = default;

void CropWindow::open(Source newSource, juce::Range<juce::int64> current)
{
    source = std::move(newSource);
    body->setTitle("CROP  /  " + source.name);
    initial = current.isEmpty() ? juce::Range<juce::int64>(0, source.length) : current;
    setRange(initial.getStart(), initial.getEnd(), false);
    setVisible(true);
    toFront(false);
    repaint();
    // 開いている間だけキーを受け取る（D-086）。閉じたら DAW の窓に返す（HostFocus.h）
    setWantsKeyboardFocus(true);
    if (isShowing())
    {
        rememberHostFocus(*this);
        grabKeyboardFocus();
    }
}

void CropWindow::releaseKeys()
{
    if (source.stopPreview)
        source.stopPreview();
    if (hasKeyboardFocus(true))
        giveAwayKeyboardFocus();
    setWantsKeyboardFocus(false);
    giveBackHostFocus(*this);
}

void CropWindow::dismiss()
{
    releaseKeys();
    setVisible(false);
}

void CropWindow::togglePreview()
{
    if (source.isPreviewing && source.isPreviewing())
    {
        if (source.stopPreview)
            source.stopPreview();
    }
    else if (source.preview)
        source.preview(range);
}

bool CropWindow::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::spaceKey)
        togglePreview();
    else if (key == juce::KeyPress::returnKey)
        close(true);
    else if (key == juce::KeyPress::escapeKey)
        close(false);
    else
        return false;
    return true;
}

void CropWindow::setRange(juce::int64 start, juce::int64 end, bool snapEdges)
{
    // ファイルの端（0 と最後）は寄せない：端まで引いたら端を使いたいので
    if (snapEdges && snapButton.getToggleState() && source.snap)
    {
        if (start > 0 && start < source.length)
            start = source.snap(start);
        if (end > 0 && end < source.length)
            end = source.snap(end);
    }
    start = juce::jlimit<juce::int64>(0, source.length, start);
    end = juce::jlimit<juce::int64>(0, source.length, end);
    if (end < start)
        std::swap(start, end);
    if (end == start)
        end = juce::jmin(source.length, start + 1);
    range = { start, end };
    updateInfo();
    wave.repaint();
}

void CropWindow::updateInfo()
{
    const double rate = source.sampleRate > 0.0 ? source.sampleRate : 44100.0;
    info.setText("START " + seconds(range.getStart(), rate) + "     END " + seconds(range.getEnd(), rate) + "     LENGTH "
                     + seconds(range.getLength(), rate) + "          SPACE: PREVIEW   ENTER: OK   ESC: CANCEL",
                 juce::dontSendNotification);
}

void CropWindow::close(bool apply)
{
    releaseKeys();
    setVisible(false);
    if (apply)
    {
        if (onApply)
            onApply(range);
    }
    else if (onCancel)
        onCancel();
}

void CropWindow::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colours::black.withAlpha(0.6f));   // 下の画面を暗くする
    paintPanelSurfaces(g, *this);
}

void CropWindow::resized()
{
    body->setBounds(getLocalBounds().withSizeKeepingCentre(panelW, panelH));
    auto area = body->getContentBounds();
    auto buttons = area.removeFromBottom(layout::row);
    area.removeFromBottom(layout::space);
    info.setBounds(area.removeFromBottom(layout::row));
    area.removeFromBottom(layout::space);
    wave.setBounds(area);

    const auto place = [&buttons](juce::Button& b, int width, bool fromRight) {
        b.setBounds(fromRight ? buttons.removeFromRight(width) : buttons.removeFromLeft(width));
        if (fromRight)
            buttons.removeFromRight(layout::space);
        else
            buttons.removeFromLeft(layout::space);
    };
    place(snapButton, 128, false);
    place(trimButton, 120, false);
    place(wholeButton, 80, false);
    place(okButton, 80, true);
    place(cancelButton, 96, true);
}
} // namespace madizer::gui
