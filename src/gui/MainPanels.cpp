#include "gui/Demo.h"
#include "gui/MainPanels.h"
#include "core/Ranges.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Skin.h"
#include "gui/Palette.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>

namespace madizer::gui
{
namespace
{
void setupCombo(juce::ComboBox& box, const juce::StringArray& items, int selectedIndex)
{
    box.addItemList(items, 1);
    box.setSelectedItemIndex(selectedIndex, juce::dontSendNotification);
}

// つまみを左から、決まった幅と layout::space の間隔で並べる
void placeKnobs(juce::Rectangle<int> area, std::initializer_list<Knob*> knobs, int width)
{
    for (auto* k : knobs)
    {
        k->setBounds(area.removeFromLeft(width).withHeight(layout::knobH));
        area.removeFromLeft(layout::space);
    }
}

// 左に小さな見出し、右に部品を置く 1 行
void placeLabelled(juce::Rectangle<int> rowArea, juce::Label& label, juce::Component& control, int labelWidth)
{
    label.setBounds(rowArea.removeFromLeft(labelWidth));
    control.setBounds(rowArea);
}

juce::String noteName(int note)
{
    return juce::MidiMessage::getMidiNoteName(note, true, true, 3);
}

using skin::drawSectionHeading;

// つまみを layerColumn（56 px）の列に左から置く。どのパネルでもつまみの間隔をそろえる（2026-12-08）
void placeInColumns(juce::Rectangle<int> rowArea, std::initializer_list<Knob*> knobs)
{
    int col = 0;
    for (auto* k : knobs)
        k->setBounds(rowArea.getX() + col++ * layout::layerColumn, rowArea.getY(), layout::layerColumn, layout::knobH);
}

// 同じ列の幅のまま、まとまりを欄の中央に置く（ENV・SLICE。2026-12-09 の要望「つまみを中心に寄せる」）
void placeInColumnsCentred(juce::Rectangle<int> rowArea, std::initializer_list<Knob*> knobs)
{
    const int width = (int) knobs.size() * layout::layerColumn;
    placeInColumns(rowArea.withSizeKeepingCentre(juce::jmin(width, rowArea.getWidth()), rowArea.getHeight()), knobs);
}
} // namespace

// ---- LayerList ----
LayerList::LayerList() : Panel("layers", "LAYERS")
{
    if (demo::enabled())   // 見本の名前（テスト・PNG。M7）
        rows = {{ { "Voice", "PSOLA", true }, { "Voice -1 oct", "PSOLA", true }, { "Saw", "Wavetable", true }, { "(empty)", "", false } }};
    for (size_t i = 0; i < powerButtons.size(); ++i)
    {
        powerButtons[i] = std::make_unique<IconButton>("power", IconButton::Icon::power);
        powerButtons[i]->setClickingTogglesState(true);
        powerButtons[i]->setToggleState(rows[i].used, juce::dontSendNotification);
        powerButtons[i]->addMouseListener(this, false);   // ホバーの印のため（mouseMove の注）
        powerButtons[i]->onStateChange = [this] { repaint(); };   // オンオフで名前の明るさを変える
        addAndMakeVisible(*powerButtons[i]);
    }
}

void LayerList::setRow(int index, const juce::String& name, const juce::String& detail)
{
    auto& row = rows[(size_t) juce::jlimit(0, 3, index)];
    if (row.name == name && row.detail == detail)
        return;
    row.name = name;
    row.detail = detail;
    repaint();
}

void LayerList::setSelected(int index)
{
    if (index == selected)
        return;
    selected = juce::jlimit(0, 3, index);
    repaint();
}

juce::Rectangle<int> LayerList::rowBounds(int index) const
{
    return getContentBounds().withHeight(layout::layerRow).translated(0, index * (layout::layerRow + layout::space));
}

void LayerList::paint(juce::Graphics& g)
{
    Panel::paint(g);
    for (int i = 0; i < (int) rows.size(); ++i)
    {
        auto row = rowBounds(i);
        skin::drawListRow(g, row, i == selected, i == hovered);
        const bool isSelected = i == selected;
        const auto& info = rows[(size_t) i];

        auto numberBox = row.removeFromLeft(layout::layerRow);
        g.setColour(isSelected ? palette::line : palette::textDim());
        g.setFont(uiFont(12.0f, true));
        g.drawText(juce::String(i + 1), numberBox, juce::Justification::centred);

        row.removeFromRight(layout::layerRow); // 電源ボタン
        const bool on = powerButtons[(size_t) i]->getToggleState();
        g.setColour(on ? (isSelected ? palette::line : palette::text) : palette::textDim());
        g.setFont(uiFont(12.0f, isSelected));
        g.drawText(info.name, row, juce::Justification::centredLeft);
        g.setColour(palette::textDim());
        g.setFont(uiFont(10.0f));
        g.drawText(info.detail.toUpperCase(), row, juce::Justification::centredRight);
    }
}

void LayerList::resized()
{
    for (int i = 0; i < (int) powerButtons.size(); ++i)
        powerButtons[(size_t) i]->setBounds(rowBounds(i).removeFromRight(layout::layerRow).withSizeKeepingCentre(layout::row, layout::row));
}

void LayerList::mouseDown(const juce::MouseEvent& e)
{
    if (e.eventComponent != this)
        return;   // 電源ボタンのクリック（ホバーのために通知を受け取っている）では行を選ばない
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rowBounds(i).contains(e.getPosition()))
        {
            selected = i;
            if (onSelect)
                onSelect(i);
            repaint();
        }
}

int LayerList::rowAt(juce::Point<int> p) const
{
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rowBounds(i).contains(p))
            return i;
    return -1;
}

// ホバー：行の中の電源ボタンのマウスの通知も受け取る（コンストラクタの addMouseListener）。
// JUCE は、電源ボタンから外へ直接出たとき、ボタンにだけ mouseExit を送るので、親だけでは印が残ってしまう
void LayerList::mouseMove(const juce::MouseEvent& e)
{
    setHovered(rowAt(e.getEventRelativeTo(this).getPosition()));
}

void LayerList::mouseEnter(const juce::MouseEvent& e)
{
    mouseMove(e);
}

void LayerList::mouseExit(const juce::MouseEvent&)
{
    // 自分から電源ボタンへ移ったときは、すぐあとにボタンの mouseEnter が来て行を求め直す
    setHovered(-1);
}

void LayerList::setHovered(int index)
{
    if (index == hovered)
        return;
    hovered = index;
    repaint();
}

// ---- LayerPanel ----
LayerPanel::LayerPanel() : Panel("layer", "LAYER 1")
{
    setupCombo(playback, { "Resample", "PSOLA", "Resynth", "Wavetable" }, 0);
    setupCombo(wave, { "Sample", "Sine", "Saw", "Square", "Triangle", "Pulse" }, 0);
    wave.setTooltip("Wavetable source: cycles cut from the sample, or a built-in wave");
    addChildComponent(wave);
    formantStage.fontHeight = 10.5f;
    oct = std::make_unique<Knob>("OCT", -4.0, 4.0, 0.0);
    sem = std::make_unique<Knob>("SEM", -12.0, 12.0, 0.0);
    fin = std::make_unique<Knob>("FIN", -100.0, 100.0, 0.0);
    crs = std::make_unique<Knob>("CRS", -64.0, 64.0, 0.0, "", 2);   // 刻みのない連続の半音（Serum 2 の Coarse Pitch と同じ ±64）
    keep = std::make_unique<Knob>("KEEP", 0.0, 100.0, 100.0, " %");
    shift = std::make_unique<Knob>("SHIFT", -24.0, 24.0, 0.0, " st", 1);
    vol = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    pan = std::make_unique<Knob>("PAN", -100.0, 100.0, 0.0);
    unison = std::make_unique<Knob>("UNI", 1.0, 16.0, 1.0);
    detune = std::make_unique<Knob>("DET", 0.0, 100.0, 50.0, " %");   // 一番外のずれ = 2 半音 × DET^2.5（Serum 2 を測った形）
    spread = std::make_unique<Knob>("WIDTH", 0.0, 100.0, 100.0, " %");      // 脇のボイスを左右へ（Serum・Vital の Width）
    randomStart = std::make_unique<Knob>("RAND", 0.0, 100.0, 0.0, " %");   // 開始位置のばらつき（Serum のオシレーターの RAND と同じ置き場）
    blend = std::make_unique<Knob>("BLEND", 0.0, 100.0, 75.0, " %");      // 中央と脇のボイスの割合（Serum・Vital の Blend）
    // PITCH の段（OCT・SEM・FIN・CRS）はつまみ（2026-12-12 夜の指摘「PITCH をノブにして」）。UNI だけ数字の欄
    unison->setNumberBox(true);

    // 再生方式ごとのつまみ（05 §3.6・§3.7）。リサンプル再生は速さがピッチで決まるので、つまみを持たない
    speed = std::make_unique<Knob>("SPEED", 0.0, 400.0, 100.0, " %");
    scan = std::make_unique<Knob>("SCAN", 0.0, 100.0, 0.0, " %");
    frame = std::make_unique<Knob>("FRAME", 0.0, 100.0, 0.0, " %");
    // 再合成：倍音の数（少ないほど丸く澄んだ音、全部で録音どおり）と、倍音でない残り（息・子音。100% で録音どおり）。Spinal の SPECT と同じ考え方
    harmonics = std::make_unique<Knob>("HARM", 1.0, 512.0, 512.0);
    harmonics->getSlider().setTooltip("How many harmonics sound: fewer is rounder, 512 is the voice as recorded");
    noise = std::make_unique<Knob>("NOISE", 0.0, 100.0, 100.0, " %");
    noise->getSlider().setTooltip("What is not harmonic (breath, consonants): 0 % harmonics alone, 100 % as recorded");
    methodNote.setText("Loop is set\nper slice (SLICE)", juce::dontSendNotification);
    methodNote.setFont(uiFont(10.5f));
    methodNote.setColour(juce::Label::textColourId, palette::textDim());
    methodNote.setJustificationType(juce::Justification::centred);
    methodNote.setBorderSize({ 0, 0, 0, 0 });
    playback.onChange = [this] { showMethodKnobs(); };
    // リサンプル再生のタイムストレッチ：オンで高さと長さを別にする（SPEED とフォルマントが効く。設計書 2026-12-12 §1-3）
    stretchButton.setClickingTogglesState(true);
    stretchButton.setTooltip("Time-stretch: keep the length when the pitch changes (SPEED and FORMANT apply)");
    stretchButton.onStateChange = [this] {
        if (stretchShown != stretchButton.getToggleState())
            showMethodKnobs();
    };
    addChildComponent(stretchButton);

    // グラニュラー（2026-12-12）：見出しの右の SOUND / GRAIN で、ピッチ〜ユニゾンの段と入れ替えて出す（ENV・LFO の番号の切り替えと同じ形）。
    // 並びは Serum 2 の Granular と同じく、上の段に粒の作り方（SIZE・DENSITY）、下の段に粒ごとのばらつき（SPRAY・PITCH・PAN）
    pageTabs.fontHeight = 10.5f;
    pageTabs.getProperties().set("ab-skip", true);   // 表示の選択なので A/B に入れない
    pageTabs.onChange = [this](int index) { showPage(index); };
    addAndMakeVisible(pageTabs);
    grainSize = std::make_unique<Knob>("SIZE", 5.0, 1000.0, 80.0, " ms");
    grainDensity = std::make_unique<Knob>("DENSITY", 1.0, 200.0, 25.0, " /s", 1);
    grainSpray = std::make_unique<Knob>("SPRAY", 0.0, 500.0, 10.0, " ms");
    grainPitch = std::make_unique<Knob>("PITCH", 0.0, 1200.0, 0.0, " ct");
    grainPan = std::make_unique<Knob>("PAN", 0.0, 100.0, 0.0, " %");
    for (auto* b : { &grainButton, &grainSyncButton })
    {
        b->setClickingTogglesState(true);
        addChildComponent(b);
    }
    grainButton.setTooltip("Granular: play grains from the playhead (SPEED sets the length, the key sets the pitch). "
                           "With PSOLA / Resynth the grains come from that method's sound");
    grainSyncButton.setTooltip("SYNC: grains at a steady rate. Off: random intervals around the rate");
    grainButton.onStateChange = [this] {
        if (grainShown != grainButton.getToggleState())
            showMethodKnobs();
    };
    for (auto* k : { grainSize.get(), grainDensity.get(), grainSpray.get(), grainPitch.get(), grainPan.get() })
        addChildComponent(k);
    // PERIOD（1 周期の粒。2026-12-12 夜）：ゾーン（SAMPLE の範囲の右クリック Set Grain Zone）の中の周期を、キーの高さで並べる
    grainRandom = std::make_unique<Knob>("RANDOM", 0.0, 100.0, 50.0, " %");
    grainMelt = std::make_unique<Knob>("MELT", 0.0, 1000.0, 0.0, " ms");
    grainBreath = std::make_unique<Knob>("BREATH", 0.0, 100.0, 100.0, " %");
    grainHuman = std::make_unique<Knob>("HUMAN", -100.0, 100.0, 0.0, " %");
    grainSeamWidth = std::make_unique<Knob>("S.WIDTH", 2.0, 100.0, 25.0, " %");
    grainLayers = std::make_unique<Knob>("LAYERS", 1.0, 4.0, 1.0);
    grainLayers->setNumberBox(true);
    grainWidth = std::make_unique<Knob>("WIDTH", 0.0, 100.0, 50.0, " %");
    grainRandom->getSlider().setTooltip("How far each new grain may land from the last: 100 % anywhere in the zone, 0 % one grain (at START)");
    grainMelt->getSlider().setTooltip("0: every period a new grain. Above: each new grain melts into the last waveform over this time");
    grainBreath->getSlider().setTooltip("0 %: the voice alone, its breath taken out. 100 %: the breath as recorded (never melted)");
    grainHuman->getSlider().setTooltip("Centre: as recorded. Left: level evened out. Right: drift, tremor and jitter added");
    grainSeamWidth->getSlider().setTooltip("SEAM on: how much of each period, back from its end, bends to meet the next one");
    grainLayers->getSlider().setTooltip("Streams of different grains at the same pitch, mixed (1-4)");
    grainWidth->getSlider().setTooltip("Stereo spread of the LAYERS streams");
    grainPeriodButton.setTooltip("PERIOD: one-period grains from the GRAIN zone at the key's pitch. Off: CLOUD (SIZE / DENSITY grains)");
    grainSeamButton.setTooltip("SEAM on: periods end to end, each end bent to meet the next. Off: periods crossfaded");
    for (auto* b : { &grainPeriodButton, &grainSeamButton })
    {
        b->setClickingTogglesState(true);
        b->setToggleState(true, juce::dontSendNotification);   // パラメータの初期値と同じ（オン）
        addChildComponent(b);
    }
    grainPeriodButton.onStateChange = [this] {
        if (periodShown != grainPeriodButton.getToggleState())
            showPage(page);
    };
    for (auto* k : { grainRandom.get(), grainMelt.get(), grainBreath.get(), grainHuman.get(), grainSeamWidth.get(), grainLayers.get(),
                     grainWidth.get() })
        addChildComponent(k);
    grainNote.setText("GRAIN works with Resample, PSOLA and Resynth", juce::dontSendNotification);
    grainNote.setFont(uiFont(10.5f));
    grainNote.setColour(juce::Label::textColourId, palette::textDim());
    grainNote.setJustificationType(juce::Justification::centred);
    addChildComponent(grainNote);

    for (juce::Component* c : { (juce::Component*) &playback, (juce::Component*) &formantStage, (juce::Component*) &methodNote })
        addAndMakeVisible(c);
    for (auto* k : { speed.get(), scan.get(), frame.get(), harmonics.get(), noise.get(), oct.get(), sem.get(), fin.get(), crs.get(),
                     keep.get(), shift.get(), vol.get(), pan.get(), unison.get(), detune.get(), spread.get(), randomStart.get(), blend.get() })
        addAndMakeVisible(k);
    // フォルマントの前段・後段の切り替え（D-019）はまだ音に効かないので出さない（A/B の値の並びのために部品は残す）
    formantStage.setVisible(false);
    showMethodKnobs();
}

void LayerPanel::showMethodKnobs()
{
    const int method = playback.getSelectedItemIndex();   // 0 Resample, 1 PSOLA, 2 Resynth, 3 Wavetable
    // GRAIN は Resample・PSOLA・Resynth で使える（PSOLA・Resynth は 2026-12-13。波形テーブルでは使えない）
    const bool grainUsable = method == 0 || method == 1 || method == 2;
    const bool granular = grainUsable && grainButton.getToggleState();
    const bool stretching = method == 0 && stretchButton.getToggleState() && ! granular;
    stretchShown = stretchButton.getToggleState();
    grainShown = grainButton.getToggleState();
    stretchButton.setVisible(method == 0);
    stretchButton.setEnabled(! granular);   // GRAIN がオンなら STRETCH は効かない（D-095）
    // PERIOD はキーを押している間ずっと鳴る（長さを持たない）ので SPEED は出さない
    speed->setVisible(method == 1 || method == 2 || stretching || (granular && ! grainPeriodButton.getToggleState()));
    // フォルマントが効くのは PSOLA・再合成・タイムストレッチだけ（リサンプル再生は高さと一緒に動く。2026-12-12 の指摘「フォルマントが機能しない」）
    keep->setEnabled(method == 1 || method == 2 || stretching);
    shift->setEnabled(method == 1 || method == 2 || stretching);
    // 再合成の読み始めは START で決める（SCAN はモジュレーションの先として残す）。代わりに倍音の数と残り
    scan->setVisible(false);
    harmonics->setVisible(method == 2);
    noise->setVisible(method == 2);
    frame->setVisible(false);   // 波形テーブルの位置は START で決める（2026-12-12）。FRAME はモジュレーションの先（WT POS）だけ
    wave.setVisible(method == 3);
    methodNote.setVisible(false);
    // GRAIN のページ：波形テーブルでは使えない
    for (auto* k : { grainSize.get(), grainDensity.get(), grainSpray.get(), grainPitch.get(), grainPan.get(), grainRandom.get(),
                     grainMelt.get(), grainBreath.get(), grainHuman.get(), grainSeamWidth.get(), grainLayers.get(), grainWidth.get() })
        k->setEnabled(grainUsable);
    grainButton.setEnabled(grainUsable);
    grainSyncButton.setEnabled(grainUsable);
    grainPeriodButton.setEnabled(grainUsable);
    grainSeamButton.setEnabled(grainUsable);
    // PERIOD ではフォルマントが効く（粒を読む速さ。KEEP 100% で保つ）
    if (granular && grainPeriodButton.getToggleState())
    {
        keep->setEnabled(true);
        shift->setEnabled(true);
    }
    grainNote.setVisible(page == 1 && ! grainUsable);
    resized();
}

void LayerPanel::showPage(int index)
{
    page = juce::jlimit(0, 1, index);
    if (pageTabs.getSelected() != page)
        pageTabs.setSelected(page);
    const bool voicePage = page == 0;
    for (auto* k : { oct.get(), sem.get(), fin.get(), crs.get(), keep.get(), shift.get(), vol.get(), pan.get(), unison.get(),
                     detune.get(), spread.get(), blend.get() })
        k->setVisible(voicePage);
    // GRAIN のページ：PERIOD（1 周期の粒）と CLOUD（SIZE・DENSITY の粒）で出すつまみを替える
    periodShown = grainPeriodButton.getToggleState();
    const bool cloud = ! voicePage && ! periodShown, periodic = ! voicePage && periodShown;
    for (auto* k : { grainSize.get(), grainDensity.get(), grainSpray.get(), grainPitch.get(), grainPan.get() })
        k->setVisible(cloud);
    grainSyncButton.setVisible(cloud);
    for (auto* k : { grainRandom.get(), grainMelt.get(), grainBreath.get(), grainHuman.get(), grainSeamWidth.get(), grainLayers.get(),
                     grainWidth.get() })
        k->setVisible(periodic);
    grainSeamButton.setVisible(periodic);
    grainButton.setVisible(! voicePage);
    grainPeriodButton.setVisible(! voicePage);
    showMethodKnobs();
    repaint();
}

void LayerPanel::showLayer(int index, const juce::String& name)
{
    setTitle("LAYER " + juce::String(index + 1) + "  " + name.toUpperCase());

    // モジュレーションでつなげるつまみ（ボイスのパラメータ）。OCT・SEM・UNI は段で切り替わる値なので、
    // 連続的に動かす CRS を使う（マスター §5 の用語集）。つなぐ先はレイヤーごとに別
    const auto prefix = "layer" + juce::String(index + 1) + ".";
    for (auto [knob, id] : { std::pair { fin.get(), "fin" }, { crs.get(), "crs" }, { keep.get(), "keep" },
                             { shift.get(), "shift" }, { vol.get(), "vol" }, { pan.get(), "pan" }, { detune.get(), "detune" },
                             { spread.get(), "spread" }, { randomStart.get(), "rand" }, { blend.get(), "blend" }, { speed.get(), "speed" },
                             { scan.get(), "scan" }, { frame.get(), "frame" }, { grainSize.get(), "grainsize" },
                             { grainDensity.get(), "graindensity" }, { grainSpray.get(), "grainspray" }, { grainPitch.get(), "grainpitch" },
                             { grainPan.get(), "grainpan" } })
        knob->setModTarget(prefix + id);
}

Knob& LayerPanel::knob(const juce::String& id)
{
    if (id == "oct") return *oct;
    if (id == "sem") return *sem;
    if (id == "fin") return *fin;
    if (id == "crs") return *crs;
    if (id == "vol") return *vol;
    if (id == "unison") return *unison;
    if (id == "detune") return *detune;
    if (id == "spread") return *spread;
    if (id == "randstart") return *randomStart;
    if (id == "blend") return *blend;
    if (id == "speed") return *speed;
    if (id == "keep") return *keep;
    if (id == "shift") return *shift;
    if (id == "frame") return *frame;
    if (id == "scan") return *scan;
    if (id == "grainsize") return *grainSize;
    if (id == "graindensity") return *grainDensity;
    if (id == "grainspray") return *grainSpray;
    if (id == "grainpitch") return *grainPitch;
    if (id == "grainpan") return *grainPan;
    if (id == "grainrandom") return *grainRandom;
    if (id == "grainmelt") return *grainMelt;
    if (id == "grainbreath") return *grainBreath;
    if (id == "grainhuman") return *grainHuman;
    if (id == "grainseamw") return *grainSeamWidth;
    if (id == "grainlayers") return *grainLayers;
    if (id == "grainwidth") return *grainWidth;
    if (id == "resharm") return *harmonics;
    if (id == "resnoise") return *noise;
    jassert(id == "pan");
    return *pan;
}

void LayerPanel::resized()
{
    using namespace layout;
    headings.clear();
    auto area = getContentBounds();
    // 見出しの行の右に SOUND / GRAIN
    pageTabs.setBounds(getTitleRow().removeFromRight(2 * layerColumn).withSizeKeepingCentre(2 * layerColumn - 8, row - 4));
    const int sectionGap = 2 * space;   // 段と段の間（見出しの横線があるので、部品どうしの間より広く）

    // つまみを 56 px の列に置く（列の番号で指定する。空いた列は空けたまま）
    const auto placeInColumns = [](juce::Rectangle<int> rowArea, std::initializer_list<std::pair<Knob*, int>> knobs) {
        for (auto [k, col] : knobs)
            k->setBounds(rowArea.getX() + col * layerColumn, rowArea.getY(), layerColumn, knobH);
    };

    // PLAYBACK：見出しの行の右に再生方式。下の段の左 2 列に方式ごとのつまみ、右 2 列にフォルマントの前段・後段
    auto head = area.removeFromTop(row);
    playback.setBounds(head.removeFromRight(2 * layerColumn));
    headings.push_back({ "PLAYBACK", head.withTrimmedRight(space) });
    area.removeFromTop(space);
    auto playRow = area.removeFromTop(knobH);
    int col = 0;
    for (auto* k : { speed.get(), scan.get(), frame.get(), harmonics.get(), noise.get() })
        if (k->isVisible())
            placeInColumns(playRow, { { k, col++ } });
    methodNote.setBounds(playRow.withWidth(2 * layerColumn).withTrimmedBottom(label));
    // 波形テーブルの元：FRAME の右の列に、つまみの本体の高さの真ん中に置く
    wave.setBounds(playRow.withTrimmedLeft(layerColumn).withWidth(layerColumn).withSizeKeepingCentre(layerColumn - 4, row));
    // タイムストレッチの切り替えは 3 列目（つまみの本体の高さの真ん中）
    stretchButton.setBounds(playRow.withTrimmedLeft(2 * layerColumn).withWidth(layerColumn).withSizeKeepingCentre(layerColumn - 4, row));
    // 開始位置のばらつき（RAND）は右の列（Serum のオシレーターの PHASE の RAND と同じ置き場）
    placeInColumns(playRow, { { randomStart.get(), 3 } });
    formantStageName = {};
    area.removeFromTop(sectionGap);

    if (page == 1)
    {
        // GRAIN：上の段にオン・オフ、SIZE、DENSITY、SYNC。下の段に粒ごとのばらつき（Serum 2 の Granular と同じ並び）
        const auto centred = [](juce::Rectangle<int> r) { return r.withSizeKeepingCentre(layerColumn - 4, row); };
        const auto column = [&](juce::Rectangle<int> r, int col) { return centred(r.withTrimmedLeft(col * layerColumn).withWidth(layerColumn)); };
        headings.push_back({ "GRAIN", area.removeFromTop(label) });
        area.removeFromTop(space);
        auto grainRow = area.removeFromTop(knobH);
        grainButton.setBounds(column(grainRow, 0));
        grainPeriodButton.setBounds(column(grainRow, 1));
        if (periodShown)
        {
            // PERIOD：上の段に GRAIN・PERIOD・SEAM・LAYERS、中の段に粒の選び方と溶かし方、下の段に継ぎ目と広がり
            grainSeamButton.setBounds(column(grainRow, 2));
            placeInColumns(grainRow, { { grainLayers.get(), 3 } });
            area.removeFromTop(sectionGap);
            headings.push_back({ "PERIOD", area.removeFromTop(label) });
            area.removeFromTop(space);
            placeInColumns(area.removeFromTop(knobH),
                           { { grainRandom.get(), 0 }, { grainMelt.get(), 1 }, { grainBreath.get(), 2 }, { grainHuman.get(), 3 } });
            area.removeFromTop(sectionGap);
            headings.push_back({ "SEAM / STEREO", area.removeFromTop(label) });
            area.removeFromTop(space);
            placeInColumns(area.removeFromTop(knobH), { { grainSeamWidth.get(), 0 }, { grainWidth.get(), 1 } });
            area.removeFromTop(sectionGap);
            grainNote.setBounds(area.removeFromTop(row));
            return;
        }
        // CLOUD：上の段に GRAIN・PERIOD・SIZE・DENSITY、下の段に粒ごとのばらつきと SYNC（Serum 2 の Granular と同じ並び）
        placeInColumns(grainRow, { { grainSize.get(), 2 }, { grainDensity.get(), 3 } });
        area.removeFromTop(sectionGap);
        headings.push_back({ "RANDOM", area.removeFromTop(label) });
        area.removeFromTop(space);
        auto randomRow = area.removeFromTop(knobH);
        placeInColumns(randomRow, { { grainSpray.get(), 0 }, { grainPitch.get(), 1 }, { grainPan.get(), 2 } });
        grainSyncButton.setBounds(column(randomRow, 3));
        area.removeFromTop(sectionGap);
        grainNote.setBounds(area.removeFromTop(row));
        return;
    }

    // PITCH
    headings.push_back({ "PITCH", area.removeFromTop(label) });
    area.removeFromTop(space);
    placeInColumns(area.removeFromTop(knobH), { { oct.get(), 0 }, { sem.get(), 1 }, { fin.get(), 2 }, { crs.get(), 3 } });
    area.removeFromTop(sectionGap);

    // FORMANT と OUTPUT を左右に並べる
    auto pair = area.removeFromTop(label);
    headings.push_back({ "FORMANT", pair.removeFromLeft(2 * layerColumn).withTrimmedRight(space) });
    headings.push_back({ "OUTPUT", pair });
    area.removeFromTop(space);
    placeInColumns(area.removeFromTop(knobH), { { keep.get(), 0 }, { shift.get(), 1 }, { vol.get(), 2 }, { pan.get(), 3 } });
    area.removeFromTop(sectionGap);

    // UNISON
    headings.push_back({ "UNISON", area.removeFromTop(label) });
    area.removeFromTop(space);
    placeInColumns(area.removeFromTop(knobH), { { unison.get(), 0 }, { detune.get(), 1 }, { blend.get(), 2 }, { spread.get(), 3 } });
}

void LayerPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);

    for (auto& h : headings)
        drawSectionHeading(g, h.text, h.area);

    // フォルマントの前段・後段の切り替えの下に、つまみの名前と同じ形で名前を書く
    g.setColour(palette::text);
    g.setFont(uiFont(10.5f).withExtraKerningFactor(0.12f));
    if (! formantStageName.isEmpty())
        g.drawText("STAGE", formantStageName, juce::Justification::centred);   // 下の段の見出し FORMANT と重ならない名前
}

// ---- WaveformView ----
WaveformView::WaveformView(SampleModel& m) : Panel("waveform", "SAMPLE"), model(m), peaks(m.peaks)
{
    // 素材の読み込み（D-080）：見出しのファイル名を押して選ぶ。ファイルを落としても読み込む（isInterestedInFileDrag）
    sourceLabel.setTooltip("Click to load an audio file (or drop one on the waveform)");
    sourceLabel.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    sourceLabel.onClick = [this] { chooseFile(); };

    setupCaption(sliceByLabel, "SLICE BY");
    setupCombo(sliceMethod, SampleModel::methodNames(), model.getMethod());
    sliceMethod.setComponentID("slice-method");
    sensitivity = std::make_unique<Knob>("SENS", 0.0, 100.0, 60.0, " %");
    sensitivity->getSlider().setComponentID("slice-sens");
    sourceLabel.setFont(uiFont(12.5f));
    sourceLabel.setColour(juce::Label::textColourId, palette::textDim());
    sourceLabel.setJustificationType(juce::Justification::centredRight);
    setupCaption(loopLabel, "LOOP CANDIDATE");
    // 部品の下の名前は、つまみの名前と同じ文字・色・中央ぞろえ
    for (auto* l : { &sliceByLabel, &loopLabel })
    {
        l->setFont(uiFont(10.5f).withExtraKerningFactor(0.12f));
        l->setColour(juce::Label::textColourId, palette::text);
        l->setJustificationType(juce::Justification::centred);
    }
    candidateLabel.setFont(uiFont(12.0f, true));
    candidateLabel.setJustificationType(juce::Justification::centred);
    candidateLabel.setColour(juce::Label::textColourId, palette::modulation.interpolatedWith(palette::text, 0.6f));
    for (auto* b : { &prevLoop, &nextLoop })
        b->raisedStyle = true;
    prevLoop.setTooltip("The nearest loop candidate to the left of this loop");
    nextLoop.setTooltip("The nearest loop candidate to the right of this loop");
    prevLoop.onClick = [this] { stepCandidate(-1); };
    nextLoop.onClick = [this] { stepCandidate(+1); };

    // ループのクロスフェード（2026-12-13 の要望「LOOP はフェードを設定できるように。フェードアウトに入ったら、先にまた再生を
    // フェードインから重ねて、切れ目なく自然に」）。ループ候補の左に置く（選んでいるスライスのループの設定）
    loopFade = std::make_unique<Knob>("FADE", 0.0, 100.0, 0.0, " %");
    loopFade->getSlider().setComponentID("loop-fade");
    loopFade->getSlider().setTooltip("Loop crossfade, as a share of the loop: before the loop end, the sound leading into the loop "
                                     "start fades in over it, so the loop joins without a seam (forward loops)");
    loopFade->onChange = [this] {
        const int i = model.getSelected();
        auto& s = model.region(i).settings;
        const float value = (float) loopFade->getSlider().getValue() / 100.0f;
        if (std::abs(value - s.loopFade) < 1e-5f)
            return;   // 画面を合わせ直しただけ
        s.loopFade = value;
        if (onRegionEdited)
            onRegionEdited();
    };
    // 値はスライスの設定（SampleModel）が持ち、A/B と保存もそちらで行う。部品の値の並びには入れない（前の保存の並びを崩さない）
    loopFade->getProperties().set("ab-skip", true);
    addAndMakeVisible(*loopFade);
    // ループ候補の周期の数（2026-12-13 の要望「LOOP にマルチサイクルループも」）。選ぶとその組の一番よい候補を使う
    setupCombo(cycleGroup, SliceSettings::cycleGroupNames(), 0);
    cycleGroup.setTooltip("Loop length in pitch periods: 1 is a single-cycle loop, more keeps the voice's movement (multi-cycle)");
    cycleGroup.getProperties().set("ab-skip", true);   // 値はスライスの設定が持つ
    cycleGroup.onChange = [this] {
        const int i = model.getSelected();
        const int group = cycleGroup.getSelectedItemIndex();
        if (group < 0 || group == model.region(i).settings.cycleGroup)
            return;
        model.setCycleGroup(i, group);
        refresh();
        if (onRegionEdited)
            onRegionEdited();
    };
    setupCaption(cycleLabel, "CYCLES");
    cycleLabel.setFont(uiFont(10.5f).withExtraKerningFactor(0.12f));
    cycleLabel.setColour(juce::Label::textColourId, palette::text);
    cycleLabel.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(cycleGroup);
    addAndMakeVisible(cycleLabel);

    sliceMethod.onChange = [this] { reslice(); };
    resliceButton.onClick = [this] { reslice(); };
    // SENS を動かすとすぐ区切りが変わる（04 §3.2.1。解析はやり直さない）。分けない・手で分けるときは何もしない
    // 状態を戻すとき（A/B・画面を開く）は、モデルを戻したあとで同じ値が入るだけなので分け直さない（値がモデルと同じか見る）
    sensitivity->onChange = [this] {
        const float value = (float) sensitivity->getSlider().getValue() / 100.0f;
        if (std::abs(value - model.sensitivity) < 1e-4f)
            return;
        model.sensitivity = value;
        const int m = sliceMethod.getSelectedItemIndex();
        if (model.hasSliceSource() && m != SampleModel::none && m != SampleModel::manual)
            reslice();
    };
    autoLoopButton.onClick = [this] {
        // 全リージョンのループを自動（一番よい候補）に戻す（04 §3.2.5）
        for (int i = 0; i < model.size(); ++i)
            model.useCandidate(i, 0, SliceSettings::loopAuto);
        refresh();
        if (onRegionEdited)
            onRegionEdited();
    };

    for (juce::Component* c : { (juce::Component*) &sliceByLabel, (juce::Component*) &sliceMethod,
                                (juce::Component*) sensitivity.get(), (juce::Component*) &resliceButton,
                                (juce::Component*) &autoLoopButton, (juce::Component*) &sourceLabel,
                                (juce::Component*) &loopLabel, (juce::Component*) &prevLoop, (juce::Component*) &nextLoop,
                                (juce::Component*) &candidateLabel })
        addAndMakeVisible(c);
    refresh();
}

int WaveformView::boundaryAt(int x) const
{
    if (model.isWhole())
        return -1;
    const float t = toTime(x);
    return model.boundaryNear(t, std::abs(toTime(x + 6) - t));
}

juce::Rectangle<float> WaveformView::sliceTag(int index) const
{
    const float waveTop = (float) cursorLane().getBottom();
    return { toX(model.region(index).start), waveTop + 4.0f, 22.0f, 16.0f };
}

int WaveformView::boundaryAtPoint(juce::Point<int> p) const
{
    if (model.isWhole() || ! waveBounds().contains(p) || cursorLane().contains(p))
        return -1;
    for (int i = 1; i < model.size(); ++i)
        if (sliceTag(i).expanded(2.0f).contains(p.toFloat()))
            return i;   // 区切りの番号はスライスの番号（そのスライスの始まり）
    return boundaryAt(p.x);
}

void WaveformView::reslice()
{
    model.sensitivity = (float) sensitivity->getSlider().getValue() / 100.0f;
    model.reslice(sliceMethod.getSelectedItemIndex());
    clearSelection();
    refresh();
    if (onSliceSelected)
        onSliceSelected(model.getSelected());
}

void WaveformView::stepCandidate(int delta)
{
    const int i = model.getSelected();
    const int next = model.neighbourCandidate(i, delta);
    if (next < 0)
        return;
    model.useCandidate(i, next, next == 0 ? SliceSettings::loopAuto : SliceSettings::loopManual);
    refresh();
    if (onRegionEdited)
        onRegionEdited();
}

void WaveformView::updateCandidateLabel()
{
    const int i = model.getSelected();
    const auto& s = model.region(i).settings;
    const auto list = model.loopCandidates(i);
    juce::String text;
    if (! s.hasSearchRange())
        text = "SELECT > FIND";   // 範囲を選んで右クリックの Find Loop で探すまで候補はない（D-067）
    else if (s.loop == SliceSettings::loopOff)
        text = "OFF";
    else if (s.candidate < 0 || s.candidate >= (int) list.size())
        text = "HAND";
    else
    {
        // 無声の所の候補（解析。cycles が 0）は周期を持たない
        const int cycles = list[(size_t) s.candidate].cycles;
        text = juce::String(s.candidate + 1) + " / " + juce::String((int) list.size()) + "   "
               + (cycles > 0 ? juce::String(cycles) + " CYC" : juce::String("NO PITCH"));
    }
    candidateLabel.setText(text, juce::dontSendNotification);
    // ◀ ▶ は今のループから位置で一番近い候補へ動く（端では折り返さず、灰色にする。2026-12-13）
    const bool usable = s.loop != SliceSettings::loopOff && !list.empty();
    prevLoop.setEnabled(usable && model.neighbourCandidate(i, -1) >= 0);
    nextLoop.setEnabled(usable && model.neighbourCandidate(i, +1) >= 0);
    // FADE：選んでいるスライスの値。前向きのループがあるときだけ効く（往復・ループなしは灰色）
    loopFade->getSlider().setValue(100.0 * s.loopFade, juce::sendNotificationSync);
    loopFade->setEnabled(s.loop != SliceSettings::loopOff && s.loopEnd > s.loopStart && s.loopDir == 0);
    cycleGroup.setSelectedItemIndex(s.cycleGroup, juce::dontSendNotification);
    cycleGroup.setEnabled(s.hasSearchRange());
}

void WaveformView::setLayerName(const juce::String& name)
{
    layerName = name;
    const auto count = model.isWhole() ? juce::String("whole sample") : juce::String(model.size()) + " slices";
    // 伸び縮みで素材の長さが変わったら、元の長さとの比を出す（D-076）
    const float length = model.stretchedLength();
    const auto stretched = std::abs(length - 1.0f) >= 0.005f ? "  /  length x" + juce::String(length, 2) : juce::String();
    sourceLabel.setText(name + "  /  " + model.sourceName + "  /  " + count + stretched, juce::dontSendNotification);
}

void WaveformView::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser>("Load an audio file", juce::File(), "*.wav;*.aiff;*.aif;*.flac");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [this](const juce::FileChooser& fc) {
                             if (const auto file = fc.getResult(); file.existsAsFile() && onFileChosen)
                                 onFileChosen(file);
                         });
}

bool WaveformView::isInterestedInFileDrag(const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File(f).hasFileExtension("wav;aiff;aif;flac"))
            return true;
    return false;
}

void WaveformView::filesDropped(const juce::StringArray& files, int, int)
{
    for (auto& f : files)
        if (juce::File file(f); file.hasFileExtension("wav;aiff;aif;flac"))
        {
            if (onFileChosen)
                onFileChosen(file);
            return;
        }
}

void WaveformView::refresh()
{
    // 分け方ごとのつまみ：見本では SENS（トランジェント）だけを置き、ほかの分け方では使えない形にする
    sensitivity->setEnabled(model.getMethod() == SampleModel::transient);
    resliceButton.setEnabled(model.getMethod() != SampleModel::none);
    sliceMethod.setSelectedItemIndex(model.getMethod(), juce::dontSendNotification);
    // 範囲は素材の位置で持ち、スライスをまたいでよいので、ここでは消さない（分け直しと A/B のときだけ消す）。
    // A/B で素材の長さが変わったら表示を収め直す
    rescaleView();
    setLayerName(layerName);
    updateCandidateLabel();
    repaint();
}

juce::Rectangle<int> WaveformView::waveBounds() const
{
    return getContentBounds().withTrimmedBottom(layout::knobH + layout::space);
}

juce::Rectangle<int> WaveformView::cursorLane() const
{
    return waveBounds().reduced(2, 0).withTrimmedTop(2).withHeight(layout::label + 4);
}

// 表示の範囲（viewStart・viewLength）は、伸び縮みのあとの素材全体を 1 とした割合で持つ
float WaveformView::displayLength() const
{
    return drag == Drag::stretchMarker ? frozenLength : model.stretchedLength();
}

float WaveformView::viewX(float position) const
{
    const auto inner = waveBounds().reduced(layout::space, 0);
    return (float) inner.getX() + ((position - leftShift) / displayLength() - viewStart) / viewLength * (float) inner.getWidth();
}

float WaveformView::viewTime(int x) const
{
    const auto inner = waveBounds().reduced(layout::space, 0);
    const float u = viewStart + (float) (x - inner.getX()) / (float) inner.getWidth() * viewLength;
    return juce::jmax(0.0f, u * displayLength() + leftShift);
}

// 素材の位置は伸び縮みの印で読み替えて描く（波形も印のとおりに伸び縮みし、スライスの区切りも動く）
float WaveformView::toX(float t) const
{
    return viewX(model.warp(t));
}

float WaveformView::toTime(int x) const
{
    return model.unwarp(viewTime(x));
}

void WaveformView::setPlayhead(float t)
{
    t = t < 0.0f ? -1.0f : juce::jlimit(0.0f, 1.0f, t);
    if (t == playhead)
        return;
    playhead = t;
    repaint();
}

void WaveformView::setView(float start, float length)
{
    const auto v = waveview::clamp({ start, length }, minViewLength);
    viewStart = v.start;
    viewLength = v.length;
    repaint();
}

void WaveformView::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (!waveBounds().contains(e.getPosition()))
    {
        Component::mouseWheelMove(e, wheel);   // 波形の外（下の段）のホイールは親に渡す
        return;
    }
    const auto inner = waveBounds().reduced(layout::space, 0);
    const auto view = waveview::applyWheel({ viewStart, viewLength }, (float) (e.x - inner.getX()) / (float) inner.getWidth(), wheel,
                                           e.mods.isShiftDown(), minViewLength);
    setView(view.start, view.length);
}

int WaveformView::xOf(float t) const
{
    return juce::roundToInt(toX(t));
}

int WaveformView::sliceAt(juce::Point<int> p) const
{
    if (model.isWhole() || !waveBounds().contains(p))
        return -1;
    return model.regionAt(toTime(p.x));
}

void WaveformView::setHoveredSlice(int index)
{
    if (index == hoveredSlice)
        return;
    hoveredSlice = index;
    repaint(waveBounds());
}

void WaveformView::mouseExit(const juce::MouseEvent&)
{
    setHoveredSlice(-1);
    if (hoveredBoundary >= 0)
    {
        hoveredBoundary = -1;
        repaint(waveBounds());
    }
}

void WaveformView::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (e.mods.isMiddleButtonDown())
    {
        setView(0.0f, 1.0f);   // ミドルクリックのダブルクリックで全体の表示に戻す
        return;
    }
    // 伸び縮みの印のダブルクリックで印を消す（REAPER と同じ）
    if (e.mods.isLeftButtonDown() && ! e.mods.isCtrlDown())
        if (const int hit = stretchMarkerAt(e.getPosition()); hit >= 0)
        {
            model.removeStretchMarker(hit);
            // 2 回目の mouseDown でつかんだ印は消えた。番号がずれて隣の印を動かさないよう、つかむのをやめる
            drag = Drag::none;
            draggedMarker = -1;
            stretchChanged();
            return;
        }
    // スライスの区切り（線か番号の札）のダブルクリックで区切りを消す（2026-12-13 の指摘「SLICE マーカーの削除」。伸び縮みの印と同じ操作）
    if (e.mods.isLeftButtonDown() && ! e.mods.isCtrlDown())
        if (const int boundary = boundaryAtPoint(e.getPosition()); boundary >= 0 && model.removeBoundary(boundary))
        {
            drag = Drag::none;
            draggedBoundary = -1;
            hoveredBoundary = -1;
            sliceMethod.setSelectedItemIndex(model.getMethod(), juce::dontSendNotification);
            clearSelection();
            refresh();
            if (onSliceSelected)
                onSliceSelected(model.getSelected());
        }
}

juce::Point<float> WaveformView::loopFadeHandle() const
{
    const auto& s = model.region(model.getSelected()).settings;
    if (s.loop == SliceSettings::loopOff || s.loopEnd <= s.loopStart || s.loopDir != 0)
        return { -1.0f, -1.0f };
    const float fadeStart = s.loopEnd - s.loopFade * (s.loopEnd - s.loopStart);
    return { toX(fadeStart), (float) cursorLane().getBottom() + 34.0f };   // 番号の札（上から 4〜20 px）の下
}

WaveformView::Drag WaveformView::hitTest(juce::Point<int> p) const
{
    if (cursorLane().contains(p))
        return Drag::playStart;
    if (const auto handle = loopFadeHandle(); handle.x >= 0.0f && handle.getDistanceFrom(p.toFloat()) <= 8.0f)
        return Drag::loopFade;
    const auto& s = model.region(model.getSelected()).settings;
    if (s.loop != SliceSettings::loopOff && p.y >= waveBounds().getBottom() - 26)
    {
        if (std::abs((float) p.x - toX(s.loopStart)) <= 6.0f)
            return Drag::loopStart;
        if (std::abs((float) p.x - toX(s.loopEnd)) <= 6.0f)
            return Drag::loopEnd;
    }
    return Drag::none;
}

namespace
{
constexpr float candidateRowFromBottom = 34.0f;   // 候補の印の列（ループの帯のすぐ上）
}

int WaveformView::candidateAt(juce::Point<int> p) const
{
    const int i = model.getSelected();
    if (model.region(i).settings.loop == SliceSettings::loopOff)
        return -1;
    const float y = (float) waveBounds().getBottom() - candidateRowFromBottom;
    const auto list = model.loopCandidates(i);
    int best = -1;
    float bestDistance = 7.0f;
    for (int k = 0; k < (int) list.size(); ++k)
    {
        const auto& c = list[(size_t) k];
        const float d = p.toFloat().getDistanceFrom({ toX((c.start + c.end) * 0.5f), y });
        if (d < bestDistance)
        {
            best = k;
            bestDistance = d;
        }
    }
    return best;
}

void WaveformView::paint(juce::Graphics& g)
{
    Panel::paint(g);

    // 操作のヒント（見出しの行。以前は下の行に置いていた）
    g.setColour(palette::textDim().withAlpha(0.45f));
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.06f));
    // 区切りの上にカーソルがあるときは、区切りの操作を出す（2026-12-13 の指摘「SLICE マーカーの削除やドラッグでの移動」）
    g.drawText(hoveredBoundary >= 0 ? "SLICE: DRAG TO MOVE   DOUBLE CLICK: REMOVE" : "TOP: START   DRAG: SELECT   RIGHT CLICK: MENU",
               getTitleRow().withTrimmedLeft(getTitleTextWidth() + layout::space),
               juce::Justification::centredLeft);

    const auto area = waveBounds();
    skin::drawInset(g, area.toFloat(), 10.0f, palette::well(), 1.0f);

    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(area.reduced(2));
    const auto lane = cursorLane().toFloat();
    const float waveTop = lane.getBottom();
    const float midY = (waveTop + (float) area.getBottom()) * 0.5f;
    const float half = ((float) area.getBottom() - waveTop) * 0.40f;

    const int sel = model.getSelected();
    const auto& region = model.region(sel);
    const auto& s = region.settings;

    // 選んでいるスライス（分けないときは塗らない）
    if (!model.isWhole())
    {
        const auto selArea = juce::Rectangle<float>(toX(region.start), waveTop, toX(region.end) - toX(region.start),
                                                    (float) area.getBottom() - waveTop);
        g.setGradientFill(juce::ColourGradient(palette::accent.withAlpha(0.18f), selArea.getTopLeft(),
                                               palette::accent.withAlpha(0.04f), selArea.getBottomLeft(), false));
        g.fillRect(selArea);
    }

    // カーソルの下のスライス（選んでいないもの）：クリックで選べることがわかるよう、うっすら明るくする（2026-12-09）
    if (hoveredSlice >= 0 && hoveredSlice != sel && hoveredSlice < model.size())
    {
        const auto& h = model.region(hoveredSlice);
        g.setColour(palette::accent.withAlpha(0.06f));
        g.fillRect(juce::Rectangle<float>(toX(h.start), waveTop, toX(h.end) - toX(h.start), (float) area.getBottom() - waveTop));
    }

    // ループを探す範囲（D-067）：青く薄く塗り、両端に点線。まだ引いていないときは描かない
    float searchLabelX = -1.0f;   // 「SEARCH」の文字は、波形に隠れないよう最後に描く
    {
        const bool dragging = drag == Drag::searchNew;
        const float a = dragging ? juce::jmin(dragAnchor, dragCurrent) : s.searchStart;
        const float b = dragging ? juce::jmax(dragAnchor, dragCurrent) : s.searchEnd;
        if (dragging || s.hasSearchRange())
        {
            const float x1 = toX(juce::jlimit(region.start, region.end, a));
            const float x2 = toX(juce::jlimit(region.start, region.end, b));
            const auto band = juce::Rectangle<float>(x1, waveTop, x2 - x1, (float) area.getBottom() - waveTop);
            g.setColour(palette::modulation.withAlpha(0.07f));
            g.fillRect(band);
            const float dashes[] = { 3.0f, 3.0f };
            g.setColour(palette::modulation.withAlpha(0.7f));
            for (float x : { x1, x2 })
            {
                juce::Path edge, dashed;
                edge.startNewSubPath(x, waveTop);
                edge.lineTo(x, (float) area.getBottom());
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, dashes, 2);
                g.fillPath(dashed);
            }
            searchLabelX = x1;
        }
    }

    // ループの範囲：全体を薄く塗り、両端に線と、下に動かすための印（まだループの位置がないときは描かない）
    if (s.loop != SliceSettings::loopOff && s.loopEnd > s.loopStart)
    {
        const float x1 = toX(s.loopStart), x2 = toX(s.loopEnd);
        g.setColour(palette::accent.withAlpha(0.10f));
        g.fillRect(juce::Rectangle<float>(x1, waveTop, x2 - x1, (float) area.getBottom() - waveTop));
        g.setColour(palette::accent.withAlpha(0.8f));
        g.drawVerticalLine(juce::roundToInt(x1), waveTop, (float) area.getBottom());
        g.drawVerticalLine(juce::roundToInt(x2), waveTop, (float) area.getBottom());

        // ループのクロスフェード（D-103・D-108）：終わりの手前 F を塗り、フェードの曲線（出ていく側）を描く。
        // 入ってくる側（開始の手前 F）は点線の枠。上の方の四角のつまみで F を決める（FADE のつまみと同じ値）
        if (const auto handle = loopFadeHandle(); handle.x >= 0.0f)
        {
            const float length = s.loopEnd - s.loopStart;
            const float fadeLength = s.loopFade * length;
            const float f1 = toX(s.loopEnd - fadeLength);
            const float bottom = (float) area.getBottom();
            if (fadeLength > 0.0f)
            {
                g.setColour(palette::modulation.withAlpha(0.14f));
                g.fillRect(juce::Rectangle<float>(f1, waveTop, x2 - f1, bottom - waveTop));
                // 出ていく側の曲線（上から下へ）と、入ってくる側（下から上へ）
                juce::Path fadeOut, fadeIn;
                const float top = handle.y, low = bottom - 26.0f;
                fadeOut.startNewSubPath(f1, top);
                fadeIn.startNewSubPath(f1, low);
                for (int k = 1; k <= 24; ++k)
                {
                    const float u = (float) k / 24.0f;
                    const float o = 0.5f * std::sin(juce::MathConstants<float>::pi * (u - 0.5f));   // 05 §3.5 と同じ形（r = 1 のとき）
                    const float x = f1 + (x2 - f1) * u;
                    fadeOut.lineTo(x, top + (low - top) * (0.5f + o));
                    fadeIn.lineTo(x, low - (low - top) * (0.5f + o));
                }
                g.setColour(palette::modulation.withAlpha(0.9f));
                g.strokePath(fadeOut, juce::PathStrokeType(1.5f));
                g.setColour(palette::modulation.withAlpha(0.45f));
                g.strokePath(fadeIn, juce::PathStrokeType(1.0f));
                // 入ってくる側の元（開始の手前 F）
                const float i1 = toX(s.loopStart - fadeLength), i2 = x1;
                juce::Path frame, dashed;
                frame.addRectangle(i1, waveTop + 1.0f, i2 - i1, bottom - waveTop - 2.0f);
                const float dashes[] { 3.0f, 3.0f };
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, frame, dashes, 2);
                g.setColour(palette::modulation.withAlpha(0.5f));
                g.fillPath(dashed);
            }
            juce::Path grip;
            grip.addRectangle(handle.x - 4.0f, handle.y - 4.0f, 8.0f, 8.0f);
            skin::fillGlow(g, grip, palette::modulation, drag == Drag::loopFade ? 8.0f : 5.0f);
            g.setColour(palette::modulation.brighter(0.4f));
            g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
            const auto label = "FADE " + juce::String(juce::roundToInt(100.0f * s.loopFade)) + "%";
            g.drawText(label, juce::Rectangle<float>(handle.x - 70.0f, handle.y - 6.0f, 62.0f, 12.0f), juce::Justification::centredRight);
        }

        const auto bar = juce::Rectangle<float>(x1, (float) area.getBottom() - 22.0f, x2 - x1, 16.0f);
        g.setColour(palette::accent.withAlpha(0.30f));
        g.fillRect(bar);
        for (float x : { x1, x2 })
        {
            juce::Path grip;
            grip.addRoundedRectangle(juce::Rectangle<float>(x - 3.0f, bar.getY(), 6.0f, bar.getHeight()), 2.0f);
            skin::fillGlow(g, grip, palette::accent, 5.0f);
        }
        g.setColour(juce::Colours::white);
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        juce::String text = s.loopDir == 1 ? "PING-PONG" : "LOOP";
        if (s.loop == SliceSettings::loopAuto)
            text << "  AUTO";
        else if (s.candidate > 0)
            text << "  #" << (s.candidate + 1);
        // ピッチ同期のループは短いことが多いので、帯に入らないときは帯の右に書く
        const float textWidth = juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), text);
        if (bar.getWidth() >= textWidth + 12.0f)
            g.drawText(text, bar.reduced(6.0f, 0.0f), juce::Justification::centred);
        else
        {
            g.setColour(palette::accent.brighter(0.4f));
            g.drawText(text, bar.withX(x2 + 6.0f).withWidth(textWidth + 4.0f), juce::Justification::centredLeft);
        }

        // ループ候補の印（04 §3.2.5.1）：候補の真ん中の位置に点。よい候補ほど濃い。使っている候補は輪で囲む
        const auto list = model.loopCandidates(sel);
        const float y = (float) area.getBottom() - candidateRowFromBottom;
        for (int k = (int) list.size() - 1; k >= 0; --k)
        {
            const auto& c = list[(size_t) k];
            const float cx = toX((c.start + c.end) * 0.5f);
            const bool inUse = k == s.candidate;
            const auto colour = palette::modulation.withAlpha(inUse ? 1.0f : 0.25f + 0.6f * (c.score - 0.6f) / 0.4f);
            juce::Path dot;
            dot.addEllipse(cx - 3.0f, y - 3.0f, 6.0f, 6.0f);
            if (inUse)
            {
                // 使っている候補は青く光らせ、輪で囲む
                skin::fillGlow(g, dot, colour, 6.0f);
                juce::Path ring;
                ring.addEllipse(cx - 6.0f, y - 6.0f, 12.0f, 12.0f);
                skin::strokeGlow(g, ring, colour, 1.5f);
            }
            else
            {
                g.setColour(colour);
                g.fillPath(dot);
            }
        }
    }

    // 中心線と波形（選んでいるスライスの中は明るく）
    g.setColour(palette::outline.withAlpha(0.6f));
    g.drawHorizontalLine((int) midY, (float) area.getX(), (float) area.getRight());
    // Resynth：倍音の動きを後ろに（D-109）
    if (overlay.mode == PlaybackOverlay::resynth && overlay.harmonics != nullptr && waveSource != nullptr)
        paintHarmonics(g, area, waveTop);
    if (waveSource != nullptr)
        paintWave(g, area, waveTop, midY, half, region);
    // 素材がないとき：見本の山。縦線を 1 本ずつ描くと遅い（約 900 回の描画）ので、色ごとに長方形の一覧にまとめて 1 回で塗る
    // 拡大しているときは、1 つの山の幅を広げ（隙間なく並べる）、見えていない山は描かない
    juce::RectangleList<float> inside, outside;
    inside.ensureStorageAllocated((int) peaks.size());
    // 山の幅は伸び縮みに合わせて 1 つずつ求める（伸ばした区間では広く、縮めた区間では狭く）
    for (size_t i = 0; waveSource == nullptr && i < peaks.size(); ++i)
    {
        const float t = (float) i / (float) peaks.size();
        const float x = (float) juce::roundToInt(toX(t));
        const float peakWidth = juce::jmax(1.0f, toX((float) (i + 1) / (float) peaks.size()) - x);
        if (x + peakWidth < (float) area.getX() || x > (float) area.getRight())
            continue;
        const bool inSelection = model.isWhole() || (t >= region.start && t < region.end);
        const float h = juce::jmax(1.0f, peaks[i] * half * 2.0f);
        (inSelection ? inside : outside).addWithoutMerging({ x, midY - h * 0.5f, peakWidth > 1.0f ? std::ceil(peakWidth) : 1.0f, h });
    }
    // 波形には光を付けない（2026-12-09 のユーザーの要望。選んだスライスは明るい色だけで見分ける）
    g.setColour(palette::line.brighter(0.15f));
    g.fillRectList(inside);
    g.setColour(palette::line.withAlpha(0.55f));
    g.fillRectList(outside);
    paintOverlay(g, area, waveTop, midY, half);
    // 鳴っている位置のカーソル（2026-12-13）：波形の欄の上から下までの明るい線
    if (playhead >= 0.0f)
    {
        const float x = toX(playhead);
        if (x >= (float) area.getX() && x <= (float) area.getRight())
        {
            juce::Path line;
            line.startNewSubPath(x, waveTop);
            line.lineTo(x, (float) area.getBottom());
            skin::strokeGlow(g, line, palette::accent, 1.2f);
        }
    }

    // 伸び縮みの印（D-076）：印の間の区間を、伸ばしたらうっすら青、縮めたらうっすら灰色で塗り、倍率の文字を上の方に。
    // 印は縦の線と、上の端の下向きの三角。つかんでいる印は光る
    {
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.06f));
        const auto& markers = model.getStretchMarkers();
        const int count = (int) markers.size();
        for (int k = 0; k < count; ++k)   // 最後の印のうしろはいつも 1 倍
        {
            const float rate = model.stretchRate(k);
            if (std::abs(rate - 1.0f) < 0.005f)
                continue;
            const float x0 = toX(k == 0 ? 0.0f : markers[(size_t) k - 1].source);
            const float x1 = toX(markers[(size_t) k].source);
            const auto tint = rate > 1.0f ? palette::modulation : palette::textDim();
            g.setColour(tint.withAlpha(0.08f));
            g.fillRect(juce::Rectangle<float>(x0, waveTop, x1 - x0, (float) area.getBottom() - waveTop));
            if (x1 - x0 >= 44.0f)   // 区間に入らないときは書かない
            {
                g.setColour(tint.withAlpha(0.9f));
                g.drawText("x" + juce::String(rate, 2), juce::Rectangle<float>(x0, waveTop + 44.0f, x1 - x0, 14.0f),
                           juce::Justification::centred, false);
            }
        }
        for (int k = 0; k < count; ++k)
        {
            const float x = (float) stretchMarkerX(k);
            g.setColour(palette::modulation.withAlpha(0.85f));
            g.drawVerticalLine(juce::roundToInt(x), waveTop, (float) area.getBottom());
            juce::Path head;
            head.addTriangle(x - 5.0f, waveTop, x + 5.0f, waveTop, x, waveTop + 8.0f);
            if (k == draggedMarker)
                skin::fillGlow(g, head, palette::modulation, 5.0f);
            else
                g.fillPath(head);
        }
    }

    // 選んだ範囲：白い薄い面と、両端の細い線
    if (hasSelection())
    {
        const float x0 = toX(selectionStart), x1 = toX(selectionEnd);
        g.setColour(juce::Colours::white.withAlpha(0.07f));
        g.fillRect(juce::Rectangle<float>(x0, waveTop, x1 - x0, (float) area.getBottom() - waveTop));
        g.setColour(juce::Colours::white.withAlpha(0.6f));
        g.drawVerticalLine(juce::roundToInt(x0), waveTop, (float) area.getBottom());
        g.drawVerticalLine(juce::roundToInt(x1), waveTop, (float) area.getBottom());
    }

    if (searchLabelX >= 0.0f)
    {
        const auto tag = juce::Rectangle<float>(searchLabelX + 3.0f, waveTop + 24.0f, 50.0f, 14.0f);
        g.setColour(palette::well().withAlpha(0.85f));
        g.fillRoundedRectangle(tag, 3.0f);
        g.setColour(palette::modulation);
        g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
        g.drawText("SEARCH", tag, juce::Justification::centred);
    }

    // 区切りと番号の札
    if (!model.isWhole())
    {
        g.setFont(uiFont(10.5f, true));
        for (int i = 0; i < model.size(); ++i)
        {
            const float x = toX(model.region(i).start);
            const bool isSel = i == sel;
            const bool hot = i > 0 && (i == hoveredBoundary || (drag == Drag::boundary && i == draggedBoundary));
            g.setColour(isSel ? palette::accent : palette::text.withAlpha(0.35f));
            g.drawVerticalLine(juce::roundToInt(x), waveTop, (float) area.getBottom());
            if (hot)
            {
                // つかめる区切り：線を太く光らせる（ドラッグで動かす、ダブルクリック・右クリックで消す）
                juce::Path line;
                line.addRectangle(x - 1.0f, waveTop, 2.0f, (float) area.getBottom() - waveTop);
                skin::fillGlow(g, line, palette::modulation, 6.0f);
            }
            const auto tag = juce::Rectangle<float>(x, waveTop + 4.0f, 22.0f, 16.0f);
            if (hot && ! isSel)
            {
                g.setColour(palette::modulation.withAlpha(0.55f));
                g.fillRoundedRectangle(tag, 3.0f);
            }
            else if (isSel)
            {
                juce::Path tagShape;
                tagShape.addRoundedRectangle(tag, 3.0f);
                skin::fillGlow(g, tagShape, palette::accent, 6.0f);
            }
            else
            {
                g.setColour(i == hoveredSlice ? skin::hoverLift(palette::raised) : palette::raised);
                g.fillRoundedRectangle(tag, 3.0f);
            }
            g.setColour(isSel ? juce::Colours::white : palette::text);
            g.drawText(juce::String(i + 1), tag, juce::Justification::centred);
        }
    }

    // 開始位置のカーソルの帯：各リージョンの開始位置に ▼。選んでいるものは紫で、波形の上まで点線を引く
    g.setColour(palette::well().brighter(0.08f));
    g.fillRect(lane);
    g.setColour(palette::outline);
    g.drawHorizontalLine(juce::roundToInt(lane.getBottom()), lane.getX(), lane.getRight());
    for (int i = 0; i < model.size(); ++i)
    {
        const bool isSel = i == sel;
        const float x = toX(model.region(i).playStart);
        juce::Path marker;
        const float w = isSel ? 6.0f : 4.0f;
        marker.addTriangle(x - w, lane.getY() + 3.0f, x + w, lane.getY() + 3.0f, x, lane.getBottom() - 2.0f);
        if (isSel)
            skin::fillGlow(g, marker, palette::accent.brighter(0.4f), 5.0f);
        else
        {
            g.setColour(palette::textDim());
            g.fillPath(marker);
        }
        g.setColour(isSel ? palette::accent.brighter(0.4f) : palette::textDim());
        if (isSel && x >= (float) area.getX() && x <= (float) area.getRight())   // 拡大して外に出たときは描かない（文字の切れ端が残る）
        {
            juce::Path line, dashed;
            line.startNewSubPath(x, lane.getBottom());
            line.lineTo(x, (float) area.getBottom());
            const float dashes[] = { 4.0f, 3.0f };
            juce::PathStrokeType(1.2f).createDashedStroke(dashed, line, dashes, 2);
            g.fillPath(dashed);
            g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
            g.drawText("START", juce::Rectangle<float>(x + 8.0f, lane.getY(), 48.0f, lane.getHeight()),
                       juce::Justification::centredLeft);
        }
    }

    // 拡大しているとき：下の端に、全体のどこを見ているかを細い帯で出す
    if (viewLength < 0.999f)
    {
        const auto track = juce::Rectangle<float>((float) area.getX() + 4.0f, (float) area.getBottom() - 6.0f,
                                                  (float) area.getWidth() - 8.0f, 3.0f);
        g.setColour(palette::outline.brighter(0.2f));
        g.fillRect(track);
        g.setColour(palette::line.withAlpha(0.7f));
        g.fillRect(track.withX(track.getX() + viewStart * track.getWidth()).withWidth(juce::jmax(4.0f, viewLength * track.getWidth())));
    }
}

void WaveformView::resized()
{
    using namespace layout;
    sourceLabel.setBounds(getTitleRow().withTrimmedLeft(160));

    // 下の段：LAYER の STAGE と同じ決まり。ドロップダウンとボタンは 1 本の線にそろえ、名前はその下に
    // つまみの名前と同じ形で書く。ひとまとまり（captionedH）をつまみの段の上下の真ん中に置く
    auto bar = getContentBounds().removeFromBottom(knobH);
    const auto controlLine = bar.withSizeKeepingCentre(bar.getWidth(), captionedH).withHeight(row);
    const auto captionLine = controlLine.translated(0, row + space).withHeight(label);
    const auto place = [&](juce::Component& c, int x, int width) { c.setBounds(controlLine.withX(x).withWidth(width)); };

    auto method = bar.removeFromLeft(144);
    place(sliceMethod, method.getX(), method.getWidth());
    sliceByLabel.setBounds(captionLine.withX(method.getX()).withWidth(method.getWidth()));
    bar.removeFromLeft(space);
    sensitivity->setBounds(bar.removeFromLeft(knobW));
    bar.removeFromLeft(space);
    place(resliceButton, bar.getX(), 96);
    bar.removeFromLeft(96);

    // 右端：ループ候補を送る ◀ 番号 ▶（04 §3.2.5.1）と、全スライスを自動に戻すボタン
    auto stepper = bar.removeFromRight(row + 96 + row);
    loopLabel.setBounds(captionLine.withX(stepper.getX()).withWidth(stepper.getWidth()));
    stepper = controlLine.withX(stepper.getX()).withWidth(stepper.getWidth());
    prevLoop.setBounds(stepper.removeFromLeft(row));
    nextLoop.setBounds(stepper.removeFromRight(row));
    candidateLabel.setBounds(stepper);
    bar.removeFromRight(space);
    place(autoLoopButton, bar.getRight() - 120, 120);
    bar.removeFromRight(120 + space);
    loopFade->setBounds(bar.removeFromRight(knobW));   // ループのクロスフェード（AUTO LOOP ALL の左）
    bar.removeFromRight(space);
    // 周期の数（FADE の左）。ドロップダウンは線にそろえ、名前はその下
    const auto cycles = bar.removeFromRight(72);
    place(cycleGroup, cycles.getX(), cycles.getWidth());
    cycleLabel.setBounds(captionLine.withX(cycles.getX()).withWidth(cycles.getWidth()));
}

void WaveformView::mouseDown(const juce::MouseEvent& e)
{
    if (!waveBounds().contains(e.getPosition()))
        return;
    // ミドルクリック＋ドラッグ：左右にスクロールする（ほかの操作はしない）
    if (e.mods.isMiddleButtonDown())
    {
        drag = Drag::scroll;
        scrollStartView = viewStart;
        setMouseCursor(juce::MouseCursor::DraggingHandCursor);
        return;
    }
    const float t = toTime(e.x);
    const int before = model.getSelected();
    pressedOnWave = false;

    // 右クリック：伸び縮みの印のメニュー（D-076）。
    // Mac の Ctrl ＋クリックも isPopupMenu になるが、Ctrl ＋ドラッグは探す範囲（D-067）に使うので右ボタンだけ見る
    if (e.mods.isRightButtonDown())
    {
        if (cursorLane().contains(e.getPosition()))
            return;
        auto menu = stretchMenu(e.x, e.y);
        if (menu.getNumItems() > 0)
            menu.showMenuAsync(menuAtMouse(*this), [safe = juce::Component::SafePointer<WaveformView>(this), x = e.x, y = e.y](int result) {
                if (safe != nullptr && result > 0)
                    safe->runStretchMenu(x, result, y);
            });
        return;
    }

    // ループ候補の印をクリック：その候補を使う
    if (const int k = candidateAt(e.getPosition()); k >= 0)
    {
        model.useCandidate(before, k, k == 0 ? SliceSettings::loopAuto : SliceSettings::loopManual);
        refresh();
        if (onRegionEdited)
            onRegionEdited();
        return;
    }

    drag = hitTest(e.getPosition());
    const int marker = drag == Drag::none && ! e.mods.isCtrlDown() ? stretchMarkerAt(e.getPosition()) : -1;

    if (marker >= 0)
    {
        // 伸び縮みの印をつかむ（D-076）：左右にドラッグして、範囲の側の区間を伸び縮みさせ、ほかを押す（引く）。
        // スライスの選択は変えない（印はスライスと関係しない）。表示の長さはつかんだときのものに止める
        frozenLength = model.stretchedLength();
        drag = Drag::stretchMarker;
        draggedMarker = marker;
        draggedSegment = model.stretchSegmentFor(marker);
        pushLeft = draggedSegment > marker;
        grabX = e.x;
        grabDuration = draggedSegment >= 0 ? model.segmentDuration(draggedSegment)
                                           : model.getStretchMarkers()[(size_t) marker].source;
        leftShift = 0.0f;
        markerMoved = false;
        clearSelection();
    }
    else if (const int boundary = drag == Drag::none ? boundaryAtPoint(e.getPosition()) : -1; boundary >= 0)
    {
        // スライスの区切りの線をつかむ（04 §3.2.4。M1）：前のスライスの終わりとこのスライスの始まりを一緒に動かす
        drag = Drag::boundary;
        draggedBoundary = boundary;
        model.select(boundary);
        clearSelection();
    }
    else if (drag == Drag::playStart)
    {
        model.select(model.regionAt(t));
        model.setPlayStart(model.getSelected(), t);
    }
    else if (drag == Drag::none)
    {
        model.select(model.regionAt(t));
        // 横に動いたら範囲の選択を始める。動かさずに離したら範囲を消す（D-076）
        pressedOnWave = true;
        pressTime = t;
    }

    if (model.getSelected() != before)
    {
        // 範囲は前のスライスのものなので消す
        clearSelection();
        setLayerName(layerName);
        if (onSliceSelected)
            onSliceSelected(model.getSelected());
    }
    if (drag != Drag::none && onRegionEdited)
        onRegionEdited();
    updateCandidateLabel();
    repaint();
}

void WaveformView::mouseDrag(const juce::MouseEvent& e)
{
    if (drag == Drag::scroll)
    {
        // 波形をつかんで動かす向き：右へドラッグすると、前（左）の部分が見える
        const float width = (float) waveBounds().reduced(layout::space, 0).getWidth();
        setView(scrollStartView - (float) e.getDistanceFromDragStartX() / width * viewLength, viewLength);
        return;
    }
    const float t = toTime(e.x);
    const int i = model.getSelected();
    const auto& s = model.region(i).settings;
    if (pressedOnWave && drag == Drag::none && std::abs(e.getDistanceFromDragStartX()) >= layout::dragStart)
        drag = Drag::select;
    if (drag == Drag::select)
    {
        setSelection(pressTime, t);
        return;
    }
    if (drag == Drag::boundary)
    {
        if (std::abs(e.getDistanceFromDragStartX()) < layout::dragStart)
            return;
        model.moveBoundary(draggedBoundary, t);
        // 自動のループは、スライスの範囲が変わったら選び直す（04 §3.2.5）
        for (const int k : { draggedBoundary - 1, draggedBoundary })
            if (model.region(k).settings.loop == SliceSettings::loopAuto && model.region(k).settings.hasSearchRange())
                model.useCandidate(k, 0, SliceSettings::loopAuto);
        refresh();
        if (onRegionEdited)
            onRegionEdited();
        return;
    }
    if (drag == Drag::stretchMarker)
    {
        // 動いた量（表示の時間）だけ、つかんだ区間を伸び縮みさせる。印はカーソルについてくる。倍率の下限はモデルが押さえる。
        // 小さな動き（クリックの手ぶれ）では動かさない
        if (! markerMoved && std::abs(e.getDistanceFromDragStartX()) < layout::dragStart)
            return;
        markerMoved = true;
        const float width = (float) waveBounds().reduced(layout::space, 0).getWidth();
        const float moved = (float) (e.x - grabX) / juce::jmax(1.0f, width) * viewLength * frozenLength;
        if (draggedSegment < 0)
            model.moveLoneStretchMarker(grabDuration + moved);   // 印が 1 つ：印が動くだけ
        else if (pushLeft)
        {
            // 左へ動かすと右の区間（範囲）が伸び、前は左へ押される
            model.setSegmentDuration(draggedSegment, grabDuration - moved);
            leftShift = model.segmentDuration(draggedSegment) - grabDuration;
        }
        else
            model.setSegmentDuration(draggedSegment, grabDuration + moved);
        stretchChanged();
        return;
    }
    switch (drag)
    {
        case Drag::playStart: model.setPlayStart(i, t); break;
        case Drag::searchNew: dragCurrent = t; repaint(); return;
        case Drag::loopStart: model.setLoop(i, t, s.loopEnd); break;
        case Drag::loopEnd:   model.setLoop(i, s.loopStart, t); break;
        case Drag::loopFade:
        {
            // フェードの始まりを動かす：F ＝（ループの終わり − 位置）÷ ループの長さ。入ってくる側は開始の手前を読むので、
            // 素材の頭からループの開始までを超えない（05 §3.5）
            auto& settings = model.region(i).settings;
            const float length = juce::jmax(1e-6f, settings.loopEnd - settings.loopStart);
            const float limit = juce::jmin(1.0f, settings.loopStart / length);
            settings.loopFade = juce::jlimit(0.0f, limit, (settings.loopEnd - t) / length);
            loopFade->getSlider().setValue(100.0 * settings.loopFade, juce::dontSendNotification);
            break;
        }
        case Drag::scroll:
        case Drag::select:
        case Drag::stretchMarker:
        case Drag::none:      return;
    }
    if (onRegionEdited)
        onRegionEdited();
    updateCandidateLabel();
    repaint();
}

void WaveformView::mouseUp(const juce::MouseEvent&)
{
    if (drag == Drag::searchNew)
    {
        drag = Drag::none;
        setSearchRange(dragAnchor, dragCurrent);
        return;
    }
    if (drag == Drag::scroll)
        setMouseCursor(juce::MouseCursor::NormalCursor);
    if (pressedOnWave && drag == Drag::none)
        clearSelection();   // 動かさずに離した：クリック（スライスを選ぶだけ）
    pressedOnWave = false;
    const bool wasMarker = drag == Drag::stretchMarker;
    draggedMarker = -1;
    drag = Drag::none;
    if (wasMarker)
    {
        stretchChanged();   // 新しい長さで収め直し、つかんでいる間の光を消す
    }
}

// ---- 再生方式に合わせて重ねるもの（⑦、設計書 2026-12-12-playback-rework-design.md §1-7） ----
void WaveformView::setPlaybackOverlay(PlaybackOverlay o)
{
    if (o == overlay)
        return;
    overlay = std::move(o);
    repaint();
}

// 素材の波形（D-109、2026-12-13 の指摘「今の解像度の低いやつはやめて、再生方式ごとの見え方に」）：画面の 1 列ごとに、
// その列に入る素材のサンプルの最小・最大を正負つきで描く（前は素材全体を 900 点の絶対値の山にして引き伸ばしていた）。
// 1 列が 1 サンプルより細かくなるまで拡大したら、サンプルを結ぶ線（4 点のエルミート）と、サンプルの点を描く。
// PSOLA・Resynth では、方式の情報（周期の位置・倍音）が主役なので波形を薄くする
void WaveformView::paintWave(juce::Graphics& g, juce::Rectangle<int> area, float, float midY, float half, const Region& region)
{
    const auto& w = *waveSource;
    const double n = (double) w.numSamples();
    if (n <= 0.0)
        return;
    const bool dim = overlay.mode == PlaybackOverlay::psola || overlay.mode == PlaybackOverlay::resynth;
    const auto inColour = palette::line.brighter(0.15f).withAlpha(dim ? 0.45f : 1.0f);
    const auto outColour = palette::line.withAlpha(dim ? 0.25f : 0.55f);
    const float scale = half * 0.95f / juce::jmax(0.05f, w.peak());
    const int x0 = area.getX(), x1 = area.getRight();
    // 1 列あたりのサンプル数は欄全体の平均で測る（端の列は表示の範囲の外で位置が端にそろえられ、0 になる）
    const double samplesPerColumn = (toTime(x1) - toTime(x0)) * n / juce::jmax(1, x1 - x0);
    const auto inside = [&](double s) { return model.isWhole() || (s >= region.start * n && s < region.end * n); };
    if (std::abs(samplesPerColumn) < 1.0)
    {
        // サンプルが見えるほど拡大：線と点
        juce::Path in, out;
        bool startedIn = false, startedOut = false;
        for (int x = x0; x <= x1; ++x)
        {
            const double s = toTime(x) * n;
            const float y = midY - w.valueAt(s) * scale;
            auto& path = inside(s) ? in : out;
            bool& started = inside(s) ? startedIn : startedOut;
            if (! started)
                path.startNewSubPath((float) x, y), started = true;
            else
                path.lineTo((float) x, y);
        }
        g.setColour(inColour);
        g.strokePath(in, juce::PathStrokeType(1.2f));
        g.setColour(outColour);
        g.strokePath(out, juce::PathStrokeType(1.0f));
        if (std::abs(samplesPerColumn) < 0.2)
        {
            const double first = std::ceil(toTime(x0) * n), last = toTime(x1) * n;
            g.setColour(inColour);
            for (double s = first; s <= last; s += 1.0)
            {
                const float x = toX((float) (s / n)), y = midY - w.valueAt(s) * scale;
                g.fillEllipse(x - 1.5f, y - 1.5f, 3.0f, 3.0f);
            }
        }
        return;
    }
    // 2 層で描く（DAW の波形と同じ考え方）：後ろに外形（列のまわり ±envelopeHalf サンプル。声の 1 周期より広く取り、
    // 1 列が 1 周期より短い拡大でも面として見える）を薄く、上に列ごとの正確な最小・最大（前後の列と 1 サンプル重ねて線をつなぐ）
    constexpr double envelopeHalf = 160.0;
    juce::RectangleList<float> envIn, envOut, ins, outs;
    ins.ensureStorageAllocated(x1 - x0);
    envIn.ensureStorageAllocated(x1 - x0);
    for (int x = x0; x < x1; ++x)
    {
        const double a = juce::jmin(toTime(x), toTime(x + 1)) * n, b = juce::jmax(toTime(x), toTime(x + 1)) * n;
        float lo = 0.0f, hi = 0.0f, elo = 0.0f, ehi = 0.0f;
        w.query(a - 1.0, b + 1.0, 1, &lo, &hi);
        w.query(a - envelopeHalf, b + envelopeHalf, 1, &elo, &ehi);
        const bool in = inside(a);
        const float top = midY - hi * scale, bottomY = midY - lo * scale;
        (in ? ins : outs).addWithoutMerging({ (float) x, top, 1.0f, juce::jmax(1.0f, bottomY - top) });
        const float etop = midY - ehi * scale, ebottom = midY - elo * scale;
        (in ? envIn : envOut).addWithoutMerging({ (float) x, etop, 1.0f, juce::jmax(1.0f, ebottom - etop) });
    }
    g.setColour(inColour.withMultipliedAlpha(0.35f));
    g.fillRectList(envIn);
    g.setColour(outColour.withMultipliedAlpha(0.35f));
    g.fillRectList(envOut);
    g.setColour(inColour);
    g.fillRectList(ins);
    g.setColour(outColour);
    g.fillRectList(outs);
}

// Resynth の倍音の動き（D-109。Alchemy の Additive の表示・Harmor の再合成の画面に学んだ）：横が時間、縦が周波数（60 Hz〜12 kHz の対数）、
// 明るさが倍音の大きさ（一番大きい倍音から −60 dB まで）。表示の範囲・大きさが変わったときだけ画像を作り直す
void WaveformView::paintHarmonics(juce::Graphics& g, juce::Rectangle<int> area, float waveTop)
{
    const auto& m = *overlay.harmonics;
    const int width = area.getWidth(), height = (int) ((float) area.getBottom() - waveTop);
    if (width <= 0 || height <= 0 || m.frames() == 0 || waveSource == nullptr)
        return;
    const HarmonicImageKey key { &m, viewStart, viewLength, model.stretchedLength(), width, height };
    if (! (key == harmonicImageKey) || ! harmonicImage.isValid())
    {
        harmonicImageKey = key;
        harmonicImage = juce::Image(juce::Image::ARGB, width, height, true);
        float maxAmp = 1e-9f;
        for (float a : m.amp)
            maxAmp = juce::jmax(maxAmp, a);
        const double n = (double) m.numSamples;
        const double lowHz = 60.0, highHz = 12000.0, span = std::log(highHz / lowHz);
        const auto colour = palette::modulation;
        juce::Image::BitmapData bits(harmonicImage, juce::Image::BitmapData::writeOnly);
        for (int x = 0; x < width; ++x)
        {
            const double s = toTime(area.getX() + x) * n;
            double alpha = 0.0;
            int frame = m.frameFor(s, alpha);
            if (alpha >= 0.5 && frame + 1 < m.frames())
                ++frame;
            if (frame < 0 || frame >= m.frames() || m.f0[(size_t) frame] <= 0.0f)
                continue;
            const float hz = m.f0[(size_t) frame];
            const int count = m.count(frame);
            const float* amp = m.amp.data() + m.first[(size_t) frame];
            for (int k = 1; k <= count; ++k)
            {
                const double f = (double) hz * k;
                if (f < lowHz || f > highHz)
                    continue;
                const float db = 20.0f * std::log10(juce::jmax(1e-9f, amp[k - 1] / maxAmp));
                const float level = juce::jlimit(0.0f, 1.0f, (db + 60.0f) / 60.0f);
                if (level <= 0.0f)
                    continue;
                const int y = height - 1 - (int) std::lround(std::log(f / lowHz) / span * (height - 1));
                for (int dy = -1; dy <= 1; ++dy)
                    if (y + dy >= 0 && y + dy < height)
                    {
                        const float a = level * (dy == 0 ? 0.9f : 0.35f);
                        const auto old = bits.getPixelColour(x, y + dy);
                        bits.setPixelColour(x, y + dy, colour.withAlpha(juce::jmax(old.getFloatAlpha(), a)));
                    }
            }
        }
    }
    g.drawImageAt(harmonicImage, area.getX(), (int) waveTop);
}

void WaveformView::paintOverlay(juce::Graphics& g, juce::Rectangle<int> area, float waveTop, float midY, float half)
{
    const float bottom = (float) area.getBottom();
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.08f));
    const auto caption = [&](const juce::String& text, juce::Colour c) {
        g.setColour(c);
        g.drawText(text, juce::Rectangle<float>((float) area.getRight() - 160.0f, waveTop + 4.0f, 152.0f, 14.0f),
                   juce::Justification::centredRight, false);
    };
    switch (overlay.mode)
    {
        case PlaybackOverlay::psola:
        {
            // 周期の位置：波形の上下に細い線（間が 3 px より狭いときは描かない。拡大すると出る）
            const auto& m = overlay.marks;
            if (m.size() >= 2)
            {
                float lastX = -1e9f;
                g.setColour(palette::modulation.withAlpha(0.22f));
                for (float t : m)
                {
                    const float x = toX(t);
                    if (x < (float) area.getX() || x > (float) area.getRight() || x - lastX < 3.0f)
                        continue;
                    g.drawVerticalLine(juce::roundToInt(x), midY - half, midY + half);
                    lastX = x;
                }
            }
            // ピッチの線：50〜1000 Hz を対数で、波形の欄の下から上へ
            const auto yOf = [&](float hz) {
                const float k = (float) (std::log(hz / 50.0) / std::log(20.0));
                return bottom - 6.0f - juce::jlimit(0.0f, 1.0f, k) * (bottom - waveTop - 12.0f);
            };
            juce::Path line;
            bool drawing = false;
            for (size_t i = 0; i < overlay.pitchHz.size(); ++i)
            {
                const float hz = overlay.pitchHz[i];
                if (hz <= 0.0f)
                {
                    drawing = false;
                    continue;
                }
                const float x = toX((float) i * overlay.frameStep), y = yOf(hz);
                if (drawing)
                    line.lineTo(x, y);
                else
                    line.startNewSubPath(x, y);
                drawing = true;
            }
            skin::strokeGlow(g, line, palette::accent.withAlpha(0.9f), 1.2f);
            caption("PSOLA  PITCH MARKS", palette::modulation.withAlpha(0.8f));
            break;
        }
        case PlaybackOverlay::resynth:
            caption(overlay.harmonics != nullptr ? "RESYNTH  HARMONICS" : "RESYNTH  ANALYZING", palette::modulation.withAlpha(0.8f));
            break;
        case PlaybackOverlay::stretch:
            caption("TIME STRETCH", palette::textDim());
            break;
        case PlaybackOverlay::wavetable:
        {
            // フレームの区切り（点線）
            const float dashes[] = { 2.0f, 3.0f };
            g.setColour(palette::textDim().withAlpha(0.35f));
            float lastX = -1e9f;
            for (float t : overlay.frames)
            {
                const float x = toX(t);
                if (x - lastX < 4.0f || x < (float) area.getX() || x > (float) area.getRight())
                    continue;
                juce::Path edge, dashed;
                edge.startNewSubPath(x, waveTop);
                edge.lineTo(x, bottom);
                juce::PathStrokeType(1.0f).createDashedStroke(dashed, edge, dashes, 2);
                g.fillPath(dashed);
                lastX = x;
            }
            caption(overlay.frames.empty() ? "WAVETABLE  NO FRAMES" : "WAVETABLE  " + juce::String((int) overlay.frames.size()) + " FRAMES",
                    palette::textDim());
            break;
        }
        case PlaybackOverlay::grain:
        {
            // SPRAY の範囲：START のカーソルのまわりの帯（粒は再生位置のまわりのこの幅から読む）
            const auto& r = model.region(model.getSelected());
            const float x = toX(r.playStart);
            const float w = juce::jmax(1.0f, toX(r.playStart + overlay.spray) - x);
            g.setColour(palette::modulation.withAlpha(0.12f));
            g.fillRect(juce::Rectangle<float>(x - w, waveTop, 2.0f * w, bottom - waveTop));
            caption("GRAIN  SPRAY", palette::modulation.withAlpha(0.8f));
            break;
        }
        case PlaybackOverlay::grainZone:
        {
            // GRAIN の PERIOD のゾーン：粒を取る範囲の帯と、両端の線（GRAIN IN・OUT）
            if (overlay.zoneEnd > overlay.zoneStart)
            {
                const float x0 = toX(overlay.zoneStart), x1 = toX(overlay.zoneEnd);
                g.setColour(palette::modulation.withAlpha(0.12f));
                g.fillRect(juce::Rectangle<float>(x0, waveTop, juce::jmax(1.0f, x1 - x0), bottom - waveTop));
                g.setColour(palette::modulation.withAlpha(0.7f));
                g.drawVerticalLine(juce::roundToInt(x0), waveTop, bottom);
                g.drawVerticalLine(juce::roundToInt(x1), waveTop, bottom);
            }
            caption(overlay.zoneEnd <= overlay.zoneStart ? "GRAIN ZONE  NO VOICED PERIODS"
                    : overlay.zoneAuto                  ? "GRAIN ZONE  AUTO (Set Grain Zone on a selection)"
                                                        : "GRAIN ZONE",
                    palette::modulation.withAlpha(0.8f));
            break;
        }
        case PlaybackOverlay::none:
            break;
    }
}

// ---- 伸び縮みの印（D-076。設計書 2026-12-09-stretch-push-design.md） ----
void WaveformView::setSelection(float a, float b)
{
    selectionStart = juce::jlimit(0.0f, 1.0f, juce::jmin(a, b));
    selectionEnd = juce::jlimit(0.0f, 1.0f, juce::jmax(a, b));
    repaint(waveBounds());
}

void WaveformView::clearSelection()
{
    if (! hasSelection())
        return;
    selectionStart = selectionEnd = 0.0f;
    repaint(waveBounds());
}

juce::PopupMenu WaveformView::stretchMenu(int x, int pointY)
{
    const auto id = [](StretchMenuItem item) { return (int) item; };
    juce::PopupMenu menu;
    const float t = toTime(x);
    const int y = cursorLane().getBottom() + 20;   // 印の線の上の高さ（x だけで判断する）
    // ループを探す（D-067）：普通に選んだ範囲の中から候補を探す（2026-12-12 の指摘「SEARCH は普通の範囲選択と独立させない。
    // 選択範囲を指定し、コンテキストメニューから実行する」）
    const bool inSelection = hasSelection() && t >= selectionStart && t <= selectionEnd;
    menu.addItem(id(StretchMenuItem::findLoop), "Find Loop in Selection", inSelection);
    // GRAIN の PERIOD のゾーン（2026-12-12 夜の指摘「選択範囲に GRAIN ゾーンを作り、その中を範囲に」）
    menu.addItem(id(StretchMenuItem::setGrainZone), "Set Grain Zone", inSelection);
    if (model.hasGrainZone())
        menu.addItem(id(StretchMenuItem::clearGrainZone), "Clear Grain Zone (auto)");
    menu.addSeparator();
    if (stretchMarkerAt({ x, y }) >= 0)
        menu.addItem(id(StretchMenuItem::removeMarker), "Remove Stretch Marker");
    else if (hasSelection() && t >= selectionStart && t <= selectionEnd)
        menu.addItem(id(StretchMenuItem::addMarkers), "Add Stretch Markers");
    else   // その位置に 1 つ（素材の端やほかの印に近すぎると付かないので灰色）
        menu.addItem(id(StretchMenuItem::addMarker), "Add Stretch Marker", model.canAddStretchMarker(t));
    // スライスの区切りを手で足す・消す（04 §3.2.1「手で分ける」。M1）
    menu.addSeparator();
    if (boundaryForMenu(x, pointY) >= 0)   // 線の近くか、番号の札の上（2026-12-13 の指摘「SLICE マーカーの削除」）
        menu.addItem(id(StretchMenuItem::removeSlice), "Remove Slice Boundary");
    else
        menu.addItem(id(StretchMenuItem::addSlice), "Add Slice Here", model.size() < SampleModel::maxSlices);
    menu.addSeparator();
    menu.addItem(id(StretchMenuItem::cropSample), "Crop Sample...", cropAvailable);
    return menu;
}

void WaveformView::runStretchMenu(int x, int result, int pointY)
{
    const float t = toTime(x);
    if ((StretchMenuItem) result == StretchMenuItem::cropSample)
    {
        if (onCropRequested)
            onCropRequested();
        return;
    }
    if ((StretchMenuItem) result == StretchMenuItem::addSlice || (StretchMenuItem) result == StretchMenuItem::removeSlice)
    {
        const bool changed = (StretchMenuItem) result == StretchMenuItem::addSlice ? model.addSplit(t)
                                                                                   : model.removeBoundary(boundaryForMenu(x, pointY));
        if (changed)
        {
            sliceMethod.setSelectedItemIndex(model.getMethod(), juce::dontSendNotification);
            clearSelection();
            refresh();
            if (onSliceSelected)
                onSliceSelected(model.getSelected());
        }
        return;
    }
    if ((StretchMenuItem) result == StretchMenuItem::findLoop)
    {
        if (hasSelection())
        {
            // 範囲の真ん中のスライスで探す（範囲はそのスライスの中に収める）
            model.select(model.regionAt((selectionStart + selectionEnd) * 0.5f));
            setSearchRange(selectionStart, selectionEnd);
            clearSelection();
            if (onSliceSelected)
                onSliceSelected(model.getSelected());
        }
        return;
    }
    switch ((StretchMenuItem) result)
    {
        case StretchMenuItem::setGrainZone:
            model.setGrainZone(selectionStart, selectionEnd);   // 範囲は toTime で素材の割合になっている
            clearSelection();
            break;
        case StretchMenuItem::clearGrainZone:
            model.clearGrainZone();
            break;
        case StretchMenuItem::addMarkers:
            model.addStretchMarkers(selectionStart, selectionEnd);
            clearSelection();
            break;
        case StretchMenuItem::addMarker:
            model.addStretchMarker(t);
            break;
        case StretchMenuItem::removeMarker:
            if (const int hit = stretchMarkerAt({ x, cursorLane().getBottom() + 20 }); hit >= 0)
            {
                model.removeStretchMarker(hit);
                // ドラッグの途中で消したら、つかむのをやめる（番号がずれて別の印を動かさないように）
                drag = Drag::none;
                draggedMarker = -1;
            }
            break;
    }
    stretchChanged();
}

int WaveformView::stretchMarkerX(int index) const
{
    const auto& list = model.getStretchMarkers();
    if (index < 0 || index >= (int) list.size())
        return -1;
    return juce::roundToInt(viewX(list[(size_t) index].position));
}

int WaveformView::stretchMarkerAt(juce::Point<int> p) const
{
    // 上のカーソルの帯の下から、波形の欄の下まで。一番近い印
    const auto area = waveBounds();
    if (p.y <= cursorLane().getBottom() || p.y >= area.getBottom() || ! area.contains(p))
        return -1;
    int best = -1, bestDistance = 6;
    for (int k = 0; k < (int) model.getStretchMarkers().size(); ++k)
        if (const int d = std::abs(p.x - stretchMarkerX(k)); d < bestDistance)
        {
            best = k;
            bestDistance = d;
        }
    return best;
}

void WaveformView::rescaleView()
{
    // 拡大していたら、画面の上の同じ所に同じ時間が見えるようにする（左へ押していたら、そのずれも入れる）
    const float length = juce::jmax(0.001f, model.stretchedLength());
    const float start = (viewStart * fittedLength + leftShift) / length;
    const float span = viewLength * fittedLength / length;
    fittedLength = length;
    leftShift = 0.0f;
    if (viewLength < 0.999f)
        setView(start, span);
}


void WaveformView::stretchChanged()
{
    // 印をドラッグしている間は目盛りを止める（displayLength）。離したとき・印を付けた・消したときに収め直す
    if (drag != Drag::stretchMarker)
        rescaleView();
    setLayerName(layerName);   // 見出しの length x の表示
    repaint();
    if (onRegionEdited)
        onRegionEdited();
}

void WaveformView::setSearchRange(float a, float b)
{
    model.setSearchRange(model.getSelected(), a, b);
    refresh();
    if (onRegionEdited)
        onRegionEdited();
}

void WaveformView::mouseMove(const juce::MouseEvent& e)
{
    setHoveredSlice(sliceAt(e.getPosition()));
    // 区切りの線か札の上なら、その区切りを光らせる（つかめる・ダブルクリックで消せることを見せる。2026-12-13）
    if (const int b = hitTest(e.getPosition()) == Drag::none && stretchMarkerAt(e.getPosition()) < 0 ? boundaryAtPoint(e.getPosition()) : -1;
        b != hoveredBoundary)
    {
        hoveredBoundary = b;
        repaint();   // 波形と見出しのヒント
    }
    if (candidateAt(e.getPosition()) >= 0)
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        return;
    }
    const auto hit = hitTest(e.getPosition());
    if (hit == Drag::none && (stretchMarkerAt(e.getPosition()) >= 0 || boundaryAtPoint(e.getPosition()) >= 0))
    {
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
        return;
    }
    switch (hit)
    {
        case Drag::playStart: setMouseCursor(juce::MouseCursor::PointingHandCursor); break;
        case Drag::loopStart:
        case Drag::loopFade:
        case Drag::loopEnd:   setMouseCursor(juce::MouseCursor::LeftRightResizeCursor); break;
        default:              setMouseCursor(juce::MouseCursor::NormalCursor); break;
    }
}

// ---- SlicePanel ----
SlicePanel::SlicePanel() : Panel("slice", "SLICE")
{
    setupCaption(envSetLabel, "ENV SET");
    setupCaption(endLabel, "END");
    setupCaption(loopLabel, "LOOP");
    setupCaption(noteOffLabel, "NOTE OFF");
    setupCaption(keyLabel, "KEY");
    setupCombo(envSet, { "Set A", "Set B" }, 0);
    setupCombo(loop, { "Off", "Auto", "Manual" }, 1);
    juce::StringArray keys;
    for (int n = 60; n < 124; ++n)   // スライスは最大 64（Slicing.h）
        keys.add(noteName(n));
    setupCombo(key, keys, 0);
    start = std::make_unique<Knob>("START", 0.0, 100.0, 0.0, " %", 1);
    tune = std::make_unique<Knob>("TUNE", -12.0, 12.0, 0.0, " st", 1);
    vol = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    pan = std::make_unique<Knob>("PAN", -100.0, 100.0, 0.0);

    for (juce::Component* c : { (juce::Component*) &envSetLabel, (juce::Component*) &envSet, (juce::Component*) &endLabel,
                                (juce::Component*) &end, (juce::Component*) &loopLabel, (juce::Component*) &loop,
                                (juce::Component*) &loopDir, (juce::Component*) &noteOffLabel, (juce::Component*) &noteOff,
                                (juce::Component*) &keyLabel, (juce::Component*) &key })
        addAndMakeVisible(c);
    for (auto* k : { start.get(), tune.get(), vol.get(), pan.get() })
        addAndMakeVisible(k);

    const auto edited = [this] {
        if (loading)
            return;
        store();
        if (onRegionEdited)
            onRegionEdited();
    };
    envSet.onChange = [this] {
        store();
        if (onEnvSetChanged)
            onEnvSetChanged();
    };
    loop.onChange = edited;
    key.onChange = [this] { store(); };
    end.onChange = [this](int) { store(); };
    loopDir.onChange = [edited](int) { edited(); };
    noteOff.onChange = [this](int) { store(); };
    // START：再生の開始位置（リージョンの長さに対する %）。波形の上の ▼ と同じ値（Q-419）
    start->onChange = edited;
    for (auto* k : { tune.get(), vol.get(), pan.get() })
        k->onChange = [this] { store(); };
}

void SlicePanel::showRegion(int index, Region* region, bool whole)
{
    loading = true;
    current = region;
    setTitle(whole ? juce::String("REGION") : "SLICE " + juce::String(index + 1));
    const auto& s = region->settings;
    envSet.setSelectedItemIndex(s.envSet, juce::dontSendNotification);
    loop.setSelectedItemIndex(s.loop, juce::dontSendNotification);
    key.setSelectedItemIndex(s.key, juce::dontSendNotification);
    end.setSelected(s.end);
    loopDir.setSelected(s.loopDir);
    noteOff.setSelected(s.noteOff);
    const float length = juce::jmax(0.0001f, region->end - region->start);
    start->getSlider().setValue(100.0 * (region->playStart - region->start) / length, juce::sendNotificationSync);
    tune->getSlider().setValue(s.tune, juce::sendNotificationSync);
    vol->getSlider().setValue(s.volume, juce::sendNotificationSync);
    pan->getSlider().setValue(s.pan, juce::sendNotificationSync);
    loading = false;
}

void SlicePanel::store()
{
    if (current == nullptr || loading)
        return;
    auto& s = current->settings;
    s.envSet = envSet.getSelectedItemIndex();
    s.loop = loop.getSelectedItemIndex();
    s.key = key.getSelectedItemIndex();
    s.end = end.getSelected();
    s.loopDir = loopDir.getSelected();
    s.noteOff = noteOff.getSelected();
    s.tune = (float) tune->getSlider().getValue();
    s.volume = (float) vol->getSlider().getValue();
    s.pan = (float) pan->getSlider().getValue();
    const float length = current->end - current->start;
    current->playStart = juce::jlimit(current->start, current->end - 0.001f,
                                      current->start + (float) start->getSlider().getValue() / 100.0f * length);
}

void SlicePanel::resized()
{
    using namespace layout;
    auto area = getContentBounds();
    const int labelWidth = 88;
    placeLabelled(area.removeFromTop(row), envSetLabel, envSet, labelWidth);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), endLabel, end, labelWidth);
    area.removeFromTop(space);
    auto loopRow = area.removeFromTop(row);
    loopLabel.setBounds(loopRow.removeFromLeft(labelWidth));
    loopDir.setBounds(loopRow.removeFromRight(80));
    loopRow.removeFromRight(space);
    loop.setBounds(loopRow);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), noteOffLabel, noteOff, labelWidth);
    area.removeFromTop(space);
    placeLabelled(area.removeFromTop(row), keyLabel, key, labelWidth);

    // つまみは LAYER と同じ余白：段の間を 2 × space 空け、見出しと横線、56 px の列
    area.removeFromTop(2 * space);
    soundHeading = area.removeFromTop(label);
    area.removeFromTop(space);
    placeInColumnsCentred(area.removeFromTop(knobH), { start.get(), tune.get(), vol.get(), pan.get() });
}

void SlicePanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    drawSectionHeading(g, "SOUND", soundHeading);
}

// ---- EnvGraph ----
EnvGraph::EnvGraph()
{
    setComponentID("env-graph");
}

void EnvGraph::setEnvelope(const envscale::Adsr& e)
{
    env = e;
    repaint();
}

void EnvGraph::setLocked(bool shouldLock)
{
    if (locked && !shouldLock)
        visibleMs = envscale::clampVisible(envscale::fitVisible(env)); // 外した瞬間の見え方を保つ
    locked = shouldLock;
    repaint();
}

void EnvGraph::beginEdit()
{
    frozenMs = getVisibleMs();
    editing = true;
}

void EnvGraph::endEdit()
{
    editing = false;
    repaint();
}

double EnvGraph::getVisibleMs() const
{
    if (!locked)
        return visibleMs;
    return editing ? frozenMs : envscale::fitVisible(env);
}

juce::Rectangle<float> EnvGraph::plotBounds() const
{
    return getLocalBounds().toFloat().withTrimmedBottom((float) layout::ruler);
}

void EnvGraph::zoomBy(double factor)
{
    if (locked)
    {
        setLocked(false);
        if (onLockChanged)
            onLockChanged(false);
    }
    visibleMs = envscale::clampVisible(visibleMs * factor);
    repaint();
}

EnvGraph::Geometry EnvGraph::geometry() const
{
    Geometry g;
    g.plot = plotBounds();
    g.inner = g.plot.reduced(12.0f, 14.0f);
    const double visible = getVisibleMs();
    const auto toX = [&](double t) { return g.inner.getX() + (float) (t / visible) * g.inner.getWidth(); };
    const auto yFor = [&](double level) { return g.inner.getBottom() - (float) level * g.inner.getHeight(); };
    const double hold = envscale::sustainWidth(locked, visible, env);
    const double t1 = env.attack, t2 = t1 + env.decay, t3 = t2 + hold, t4 = t3 + env.release;
    g.p = { juce::Point<float>(toX(0.0), yFor(0.0)), { toX(t1), yFor(1.0) }, { toX(t2), yFor(env.sustain) },
            { toX(t3), yFor(env.sustain) }, { toX(t4), yFor(0.0) } };
    return g;
}

namespace
{
constexpr float envHandleRadius = 3.5f, envHitRadius = 8.0f;
constexpr float minCurveWidth = 16.0f, minCurveHeight = 4.0f;   // これより小さい区間には丸を出さない（押せない・曲げても見えない）
}

std::optional<juce::Point<float>> EnvGraph::curveHandle(int segment) const
{
    const auto g = geometry();
    // 区間の始まりと終わり：ATTACK は 0→1、DECAY は 1→2、RELEASE は 3→4
    const auto a = g.p[(size_t) (segment == 2 ? 3 : segment)];
    const auto b = g.p[(size_t) (segment == 2 ? 4 : segment + 1)];
    if (b.x - a.x < minCurveWidth || std::abs(b.y - a.y) < minCurveHeight)
        return std::nullopt;
    const float y = g.inner.getBottom() - (float) envscale::segmentValue(env, segment, 0.5) * g.inner.getHeight();
    const juce::Point<float> h((a.x + b.x) * 0.5f, y);
    if (!g.plot.reduced(2.0f).contains(h))
        return std::nullopt;   // 縮尺を固定していて、区間が表示の外にある
    return h;
}

int EnvGraph::pointAt(juce::Point<float> pos) const
{
    const auto g = geometry();
    // 重なったときは後ろの点（RELEASE → サステイン → DECAY → ATTACK）を先に取る。0 ms の区間でも右の点をつかめるように
    for (int i = 4; i >= 1; --i)
        if (g.p[(size_t) i].getDistanceFrom(pos) <= envHitRadius && g.plot.contains(g.p[(size_t) i]))
            return i;
    return -1;
}

int EnvGraph::curveAt(juce::Point<float> pos) const
{
    for (int i = 0; i < envscale::numCurves; ++i)
        if (const auto h = curveHandle(i); h && h->getDistanceFrom(pos) <= envHitRadius)
            return i;
    return -1;
}

void EnvGraph::mouseDown(const juce::MouseEvent& e)
{
    dragStartMs = getVisibleMs();
    dragPoint = e.mods.isPopupMenu() ? -1 : pointAt(e.position);
    dragCurve = e.mods.isPopupMenu() || dragPoint >= 0 ? -1 : curveAt(e.position);
    if (dragCurve >= 0)
        dragStartPower = envscale::curveOf(env, dragCurve);
    if (dragPoint >= 0)
    {
        dragStartEnv = env;
        beginEdit();   // ドラッグの間は縮尺を止める（つかんだ点がカーソルから離れない）
    }
}

void EnvGraph::mouseUp(const juce::MouseEvent&)
{
    if (dragPoint >= 0)
    {
        dragPoint = -1;
        endEdit();
    }
    if (dragCurve >= 0)
    {
        dragCurve = -1;
        repaint();
    }
}

void EnvGraph::mouseDoubleClick(const juce::MouseEvent& e)
{
    // Shift ＋ダブルクリックで直線に戻す（LFO と同じ）
    if (const int i = curveAt(e.position); i >= 0 && e.mods.isShiftDown())
    {
        envscale::setCurve(env, i, 0.0);
        if (onCurveChanged)
            onCurveChanged(env);
        repaint();
    }
    dragCurve = -1;   // 2 回目の押下のあとの手ぶれで、押したときの曲がり具合を書き戻さない
}

void EnvGraph::mouseMove(const juce::MouseEvent& e)
{
    const int p = pointAt(e.position);
    const int i = p >= 0 ? -1 : curveAt(e.position);
    if (i != hoverCurve || p != hoverPoint)
    {
        hoverCurve = i;
        hoverPoint = p;
        repaint();
    }
    setMouseCursor(p >= 0 ? juce::MouseCursor::DraggingHandCursor
                          : (i >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor));
}

void EnvGraph::mouseExit(const juce::MouseEvent&)
{
    if (hoverCurve >= 0 || hoverPoint >= 0)
    {
        hoverCurve = hoverPoint = -1;
        repaint();
    }
}

void EnvGraph::mouseDrag(const juce::MouseEvent& e)
{
    if (dragPoint >= 0)
    {
        // 左右：その点の区間の時間（ATTACK・DECAY・RELEASE）。上下：サステイン（DECAY の終わりとサステインの終わり）
        const auto g = geometry();
        const double msPerPixel = getVisibleMs() / juce::jmax(1.0f, g.inner.getWidth());
        const double dt = e.getDistanceFromDragStartX() * msPerPixel;
        const double dy = -e.getDistanceFromDragStartY() / juce::jmax(1.0f, g.inner.getHeight());
        const auto clampTime = [](double ms) { return juce::jlimit(0.0, 10000.0, ms); };
        env = dragStartEnv;
        if (dragPoint == 1)
            env.attack = clampTime(dragStartEnv.attack + dt);
        else if (dragPoint == 2)
        {
            env.decay = clampTime(dragStartEnv.decay + dt);
            env.sustain = juce::jlimit(0.0, 1.0, dragStartEnv.sustain + dy);
        }
        else if (dragPoint == 3)
            env.sustain = juce::jlimit(0.0, 1.0, dragStartEnv.sustain + dy);
        else if (dragPoint == 4)
            env.release = clampTime(dragStartEnv.release + dt);
        if (onPointsChanged)
            onPointsChanged(env);
        repaint();
        return;
    }
    if (dragCurve >= 0)
    {
        // LFO の区間の丸と同じ：上へドラッグで、丸が上へ動く向きに曲げる（12 px で 1）
        const auto [from, to] = envscale::segmentLevels(env, dragCurve);
        const double amount = e.getDistanceFromDragStartY() / 12.0;
        envscale::setCurve(env, dragCurve, dragStartPower + (to >= from ? amount : -amount));
        if (onCurveChanged)
            onCurveChanged(env);
        repaint();
        return;
    }

    // 目盛りの欄を上下にドラッグして拡大縮小する（上で拡大）
    if (e.getMouseDownY() < (int) plotBounds().getBottom())
        return;
    if (locked)
    {
        setLocked(false);
        if (onLockChanged)
            onLockChanged(false);
    }
    visibleMs = envscale::clampVisible(dragStartMs * std::pow(2.0, (double) e.getDistanceFromDragStartY() / 60.0));
    repaint();
}

void EnvGraph::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    zoomBy(std::pow(2.0, -(double) wheel.deltaY * 3.0));
}

void EnvGraph::paint(juce::Graphics& g)
{
    const auto plot = plotBounds();
    skin::drawInset(g, plot, 10.0f, palette::well(), 1.0f);

    const double visible = getVisibleMs();
    const auto inner = plot.reduced(12.0f, 14.0f);
    const auto toX = [&](double t) { return inner.getX() + (float) (t / visible) * inner.getWidth(); };

    // 背景の縦線と、時間の目盛り
    // 数字が重ならないよう、目盛りの数はグラフの幅から決める（1 本あたり 48 px 以上）
    const double step = envscale::tickStep(visible, juce::jlimit(2, 10, (int) (inner.getWidth() / 48.0f)));
    const auto rulerArea = getLocalBounds().toFloat().withTop(plot.getBottom());
    g.setFont(uiFont(10.5f));
    for (int i = 0;; ++i)
    {
        const double t = step * i;
        if (t > visible + 1e-6)
            break;
        const float x = toX(t);
        g.setColour(palette::outline.withAlpha(i == 0 ? 0.9f : 0.45f));
        g.drawVerticalLine(juce::roundToInt(x), plot.getY() + 4.0f, plot.getBottom() - 4.0f);
        g.setColour(palette::textDim());
        g.drawVerticalLine(juce::roundToInt(x), rulerArea.getY() + 2.0f, rulerArea.getY() + 6.0f);
        const auto label = juce::Rectangle<float>(x - 24.0f, rulerArea.getY() + 6.0f, 48.0f, 16.0f);
        g.drawText(envscale::formatTime(t), i == 0 ? label.withX(x - 2.0f) : label,
                   i == 0 ? juce::Justification::centredLeft : juce::Justification::centred);
    }

    // ENV の形。A・D・R の区間はカーブ（D-077）なので、区間ごとに 2 px おきに値を読む
    const auto geo = geometry();
    const auto [p0, p1, p2, p3, p4] = geo.p;

    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(plot.reduced(2.0f).toNearestInt());

    juce::Path curve;
    curve.startNewSubPath(p0);
    const auto addSegment = [&](int segment, juce::Point<float> a, juce::Point<float> b) {
        const float width = b.x - a.x;
        if (std::abs(envscale::curveOf(env, segment)) < 1e-4 || width < 1.0f)
        {
            curve.lineTo(b);
            return;
        }
        // 2 px おき。表示の右の外に出たら、残りは終わりの点へ 1 本の線（とても長い区間で点を増やしすぎない）
        for (float x = a.x + 2.0f; x < b.x && x <= plot.getRight() + 2.0f; x += 2.0f)
            curve.lineTo(x, inner.getBottom() - (float) envscale::segmentValue(env, segment, (x - a.x) / width) * inner.getHeight());
        curve.lineTo(b);
    };
    addSegment(0, p0, p1);
    addSegment(1, p1, p2);
    curve.lineTo(p3);
    addSegment(2, p3, p4);
    juce::Path fill = curve;
    fill.lineTo(p0);
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(palette::line.withAlpha(0.30f), 0.0f, inner.getY(),
                                           palette::line.withAlpha(0.02f), 0.0f, inner.getBottom(), false));
    g.fillPath(fill);
    skin::strokeGlow(g, curve, palette::line, 2.0f);

    // ノートを離した位置
    juce::Path offLine;
    offLine.startNewSubPath(p3.x, plot.getY() + 6.0f);
    offLine.lineTo(p3.x, plot.getBottom() - 6.0f);
    juce::Path dashed;
    const float dashes[] = { 3.0f, 3.0f };
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, offLine, dashes, 2);
    g.setColour(palette::textDim());
    g.fillPath(dashed);
    g.setFont(uiFont(10.0f, true));
    g.drawText("NOTE OFF", juce::Rectangle<float>(p3.x + 4.0f, plot.getY() + 4.0f, 64.0f, 14.0f), juce::Justification::centredLeft);

    // 動かせる点（ドラッグで時間・サステイン）。カーソルを乗せた点・つかんだ点は大きく
    const std::array<juce::Point<float>, 4> points { p1, p2, p3, p4 };
    for (int i = 0; i < 4; ++i)
    {
        const auto p = points[(size_t) i];
        const bool hot = i + 1 == hoverPoint || i + 1 == dragPoint;
        const float r = hot ? 6.0f : 5.0f;
        g.setColour(palette::well());
        g.fillEllipse(p.x - r, p.y - r, r * 2.0f, r * 2.0f);
        juce::Path ring;
        ring.addEllipse(p.x - (r - 1.0f), p.y - (r - 1.0f), (r - 1.0f) * 2.0f, (r - 1.0f) * 2.0f);
        skin::strokeGlow(g, ring, hot ? palette::line.brighter(0.3f) : palette::line, 2.0f);
    }

    // カーブを曲げる丸（区間の真ん中。LFO と同じ小さな輪）
    for (int i = 0; i < envscale::numCurves; ++i)
        if (const auto h = curveHandle(i))
        {
            const bool hot = i == hoverCurve || i == dragCurve;
            g.setColour(palette::well());
            g.fillEllipse(h->x - envHandleRadius, h->y - envHandleRadius, envHandleRadius * 2.0f, envHandleRadius * 2.0f);
            g.setColour(hot ? palette::line : palette::textDim());
            g.drawEllipse(h->x - envHandleRadius, h->y - envHandleRadius, envHandleRadius * 2.0f, envHandleRadius * 2.0f, 1.2f);
        }

    // 縮尺の状態（右上）
    g.setColour(locked ? palette::accent.brighter(0.2f) : palette::textDim());
    g.setFont(uiFont(10.5f, true).withExtraKerningFactor(0.06f));
    g.drawText(locked ? "FIT" : envscale::formatTime(visible),
               plot.reduced(10.0f, 6.0f).removeFromTop(14.0f), juce::Justification::centredRight);
}

// ---- EnvPanel ----
EnvPanel::EnvPanel() : Panel("env", "ENV")
{
    if (demo::enabled())   // 見本のセット B（テスト・PNG。M7）
        sets[1] = { 4.0, 90.0, 0.0, 60.0 };
    a = std::make_unique<Knob>("ATTACK", 0.0, 10000.0, 12.0, " ms");
    d = std::make_unique<Knob>("DECAY", 0.0, 10000.0, 320.0, " ms");
    s = std::make_unique<Knob>("SUSTAIN", 0.0, 1.0, 0.72, "", 2);
    r = std::make_unique<Knob>("RELEASE", 0.0, 10000.0, 180.0, " ms");
    for (auto* k : { a.get(), d.get(), r.get() })   // パラメータと同じ指数の形（0 の近くが細かい。ranges::envTime）
        k->getSlider().setNormalisableRange(madizer::ranges::envTime<double>());
    for (auto* k : { a.get(), d.get(), r.get() })   // 10 ms より短いときは小数 1 桁まで出す
    {
        k->textFromValue = [](double v) { return juce::String(v, v < 10.0 ? 1 : 0) + " ms"; };
        k->updateValueText();
    }

    lockButton.raisedStyle = true;
    lockButton.setClickingTogglesState(true);
    lockButton.setTooltip("Fit the envelope to the view");
    lockButton.onClick = [this] { graph.setLocked(lockButton.getToggleState()); };
    graph.onLockChanged = [this](bool isLocked) { lockButton.setToggleState(isLocked, juce::dontSendNotification); };
    graph.onPointsChanged = [this](const envscale::Adsr& edited) {
        sets[(size_t) shownIndex()] = edited;
        loading = true;   // つまみの通知でセットを書き直さない（値は同じ）
        a->getSlider().setValue(edited.attack, juce::sendNotificationSync);
        d->getSlider().setValue(edited.decay, juce::sendNotificationSync);
        s->getSlider().setValue(edited.sustain, juce::sendNotificationSync);
        r->getSlider().setValue(edited.release, juce::sendNotificationSync);
        loading = false;
    };
    graph.onCurveChanged = [this](const envscale::Adsr& shaped) {
        auto& e = sets[(size_t) shownIndex()];
        e.attackCurve = shaped.attackCurve;
        e.decayCurve = shaped.decayCurve;
        e.releaseCurve = shaped.releaseCurve;
    };

    for (juce::Component* c : { (juce::Component*) &envIndex, (juce::Component*) &handle, (juce::Component*) &lockButton,
                                (juce::Component*) &graph })
        addAndMakeVisible(c);
    for (auto* k : { a.get(), d.get(), s.get(), r.get() })
    {
        addAndMakeVisible(k);
        k->onChange = [this] { storeKnobs(); };
        k->getSlider().onDragStart = [this] { graph.beginEdit(); };
        k->getSlider().onDragEnd = [this] { graph.endEdit(); };
    }
    envIndex.onChange = [this](int index) { selectEnv(index); };
    selectEnv(0);
    loadKnobs();
}

void EnvPanel::selectEnv(int index)
{
    // 取っ手は選んでいる ENV のもの。ENV の時間のつまみも、ほかのソースでつなげる（09 §3.4）。
    // つまみとグラフは、ENV 1 なら選んでいるスライスのセット、ENV 2〜4 ならその ENV の値を出す（M5）
    envTab = juce::jlimit(0, 3, index);
    if (envIndex.getSelected() != envTab)
        envIndex.setSelected(envTab, false);
    const auto number = juce::String(envTab + 1);
    handle.setSource("ENV " + number);
    for (auto [knob, id] : { std::pair { a.get(), "attack" }, { d.get(), "decay" }, { s.get(), "sustain" }, { r.get(), "release" } })
        knob->setModTarget("env" + number + "." + id);
    loadKnobs();
    repaint();
}

juce::var EnvPanel::saveState() const
{
    juce::Array<juce::var> list;
    for (auto& e : sets)
        list.add(juce::Array<juce::var> { e.attack, e.decay, e.sustain, e.release, e.attackCurve, e.decayCurve, e.releaseCurve });
    auto* o = new juce::DynamicObject();
    o->setProperty("sets", list);
    o->setProperty("locked", graph.isLocked());
    return juce::var(o);
}

void EnvPanel::loadState(const juce::var& state)
{
    if (auto* list = state["sets"].getArray())
        for (int i = 0; i < juce::jmin(list->size(), (int) sets.size()); ++i)
        {
            const auto& e = (*list)[i];
            // カーブ（4〜6 番目）は 2026-12-10 に足した。古い状態には無いので、あるときだけ読む
            const auto at = [&e](int k) { return k < e.size() ? (double) e[k] : 0.0; };
            sets[(size_t) i] = { at(0), at(1), at(2), at(3), at(4), at(5), at(6) };
        }
    graph.setLocked((bool) state["locked"]);
    lockButton.setToggleState(graph.isLocked(), juce::dontSendNotification);
    loadKnobs();
}

void EnvPanel::loadKnobs()
{
    loading = true;
    const auto& e = sets[(size_t) shownIndex()];
    a->getSlider().setValue(e.attack, juce::sendNotificationSync);
    d->getSlider().setValue(e.decay, juce::sendNotificationSync);
    s->getSlider().setValue(e.sustain, juce::sendNotificationSync);
    r->getSlider().setValue(e.release, juce::sendNotificationSync);
    loading = false;
    graph.setEnvelope(e);
}

void EnvPanel::storeKnobs()
{
    if (loading)
        return;
    auto& e = sets[(size_t) shownIndex()];
    e.attack = a->getSlider().getValue();   // カーブはつまみでは変えないので残す
    e.decay = d->getSlider().getValue();
    e.sustain = s->getSlider().getValue();
    e.release = r->getSlider().getValue();
    graph.setEnvelope(e);
}

void EnvPanel::setSet(int index, const envscale::Adsr& e)
{
    if (index < 0 || index >= (int) sets.size())
        return;
    sets[(size_t) index] = e;
    if (index == shownIndex())
        loadKnobs();
}

void EnvPanel::showSet(int setIndex, int sliceIndex)
{
    // スライスのセットは ENV 1 の A・B だけ（ENV 2〜4 を出している間は、つまみはそのまま）
    currentSet = juce::jlimit(0, firstModEnv - 1, setIndex);
    currentSlice = sliceIndex;
    loadKnobs();
    repaint();
}

void EnvPanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    // どのセットを表示しているか（選んでいるスライスのセット）。幅を詰めたので、セットの名前だけを出す
    auto info = getTitleRow().withTrimmedLeft(handle.getRight() - getTitleRow().getX() + layout::space)
                    .withTrimmedRight(layout::row + layout::space);
    g.setFont(uiFont(11.0f).withExtraKerningFactor(0.12f));
    g.setColour(palette::text);
    // ENV 2〜4 はスライスのセットを持たないので、何も出さない
    if (envTab == 0)
        g.drawText("SET " + juce::String::charToString((juce::juce_wchar) ('A' + currentSet)), info,
                   juce::Justification::centredRight);
}

void EnvPanel::resized()
{
    using namespace layout;
    auto titleRow = getTitleRow();
    envIndex.setBounds(titleRow.withTrimmedLeft(getTitleTextWidth()).withWidth(4 * 24));
    handle.setBounds(envIndex.getRight() + space, titleRow.getY(), row, row);
    lockButton.setBounds(titleRow.removeFromRight(row));

    // reference-4・Serum と同じく、グラフの下に A・D・S・R を横に並べる
    auto area = getContentBounds();
    auto knobs = area.removeFromBottom(knobH);
    area.removeFromBottom(space);
    graph.setBounds(area);

    // LAYER・LFO と同じ 56 px の列（以前は幅いっぱいに広げていて、間隔がほかの欄と違った）。まとまりは中央に
    placeInColumnsCentred(knobs, { a.get(), d.get(), s.get(), r.get() });
}

// ---- LfoEditor ----
namespace
{
constexpr float pointRadius = 4.5f, handleRadius = 3.5f, hitRadius = 8.0f;
}

LfoEditor::LfoEditor(LfoShape& s) : shape(&s)
{
    setComponentID("lfo-graph");
}

void LfoEditor::setShape(LfoShape& newShape)
{
    shape = &newShape;
    dragPoint = dragHandle = hoverPoint = hoverHandle = -1;
    repaint();
}

juce::Rectangle<float> LfoEditor::plot() const
{
    return getLocalBounds().toFloat().reduced(8.0f, 8.0f);
}

juce::Point<float> LfoEditor::toScreen(double x, double y) const
{
    const auto p = plot();
    return { p.getX() + (float) x * p.getWidth(), p.getBottom() - (float) y * p.getHeight() };
}

juce::Point<double> LfoEditor::fromScreen(juce::Point<float> s) const
{
    const auto p = plot();
    return { juce::jlimit(0.0, 1.0, (double) ((s.x - p.getX()) / p.getWidth())),
             juce::jlimit(0.0, 1.0, (double) ((p.getBottom() - s.y) / p.getHeight())) };
}

int LfoEditor::pointAt(juce::Point<float> s) const
{
    for (int i = shape->numPoints() - 1; i >= 0; --i)
        if (toScreen(shape->point(i).x, shape->point(i).y).getDistanceFrom(s) <= hitRadius)
            return i;
    return -1;
}

int LfoEditor::handleAt(juce::Point<float> s) const
{
    for (int i = 0; i + 1 < shape->numPoints(); ++i)
    {
        const auto h = shape->segmentHandle(i);
        if (shape->point(i + 1).x - shape->point(i).x > 1e-6 && toScreen(h.x, h.y).getDistanceFrom(s) <= hitRadius)
            return i;
    }
    return -1;
}

void LfoEditor::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    skin::drawInset(g, area, 2.0f, palette::well());
    const auto p = plot();

    // 格子
    g.setColour(palette::outline.brighter(0.15f));
    for (int i = 1; i < gridX; ++i)
        g.drawVerticalLine(juce::roundToInt(p.getX() + p.getWidth() * (float) i / (float) gridX), p.getY(), p.getBottom());
    for (int i = 1; i < gridY; ++i)
        g.drawHorizontalLine(juce::roundToInt(p.getY() + p.getHeight() * (float) i / (float) gridY), p.getX(), p.getRight());

    // 形：1 px ごとに値を読む。下を薄く塗り、線を光らせる
    juce::Path curve;
    const int steps = juce::jmax(2, (int) p.getWidth());
    for (int i = 0; i <= steps; ++i)
    {
        const double x = (double) i / steps;
        const auto s = toScreen(x, shape->valueAt(juce::jmin(x, 1.0 - 1e-9)));
        if (i == 0)
            curve.startNewSubPath(s);
        else
            curve.lineTo(s);
    }
    juce::Path fill = curve;
    fill.lineTo(p.getRight(), p.getBottom());
    fill.lineTo(p.getX(), p.getBottom());
    fill.closeSubPath();
    g.setGradientFill(juce::ColourGradient(palette::line.withAlpha(0.14f), 0.0f, p.getY(), palette::line.withAlpha(0.0f), 0.0f,
                                           p.getBottom(), false));
    g.fillPath(fill);
    skin::strokeGlow(g, curve, palette::line, 1.6f);

    // カーブを曲げる丸（区間の真ん中）と、点
    for (int i = 0; i + 1 < shape->numPoints(); ++i)
    {
        if (shape->point(i + 1).x - shape->point(i).x <= 1e-6)
            continue;
        const auto h = shape->segmentHandle(i);
        const auto s = toScreen(h.x, h.y);
        g.setColour(i == hoverHandle || i == dragHandle ? palette::line : palette::textDim());
        g.drawEllipse(s.x - handleRadius, s.y - handleRadius, handleRadius * 2.0f, handleRadius * 2.0f, 1.2f);
    }
    for (int i = 0; i < shape->numPoints(); ++i)
    {
        const auto s = toScreen(shape->point(i).x, shape->point(i).y);
        const bool hot = i == hoverPoint || i == dragPoint;
        g.setColour(palette::well());
        g.fillEllipse(s.x - pointRadius, s.y - pointRadius, pointRadius * 2.0f, pointRadius * 2.0f);
        juce::Path ring;
        ring.addEllipse(s.x - pointRadius, s.y - pointRadius, pointRadius * 2.0f, pointRadius * 2.0f);
        skin::strokeGlow(g, ring, hot ? juce::Colours::white : palette::line, hot ? 2.0f : 1.5f);
    }
}

void LfoEditor::mouseDown(const juce::MouseEvent& e)
{
    dragPoint = pointAt(e.position);
    dragHandle = dragPoint < 0 ? handleAt(e.position) : -1;

    // 右クリックで点を消す
    if (e.mods.isPopupMenu() && dragPoint >= 0)
    {
        if (shape->removePoint(dragPoint) && onEdited)
            onEdited();
        dragPoint = -1;
        repaint();
        return;
    }
    if (dragHandle >= 0)
        dragStartPower = shape->power(dragHandle);
}

void LfoEditor::mouseDrag(const juce::MouseEvent& e)
{
    if (dragPoint >= 0)
    {
        auto v = fromScreen(e.position);
        if (!e.mods.isAltDown())
            v = { LfoShape::snap(v.x, gridX), LfoShape::snap(v.y, gridY) };
        shape->movePoint(dragPoint, v.x, v.y);
    }
    else if (dragHandle >= 0)
    {
        // 上へドラッグで、区間の真ん中の丸が上へ動く向きに曲げる
        const bool rising = shape->point(dragHandle + 1).y >= shape->point(dragHandle).y;
        const double amount = e.getDistanceFromDragStartY() / 12.0;
        shape->setPower(dragHandle, dragStartPower + (rising ? amount : -amount));
    }
    else
        return;
    if (onEdited)
        onEdited();
    repaint();
}

void LfoEditor::mouseUp(const juce::MouseEvent&)
{
    dragPoint = dragHandle = -1;
    repaint();
}

void LfoEditor::mouseDoubleClick(const juce::MouseEvent& e)
{
    if (const int h = handleAt(e.position); h >= 0 && pointAt(e.position) < 0)
    {
        if (e.mods.isShiftDown())
            shape->setPower(h, 0.0);   // Shift ＋ダブルクリック：直線に戻す
    }
    else if (const int i = pointAt(e.position); i >= 0)
        shape->removePoint(i);
    else
    {
        auto v = fromScreen(e.position);
        if (!e.mods.isAltDown())
            v = { LfoShape::snap(v.x, gridX), LfoShape::snap(v.y, gridY) };
        shape->addPoint(v.x, v.y);
    }
    dragPoint = dragHandle = -1;   // 2 回目の押下のあとの手ぶれで、詰まった隣の点を動かさない
    if (onEdited)
        onEdited();
    repaint();
}

void LfoEditor::mouseMove(const juce::MouseEvent& e)
{
    const int p = pointAt(e.position);
    const int h = p < 0 ? handleAt(e.position) : -1;
    if (p != hoverPoint || h != hoverHandle)
    {
        hoverPoint = p;
        hoverHandle = h;
        repaint();
    }
    setMouseCursor(p >= 0 ? juce::MouseCursor::DraggingHandCursor
                          : (h >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor));
}

// ---- LfoPanel ----
LfoPanel::LfoPanel() : Panel("lfo", "LFO")
{
    // 見出しの行の右：形の見本（Vital の形の一覧と同じ考え方。選ぶと今の形を置き換える）
    preset.addItemList(LfoShape::presetNames(), 1);
    preset.setTextWhenNothingSelected("Custom");
    preset.setTooltip("Load a basic shape");
    // 動き方（09 §3.3。名前は Vital に合わせる）：Trigger＝ノートごとに最初から、Sync＝全ボイスで同じ位置、Envelope＝1 回だけ
    setupCombo(mode, { "Trigger", "Sync", "Envelope" }, 0);
    mode.setTooltip("Trigger: restart on each note / Sync: shared by all voices / Envelope: play once");
    // 速さの決め方（Vital の Seconds / Tempo / Dotted / Triplets と同じ）
    setupCombo(timing, { "Hz", "Tempo", "Dotted", "Triplet" }, 0);
    timing.setTooltip("Rate in Hz or synced to the tempo");
    juce::StringArray cells;
    for (int n : { 1, 2, 3, 4, 6, 8, 12, 16 })
        cells.add(juce::String(n));
    setupCombo(gridX, cells, 3);
    setupCombo(gridY, cells, 3);
    gridX.setTooltip("Grid: horizontal divisions");
    gridY.setTooltip("Grid: vertical divisions");
    setupCaption(gridLabel, "GRID");

    rateHz = std::make_unique<Knob>("RATE", 0.01, 40.0, 2.0, " Hz", 2);
    rateHz->getSlider().setSkewFactorFromMidPoint(2.0);
    rateSync = std::make_unique<Knob>("RATE", 0.0, (double) (divisions().size() - 1), 5.0);
    rateSync->textFromValue = [](double v) { return divisions()[juce::roundToInt(v)]; };
    rateSync->updateValueText();
    fade = std::make_unique<Knob>("FADE IN", 0.0, 4000.0, 0.0, " ms");
    fade->getSlider().setSkewFactorFromMidPoint(500.0);
    delay = std::make_unique<Knob>("DELAY", 0.0, 4000.0, 0.0, " ms");
    delay->getSlider().setSkewFactorFromMidPoint(500.0);

    for (juce::Component* c : { (juce::Component*) &lfoIndex, (juce::Component*) &handle, (juce::Component*) &preset,
                                (juce::Component*) &editor, (juce::Component*) &mode, (juce::Component*) &timing,
                                (juce::Component*) &gridLabel, (juce::Component*) &gridX, (juce::Component*) &gridY,
                                (juce::Component*) rateHz.get(), (juce::Component*) rateSync.get(), (juce::Component*) fade.get(),
                                (juce::Component*) delay.get() })
        addAndMakeVisible(c);

    lfoIndex.onChange = [this](int index) { selectLfo(index); };
    preset.onChange = [this] {
        if (loading || preset.getSelectedItemIndex() < 0)
            return;
        lfos[(size_t) current].shape = LfoShape::preset(preset.getSelectedItemIndex());
        editor.repaint();
    };
    editor.onEdited = [this] { preset.setSelectedItemIndex(-1, juce::dontSendNotification); };
    for (auto* box : { &mode, &timing, &gridX, &gridY })
        box->onChange = [this] { store(); };
    for (auto* k : { rateHz.get(), rateSync.get(), fade.get(), delay.get() })
        k->onChange = [this] { store(); };
    selectLfo(0);
}

void LfoPanel::selectLfo(int index)
{
    current = juce::jlimit(0, (int) lfos.size() - 1, index);
    const auto number = juce::String(current + 1);
    handle.setSource("LFO " + number);
    rateHz->setModTarget("lfo" + number + ".rate");
    rateSync->setModTarget("lfo" + number + ".rate");
    fade->setModTarget("lfo" + number + ".fade");
    delay->setModTarget("lfo" + number + ".delay");
    editor.setShape(lfos[(size_t) current].shape);
    load();
}

void LfoPanel::load()
{
    loading = true;
    const auto& l = lfos[(size_t) current];
    mode.setSelectedItemIndex(l.mode, juce::dontSendNotification);
    timing.setSelectedItemIndex(l.timing, juce::dontSendNotification);
    const auto cellIndex = [](int n) { return juce::jmax(0, juce::StringArray { "1", "2", "3", "4", "6", "8", "12", "16" }.indexOf(juce::String(n))); };
    gridX.setSelectedItemIndex(cellIndex(l.gridX), juce::dontSendNotification);
    gridY.setSelectedItemIndex(cellIndex(l.gridY), juce::dontSendNotification);
    rateHz->getSlider().setValue(l.hz, juce::sendNotificationSync);
    rateSync->getSlider().setValue(l.division, juce::sendNotificationSync);
    fade->getSlider().setValue(l.fade, juce::sendNotificationSync);
    delay->getSlider().setValue(l.delay, juce::sendNotificationSync);
    updatePresetName();   // 見本の形と同じなら、その名前を出す
    loading = false;
    store();
}

void LfoPanel::store()
{
    if (loading)
        return;
    auto& l = lfos[(size_t) current];
    l.mode = mode.getSelectedItemIndex();
    l.timing = timing.getSelectedItemIndex();
    l.gridX = gridX.getText().getIntValue();
    l.gridY = gridY.getText().getIntValue();
    l.hz = rateHz->getSlider().getValue();
    l.division = rateSync->getSlider().getValue();
    l.fade = fade->getSlider().getValue();
    l.delay = delay->getSlider().getValue();

    // 拍に合わせるときは、RATE のつまみを拍の長さのものに差し替える
    rateHz->setVisible(l.timing == 0);
    rateSync->setVisible(l.timing != 0);
    editor.gridX = l.gridX;
    editor.gridY = l.gridY;
    editor.repaint();
}

juce::var LfoPanel::saveState() const
{
    juce::Array<juce::var> list;
    for (auto& l : lfos)
        list.add(juce::Array<juce::var> { l.shape.toVar(), l.mode, l.timing, l.gridX, l.gridY, l.hz, l.division, l.fade, l.delay });
    return list;
}

void LfoPanel::loadState(const juce::var& state)
{
    if (auto* list = state.getArray())
        for (int i = 0; i < juce::jmin(list->size(), (int) lfos.size()); ++i)
        {
            const auto& v = (*list)[i];
            auto& l = lfos[(size_t) i];
            l.shape.fromVar(v[0]);
            l.mode = v[1];
            l.timing = v[2];
            l.gridX = v[3];
            l.gridY = v[4];
            l.hz = v[5];
            l.division = v[6];
            l.fade = v[7];
            l.delay = v[8];
        }
    editor.setShape(lfos[(size_t) current].shape);
    load();
    if (onStateLoaded)
        onStateLoaded();
}

juce::Point<int> LfoPanel::gridOf(int index) const
{
    const auto& l = lfos[(size_t) juce::jlimit(0, count - 1, index)];
    return { l.gridX, l.gridY };
}

int LfoPanel::presetOf(int index) const
{
    const auto& shape = lfos[(size_t) juce::jlimit(0, count - 1, index)].shape;
    for (int k = 0; k < LfoShape::presetNames().size(); ++k)
        if (LfoShape::preset(k) == shape)
            return k;
    return -1;
}

void LfoPanel::loadPreset(int index, int kind)
{
    shapeOf(index) = LfoShape::preset(kind);
    shapeEdited(index);
}

void LfoPanel::shapeEdited(int index)
{
    if (index == current)
    {
        updatePresetName();
        editor.setShape(lfos[(size_t) current].shape);   // 点の数が変わっていてもよいよう、つかみの状態も消す
    }
}

void LfoPanel::updatePresetName()
{
    preset.setSelectedItemIndex(presetOf(current), juce::dontSendNotification);
}

void LfoPanel::resized()
{
    using namespace layout;
    auto titleRow = getTitleRow();
    lfoIndex.setBounds(titleRow.withTrimmedLeft(getTitleTextWidth()).withWidth(6 * 24));
    handle.setBounds(lfoIndex.getRight() + space, titleRow.getY(), row, row);
    preset.setBounds(titleRow.removeFromRight(112));

    // 下の行：RATE・FADE IN・DELAY と、動き方・速さの決め方・格子（Vital の LFO と同じ並び）
    auto area = getContentBounds();
    auto controls = area.removeFromBottom(knobH);
    area.removeFromBottom(space);
    editor.setBounds(area);

    rateHz->setBounds(controls.removeFromLeft(knobW));
    rateSync->setBounds(rateHz->getBounds());
    controls.removeFromLeft(space);
    fade->setBounds(controls.removeFromLeft(knobW));
    controls.removeFromLeft(space);
    delay->setBounds(controls.removeFromLeft(knobW));
    controls.removeFromLeft(space);

    auto top = controls.removeFromTop(row);
    const int half = (top.getWidth() - space) / 2;
    mode.setBounds(top.removeFromLeft(half));
    timing.setBounds(top.removeFromRight(half));
    controls.removeFromTop(space);
    auto grid = controls.removeFromTop(row);
    gridLabel.setBounds(grid.removeFromLeft(40));
    gridX.setBounds(grid.removeFromLeft((grid.getWidth() - space) / 2));
    gridY.setBounds(grid.removeFromRight(gridX.getWidth()));
}

// ---- SequencePanel ----
SequencePanel::SequencePanel(SampleModel& m) : Panel("sequence", "MODE"), model(m)
{
    setupCombo(mode, { "Key Map", "Sequence", "Nearest Pitch" }, 0);
    mode.setComponentID("play-mode");
    mode.onChange = [this] {
        const bool isSequence = mode.getSelectedItemIndex() == 1;
        addButton.setVisible(isSequence);
        autoButton.setVisible(isSequence);
        toKeyButton.setVisible(isSequence);
        repaint();
    };
    toKeyButton.setComponentID("sequence-to-key");
    toKeyButton.setClickingTogglesState(true);
    toKeyButton.setTooltip("Off: C3 plays each slice at its own pitch, like the unsliced sample.\n"
                           "On: voiced slices are tuned so their pitch matches the key you press.");
    toKeyButton.onClick = [this] { model.sequenceToKey = toKeyButton.getToggleState(); };
    addChildComponent(toKeyButton);
    addButton.setTooltip("Add the selected slice as a new step");
    autoButton.setTooltip("Make one step per slice (replaces the steps)");
    addButton.onClick = [this] {
        model.steps.push_back({ madizer::StepSlice { model.getSelected(), layer } });
        refresh();
    };
    autoButton.onClick = [this] {
        model.makeStepsFromSlices(layer);
        refresh();
    };
    addAndMakeVisible(mode);
    addChildComponent(addButton);
    addChildComponent(autoButton);
}

void SequencePanel::refresh()
{
    toKeyButton.setToggleState(model.sequenceToKey, juce::dontSendNotification);
    current = juce::jlimit(0, juce::jmax(0, (int) model.steps.size() - 1), current);
    repaint();
}

void SequencePanel::setPosition(int step)
{
    if (step == current)
        return;
    current = step;
    repaint(listBounds());
}

juce::String SequencePanel::stepText(int index) const
{
    // レイヤーとスライスの番号（1 から）を + でつなぐ（"L1 SLICE 3"）。スライスの数を超えた番号は ? を付けて知らせる（鳴らさない。D-035）
    juce::StringArray parts;
    for (const auto& s : model.steps[(size_t) index])
    {
        const int count = s.layer == layer ? model.size() : (sliceCount ? sliceCount(s.layer) : model.size());
        parts.add("L" + juce::String(s.layer + 1) + " SLICE " + juce::String(s.slice + 1) + (s.slice >= count ? " ?" : ""));
    }
    return parts.joinIntoString(" + ");
}

void SequencePanel::runStepMenu(int step, int choice)
{
    auto& steps = model.steps;
    if (step < 0 || step >= (int) steps.size())
        return;
    switch ((StepMenuChoice) choice)
    {
        case StepMenuChoice::addSelected:
        {
            auto& slices = steps[(size_t) step];
            const madizer::StepSlice selected { model.getSelected(), layer };
            if (std::find(slices.begin(), slices.end(), selected) == slices.end())
                slices.push_back(selected);
            break;
        }
        case StepMenuChoice::remove: steps.erase(steps.begin() + step); break;
        case StepMenuChoice::moveUp:
            if (step > 0)
                std::swap(steps[(size_t) step], steps[(size_t) step - 1]);
            break;
        case StepMenuChoice::moveDown:
            if (step + 1 < (int) steps.size())
                std::swap(steps[(size_t) step], steps[(size_t) step + 1]);
            break;
    }
    refresh();
}

juce::Rectangle<int> SequencePanel::listBounds() const
{
    return getContentBounds().withTrimmedBottom(layout::row + layout::space);
}

juce::Rectangle<int> SequencePanel::stepRow(int index) const
{
    return listBounds().withHeight(24).translated(0, index * 26);
}

void SequencePanel::paint(juce::Graphics& g)
{
    Panel::paint(g);
    const auto list = listBounds();

    if (mode.getSelectedItemIndex() != 1)
    {
        const bool keyMap = mode.getSelectedItemIndex() == 0;
        skin::drawInset(g, getContentBounds().toFloat(), 8.0f, palette::well(), 0.6f);
        g.setColour(palette::textDim());
        g.setFont(uiFont(12.5f));
        g.drawFittedText(keyMap ? "Each slice plays on its own key.\nSlices start at C3 (unsliced: C3 is the original pitch)."
                                : "Plays the slice whose pitch is nearest\nto the key, at the pitch of the key.",
                         getContentBounds().reduced(layout::pad), juce::Justification::centred, 3);
        return;
    }

    skin::drawInset(g, list.toFloat().expanded(4.0f, 4.0f), 8.0f, palette::well(), 0.6f);
    g.setFont(uiFont(12.5f));
    // キースイッチの説明（下の行の右）
    g.setColour(palette::textDim());
    g.setFont(uiFont(10.0f, true).withExtraKerningFactor(0.06f));
    g.drawText("C0 - B0: GO TO STEP 1 - 12", getContentBounds().removeFromBottom(layout::row).withTrimmedLeft(184),
               juce::Justification::centredRight);
    g.setFont(uiFont(12.5f));
    if (model.steps.empty())
    {
        g.setColour(palette::textDim());
        g.drawFittedText("No steps. Press AUTO (one step per slice)\nor select a slice and press + STEP.", list.reduced(layout::pad),
                         juce::Justification::centred, 2);
        return;
    }
    for (int i = 0; i < (int) model.steps.size(); ++i)
    {
        auto row = stepRow(i);
        if (row.getBottom() > list.getBottom())
            break;
        if (i == current || i == hovered)
        {
            g.setColour(i == current ? palette::selection : skin::hoverLift(palette::well()));
            g.fillRoundedRectangle(row.toFloat(), 6.0f);
        }
        g.setColour(i == current ? palette::accent.brighter(0.3f) : palette::textDim());
        g.drawText(juce::String(i + 1), row.removeFromLeft(28), juce::Justification::centred);
        g.setColour(palette::text);
        g.drawText(stepText(i), row.withTrimmedLeft(4), juce::Justification::centredLeft);
    }
}

void SequencePanel::resized()
{
    using namespace layout;
    mode.setBounds(getTitleRow().removeFromRight(168));
    auto bar = getContentBounds().removeFromBottom(row);
    addButton.setBounds(bar.removeFromLeft(96));
    bar.removeFromLeft(space);
    autoButton.setBounds(bar.removeFromLeft(80));
    toKeyButton.setBounds(bar.removeFromRight(80));
}

void SequencePanel::mouseDown(const juce::MouseEvent& e)
{
    const int i = stepAt(e.getPosition());
    if (i < 0)
        return;
    if (e.mods.isPopupMenu())
    {
        const auto id = [](StepMenuChoice c) { return (int) c; };
        juce::PopupMenu menu;
        menu.addItem(id(StepMenuChoice::addSelected), "Add Slice " + juce::String(model.getSelected() + 1) + " to This Step");
        menu.addItem(id(StepMenuChoice::moveUp), "Move Up", i > 0);
        menu.addItem(id(StepMenuChoice::moveDown), "Move Down", i + 1 < (int) model.steps.size());
        menu.addSeparator();
        menu.addItem(id(StepMenuChoice::remove), "Remove Step");
        menu.showMenuAsync(menuAtMouse(*this), [safe = juce::Component::SafePointer<SequencePanel>(this), i](int result) {
            if (safe != nullptr && result > 0)
                safe->runStepMenu(i, result);
        });
        return;
    }
    current = i;
    repaint();
    if (onPositionChosen)
        onPositionChosen(i);
}

int SequencePanel::stepAt(juce::Point<int> p) const
{
    if (mode.getSelectedItemIndex() != 1)
        return -1;
    for (int i = 0; i < (int) model.steps.size(); ++i)
        if (stepRow(i).contains(p) && stepRow(i).getBottom() <= listBounds().getBottom())
            return i;
    return -1;
}

void SequencePanel::mouseMove(const juce::MouseEvent& e)
{
    if (const int i = stepAt(e.getPosition()); i != hovered)
    {
        hovered = i;
        repaint(listBounds());
    }
}

void SequencePanel::mouseExit(const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint(listBounds());
    }
}

// ---- MacroStrip ----
MacroStrip::MacroStrip()
{
    setComponentID("macros");
    for (size_t i = 0; i < macros.size(); ++i)
    {
        macros[i] = std::make_unique<Knob>(juce::String((int) i + 1), 0.0, 100.0, 0.0, " %");
        macros[i]->setCompact(true);
        macros[i]->setComponentID("macro-" + juce::String((int) i + 1));
        addAndMakeVisible(*macros[i]);
        handles[i] = std::make_unique<ModSourceHandle>("MACRO " + juce::String((int) i + 1));
        addAndMakeVisible(*handles[i]);
    }
}

void MacroStrip::paint(juce::Graphics& g)
{
    // 見出しは左端に縦書きで置き、上に見出しの行を取らない
    const auto column = getLocalBounds().removeFromLeft(layout::label).toFloat();
    g.setColour(palette::textDim());
    g.setFont(uiFont(11.5f, true).withExtraKerningFactor(0.12f));
    juce::Graphics::ScopedSaveState state(g);
    g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, column.getCentreX(), column.getCentreY()));
    g.drawText("MACRO", column.withSizeKeepingCentre(column.getHeight(), column.getWidth()), juce::Justification::centred);
}

void MacroStrip::resized()
{
    using namespace layout;
    auto area = getLocalBounds();
    area.removeFromLeft(label + space);
    const int cell = smallKnobW; // 幅 48 × 高さ 48（本体 32 ＋ 名前 16）
    for (int i = 0; i < (int) macros.size(); ++i)
    {
        const int column = i % 4, rowIndex = i / 4;
        const auto bounds = juce::Rectangle<int>(area.getX() + column * (cell + space), area.getY() + rowIndex * cell, cell, cell);
        macros[(size_t) i]->setBounds(bounds);
        // 取っ手はつまみの右上の角（丸い本体の外。触っている間に名前の位置に出す値とも重ならない）
        handles[(size_t) i]->setBounds(bounds.getRight() - 14, bounds.getY(), 14, 14);
    }
}
} // namespace madizer::gui
