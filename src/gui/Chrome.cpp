#include "gui/Chrome.h"
#include "gui/Demo.h"
#include "gui/HostFocus.h"
#include "gui/Layout.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/Skin.h"
#include "gui/Palette.h"

namespace madizer::gui
{
// ---- PageTabs ----
PageTabs::PageTabs(const juce::StringArray& pageNames) : Segmented(pageNames, 0)
{
    setComponentID("tabs");
    fontHeight = 12.0f;
}

// ---- HeaderBar ----
namespace
{
constexpr int headerControl = 32;  // 見出しの部品の高さ
constexpr int tabsX = 192, tabWidth = 64;
constexpr int presetWidth = 272;
constexpr int abWidth = 64, copyWidth = 64;
} // namespace

HeaderBar::HeaderBar(const juce::StringArray& pageNames) : tabs(pageNames)
{
    setComponentID("header");
    preset.addItemList({ "Init", "Voice Chop", "Talk Lead", "Octave Choir" }, 1);
    preset.setSelectedItemIndex(1, juce::dontSendNotification);
    for (auto* b : { &prevPreset, &nextPreset, &undo, &redo, &settings })
        b->raisedStyle = true;

    ab.setComponentID("ab");
    copy.setTooltip("Copy the current settings");
    paste.setTooltip("Paste the copied settings into this slot (copy on A, paste on B to copy A to B)");
    paste.setEnabled(false);
    master = std::make_unique<Knob>("VOL", -60.0, 6.0, 0.0, " dB", 1);
    master->setCompact(true);
    master->setComponentID("master");
    master->setModTarget("master.volume");   // グローバルのパラメータ（マスター R-1）

    for (juce::Component* c : { (juce::Component*) &tabs, (juce::Component*) &prevPreset, (juce::Component*) &nextPreset,
                                (juce::Component*) &preset, (juce::Component*) master.get(), (juce::Component*) &ab,
                                (juce::Component*) &copy, (juce::Component*) &paste, (juce::Component*) &undo,
                                (juce::Component*) &redo, (juce::Component*) &settings })
        addAndMakeVisible(c);

    // A/B の対象にしないもの（ページ、プリセットの選択、A/B そのもの）
    for (juce::Component* c : { (juce::Component*) &tabs, (juce::Component*) &preset, (juce::Component*) &ab })
        c->getProperties().set("ab-skip", true);
}

void HeaderBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour(palette::background);
    g.fillRect(area);
    g.setColour(palette::outline.brighter(0.2f));
    g.drawHorizontalLine(getHeight() - 1, 0.0f, area.getWidth());

    // ロゴ：小さな波形の印と名前
    auto logo = getLocalBounds().withWidth(tabsX).withTrimmedLeft(layout::margin);
    const auto mark = logo.removeFromLeft(24).toFloat().withSizeKeepingCentre(24.0f, 20.0f);
    juce::Path wave;
    const float heights[] = { 0.3f, 0.7f, 1.0f, 0.5f, 0.85f, 0.35f };
    for (int i = 0; i < 6; ++i)
    {
        const float x = mark.getX() + 1.0f + (float) i * 4.0f;
        const float h = heights[i] * mark.getHeight();
        wave.addRoundedRectangle(x, mark.getCentreY() - h * 0.5f, 2.2f, h, 1.0f);
    }
    g.setColour(palette::line);
    g.fillPath(wave);

    // reference-4 のロゴ：細い字を大きく字間を空けて書く
    g.setColour(palette::text);
    g.setFont(uiFont(17.0f).withExtraKerningFactor(0.32f));
    g.drawText("MADIZER", logo.withTrimmedLeft(layout::space), juce::Justification::centredLeft);
}

void HeaderBar::resized()
{
    using namespace layout;
    const int y = (getHeight() - headerControl) / 2;
    tabs.setBounds(tabsX, y, tabWidth * 4, headerControl);

    auto right = getLocalBounds().withTrimmedRight(margin).withY(y).withHeight(headerControl);
    settings.setBounds(right.removeFromRight(headerControl));
    right.removeFromRight(space);
    redo.setBounds(right.removeFromRight(headerControl));
    right.removeFromRight(space);
    undo.setBounds(right.removeFromRight(headerControl));

    // A/B と COPY・PASTE（参考画像 1 の右上と同じ並び）。その左にマスターボリューム
    right.removeFromRight(pad);
    paste.setBounds(right.removeFromRight(copyWidth));
    copy.setBounds(right.removeFromRight(copyWidth));
    right.removeFromRight(space);
    ab.setBounds(right.removeFromRight(abWidth));
    right.removeFromRight(pad);
    master->setBounds(right.removeFromRight(smallKnobW).withY((getHeight() - smallKnobW) / 2).withHeight(smallKnobW));

    // プリセットは、タブとマスターボリュームの間の空きの真ん中に置く
    const int groupWidth = headerControl + space + presetWidth + space + headerControl;
    const int freeLeft = tabs.getRight(), freeRight = master->getX();
    const int groupX = ((freeLeft + freeRight - groupWidth) / 2) / space * space;
    auto group = juce::Rectangle<int>(groupX, y, groupWidth, headerControl);
    prevPreset.setBounds(group.removeFromLeft(headerControl));
    group.removeFromLeft(space);
    preset.setBounds(group.removeFromLeft(presetWidth));
    group.removeFromLeft(space);
    nextPreset.setBounds(group);
}

// ---- MadizerKeyboard ----
MadizerKeyboard::MadizerKeyboard(juce::MidiKeyboardState& state)
    : juce::MidiKeyboardComponent(state, juce::MidiKeyboardComponent::horizontalKeyboard)
{
    setComponentID("keyboard");
    setAvailableRange(24, 83); // C0〜B4（真ん中の C＝C3 の表記）
    setScrollButtonsVisible(false);
    setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, palette::well());
    setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, palette::background.withAlpha(0.45f));
    setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, juce::Colours::white.withAlpha(0.15f));
    setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    setColour(juce::MidiKeyboardComponent::whiteNoteColourId, palette::text);
}

void MadizerKeyboard::drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour lineColour, juce::Colour textColour)
{
    const auto key = area.reduced(0.5f, 0.0f);
    // reference-4 の白鍵：上が明るく下が暗い銀色。キースイッチの鍵盤は青を混ぜる
    const auto base = isKeyswitch(note) ? palette::whiteKey.interpolatedWith(palette::modulation, 0.35f) : palette::whiteKey;
    g.setGradientFill(juce::ColourGradient(base.brighter(0.35f), 0.0f, key.getY(), base.darker(0.2f), 0.0f, key.getBottom(), false));
    g.fillRoundedRectangle(key.withTrimmedTop(-4.0f), 3.0f);
    if (isDown || isOver)
    {
        g.setColour(findColour(isDown ? keyDownOverlayColourId : mouseOverKeyOverlayColourId));
        g.fillRoundedRectangle(key.withTrimmedTop(-4.0f), 3.0f);
    }
    g.setColour(lineColour);
    g.fillRect(area.withWidth(1.0f));
    if (note % 12 == 0)
    {
        g.setColour(textColour.withAlpha(0.6f));
        g.setFont(uiFont(9.5f));
        g.drawText(getWhiteNoteText(note), area.removeFromBottom(14.0f), juce::Justification::centred);
    }
}

void MadizerKeyboard::drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                                    juce::Colour)
{
    auto colour = isKeyswitch(note) ? palette::modulation.darker(1.2f) : palette::background;
    if (isDown)
        colour = palette::accent.darker(0.5f);
    else if (isOver)
        colour = colour.brighter(0.25f);
    g.setGradientFill(juce::ColourGradient(colour.brighter(0.15f), 0.0f, area.getY(), colour.darker(0.3f), 0.0f,
                                           area.getBottom(), false));
    g.fillRoundedRectangle(area.withTrimmedTop(-3.0f), 2.5f);
}

// ---- BottomBar ----
BottomBar::BottomBar(juce::MidiKeyboardState& state) : keyboard(state)
{
    setComponentID("bottom");
    for (auto* wheel : { &pitchWheel, &modWheel })
    {
        wheel->setSliderStyle(juce::Slider::LinearVertical);
        wheel->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        addAndMakeVisible(wheel);
    }
    pitchWheel.setRange(-1.0, 1.0);
    pitchWheel.setValue(0.0, juce::dontSendNotification);
    pitchWheel.onDragEnd = [this] { pitchWheel.setValue(0.0); }; // 手を離すと真ん中に戻る
    pitchWheel.onValueChange = [this] {
        if (onPitchWheel)
            onPitchWheel(pitchWheel.getValue());
    };
    modWheel.setRange(0.0, 1.0);
    modWheel.onValueChange = [this] {
        if (onModWheel)
            onModWheel(modWheel.getValue());
    };

    for (auto [label, text] : { std::pair { &pitchLabel, "PITCH" }, { &modLabel, "MOD" } })
    {
        setupCaption(*label, text);
        label->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(label);
    }

    // 演奏中に動かすホイールは A/B の対象にしない
    pitchWheel.getProperties().set("ab-skip", true);
    modWheel.getProperties().set("ab-skip", true);

    glide = std::make_unique<Knob>("GLIDE", 0.0, 2000.0, 0.0, " ms");
    glide->setModTarget("glide");
    for (int n : { 1, 2, 4, 8, 16, 32, 64 })
        voices.addItem(juce::String(n) + " V", n); // 同時発音数
    voices.setTooltip("Voices: notes that can sound at once (unison voices are not counted)");
    voices.setSelectedId(16, juce::dontSendNotification);
    voiceMode.addItemList({ "Poly", "Mono", "Legato" }, 1);
    voiceMode.setSelectedItemIndex(0, juce::dontSendNotification);

    addAndMakeVisible(macros);
    addAndMakeVisible(*glide);
    addAndMakeVisible(voices);
    addAndMakeVisible(voiceMode);
    addAndMakeVisible(keyboard);
}

void BottomBar::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setColour(palette::background);
    g.fillRect(area);
    g.setColour(palette::outline.brighter(0.2f));
    g.drawHorizontalLine(0, 0.0f, area.getWidth());
}

void BottomBar::resized()
{
    using namespace layout;
    auto area = getLocalBounds().reduced(margin);

    // 上に見出しの行を取らず、名前はホイールの下・MACRO の左に置く（10 §3.5.1）
    auto wheelColumn = [&](juce::Label& caption, juce::Slider& wheel) {
        auto column = area.removeFromLeft(32);
        caption.setBounds(column.removeFromBottom(label));
        column.removeFromBottom(space);
        wheel.setBounds(column.withSizeKeepingCentre(16, column.getHeight()));
    };
    wheelColumn(pitchLabel, pitchWheel);
    area.removeFromLeft(space);
    wheelColumn(modLabel, modWheel);
    area.removeFromLeft(pad);

    macros.setBounds(area.removeFromLeft(label + space + 4 * smallKnobW + 3 * space));
    area.removeFromLeft(pad);

    auto voice = area.removeFromRight(88 + space + knobW);
    area.removeFromRight(pad);
    keyboard.setBounds(area);
    keyboard.setKeyWidth((float) area.getWidth() / 35.0f); // 白鍵 35 本（C0〜B4）

    glide->setBounds(voice.removeFromRight(knobW).withHeight(knobH));
    voice.removeFromRight(space);
    voices.setBounds(voice.removeFromTop(row));
    voice.removeFromTop(space);
    voiceMode.setBounds(voice.removeFromTop(row));
}

// ---- PlaceholderPage ----
PlaceholderPage::PlaceholderPage(const juce::String& componentId, const juce::String& t, const juce::String& n)
    : title(t), note(n)
{
    setComponentID(componentId);
}

void PlaceholderPage::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().reduced(layout::margin).toFloat();
    skin::drawPanel(g, area);
    g.setColour(palette::text);
    g.setFont(Panel::titleFont());
    g.drawText(title, area.reduced(layout::pad + 4, layout::space).removeFromTop(layout::row), juce::Justification::centredLeft);
    g.setColour(palette::textDim());
    g.setFont(uiFont(13.0f));
    g.drawText(note, area, juce::Justification::centred);
}

// ---- MainPage ----
MainPage::MainPage()
{
    setComponentID("page-main");

    for (juce::Component* c : { (juce::Component*) &layers, (juce::Component*) &layer, (juce::Component*) &waveform,
                                (juce::Component*) &slice, (juce::Component*) &env, (juce::Component*) &lfo,
                                (juce::Component*) &sequence })
        addAndMakeVisible(c);

    layers.onSelect = [this](int index) { selectLayer(index); };
    // 最初の状態は分けない（見本のスライスを出さない。M7）。中身のないレイヤーもこの形で始まる
    if (! demo::enabled())
    {
        model.reslice(SampleModel::none);
        model.peaks = std::vector<float>(900, 0.0f);
    }
    defaultModel = model.toVar();
    // MODE の行の ? の判断：出していないレイヤーのスライスの数は、預かっている中身から数える
    sequence.sliceCount = [this](int index) {
        if (index == currentLayer)
            return model.size();
        const auto& v = layerModels[(size_t) juce::jlimit(0, (int) layerModels.size() - 1, index)];
        const auto* regions = (v.isVoid() ? defaultModel : v)["regions"].getArray();
        return regions != nullptr ? regions->size() : 0;
    };
    waveform.onSliceSelected = [this](int index) { selectSlice(index); };
    // 波形の上で開始位置・ループを動かしたら、SLICE の欄の値（START、LOOP）を合わせる
    waveform.onRegionEdited = [this] {
        const int index = model.getSelected();
        slice.showRegion(index, &model.region(index), model.isWhole());
    };
    // SLICE の欄で開始位置・ループの設定を変えたら、波形を描き直す。ループを Auto にしたら一番よい候補に戻す
    slice.onRegionEdited = [this] {
        const int index = model.getSelected();
        const auto& s = model.region(index).settings;
        if (s.loop == SliceSettings::loopAuto && s.candidate != 0)
            model.useCandidate(index, 0, SliceSettings::loopAuto);
        waveform.refresh();
    };
    slice.onEnvSetChanged = [this] {
        const int index = model.getSelected();
        env.showSet(model.region(index).settings.envSet, index);
    };

    layer.showLayer(0, layers.getName(0));
    selectSlice(model.getSelected());
}

void MainPage::selectSlice(int index)
{
    auto& region = model.region(index);
    slice.showRegion(index, &region, model.isWhole());
    env.showSet(region.settings.envSet, index);
}

void MainPage::refreshSelection()
{
    selectSlice(model.getSelected());
    waveform.refresh();
}

void MainPage::showMaterial(std::vector<float> peaks, const juce::String& name)
{
    // 素材がなければ平らな波形（見本の波形は出さない。M7）
    if (peaks.empty())
        peaks = demo::enabled() ? SampleModel::demoPeaks() : std::vector<float>(900, 0.0f);
    model.peaks = std::move(peaks);
    model.sourceName = name;
    waveform.refresh();
}

juce::var MainPage::layerModelVar() const
{
    return model.toVar();
}

void MainPage::loadLayerModel(const juce::var& v)
{
    const auto steps = model.steps;   // ステップ列は全体で 1 本
    const bool toKey = model.sequenceToKey;   // 順番の高さも全体で 1 つ（D-112）
    model.fromVar(v.isVoid() ? defaultModel : v);
    model.steps = steps;
    model.sequenceToKey = toKey;
}

void MainPage::selectLayer(int index)
{
    index = juce::jlimit(0, (int) layerModels.size() - 1, index);
    layers.setSelected(index);
    if (index == currentLayer)
        return;
    const int old = currentLayer;
    layerModels[(size_t) old] = layerModelVar();
    loadLayerModel(layerModels[(size_t) index]);
    layerModels[(size_t) index] = juce::var();
    currentLayer = index;
    sequence.setLayer(index);
    layer.showLayer(index, layers.getName(index));
    waveform.setLayerName(layers.getName(index));
    waveform.clearSelection();
    waveform.refresh();
    selectSlice(model.getSelected());
    sequence.refresh();
    if (onLayerChanged)
        onLayerChanged(old, index);
}

// A/B と保存：今のモデル（ステップ列を含む）・ほかのレイヤーの中身・選んでいるレイヤー（M6b）。
// M6a までの形（モデルの中身だけ）も読める（レイヤー 1 の中身として）
juce::var MainPage::saveState() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty("model", model.toVar());
    juce::Array<juce::var> others;
    for (size_t i = 0; i < layerModels.size(); ++i)
        others.add((int) i == currentLayer ? juce::var() : layerModels[i]);
    o->setProperty("layerModels", others);
    o->setProperty("currentLayer", currentLayer);
    return juce::var(o);
}

void MainPage::loadState(const juce::var& state)
{
    const bool layered = state.hasProperty("model");
    const int old = currentLayer;
    const int next = layered ? juce::jlimit(0, (int) layerModels.size() - 1, (int) state["currentLayer"]) : 0;
    for (size_t i = 0; i < layerModels.size(); ++i)
        layerModels[i] = juce::var();
    if (const auto* others = state["layerModels"].getArray())
        for (int i = 0; i < juce::jmin(others->size(), (int) layerModels.size()); ++i)
            layerModels[(size_t) i] = (*others)[i];
    model.fromVar(layered ? state["model"] : state);
    layerModels[(size_t) next] = juce::var();
    currentLayer = next;
    sequence.setLayer(next);
    layers.setSelected(next);
    layer.showLayer(next, layers.getName(next));
    waveform.setLayerName(layers.getName(next));
    waveform.clearSelection();   // A/B：範囲は前の設定のものなので消す
    waveform.refresh();
    selectSlice(model.getSelected());
    sequence.refresh();
    if (old != next && onLayerChanged)
        onLayerChanged(old, next);
}

void MainPage::paint(juce::Graphics& g)
{
    paintPanelSurfaces(g, *this);
}

void MainPage::resized()
{
    using namespace layout;
    auto area = getLocalBounds().reduced(margin);

    auto left = area.removeFromLeft(leftColumn);
    layers.setBounds(left.removeFromTop(layersPanel));
    left.removeFromTop(gap);
    layer.setBounds(left);
    area.removeFromLeft(gap);

    auto right = area.removeFromRight(rightColumn);
    area.removeFromRight(gap);
    auto centre = area;

    auto lowerCentre = centre.removeFromBottom(lowerRow);
    centre.removeFromBottom(gap);
    waveform.setBounds(centre);
    env.setBounds(lowerCentre.removeFromLeft(envPanel));
    lowerCentre.removeFromLeft(gap);
    lfo.setBounds(lowerCentre);

    auto lowerRight = right.removeFromBottom(lowerRow);
    right.removeFromBottom(gap);
    slice.setBounds(right);
    sequence.setBounds(lowerRight);
}

// ---- PrePage ----
PrePage::PrePage(SampleModel& m, std::function<void()> onSliceChanged)
    : model(m), sliceChanged(std::move(onSliceChanged))
{
    setComponentID("page-pre");

    // チェーンは PrePage の saveState で A/B に入れる。部品の値として集めると、行の数（電源ボタンの数）が
    // A と B で違うときに値の並びがずれるので、中の部品は A/B の値の集め方から外す
    for (juce::Component* c : { (juce::Component*) &sourcePanel, (juce::Component*) &slicePanel,
                                (juce::Component*) &process, (juce::Component*) &analysis })
    {
        c->getProperties().set("ab-skip", true);
        addAndMakeVisible(c);
    }

    // 初めの状態：チェーンは空（PRE は音に効くので、見本の Normalize・DC Remove は置かない。D-110）。
    // 見本の画面（スクリーンショット・画面のテスト）だけ、前の見本の処理を置く
    if (demo::enabled())
    {
        source.add(PreOp::normalize, PreStage::source);
        source.add(PreOp::dcRemove, PreStage::source);
        slices[2].add(PreOp::pitchFlatten, PreStage::slice);
    }
    knownGeneration = model.getSliceGeneration();

    // どちらかのチェーンで処理を選ぶと、もう片方の選択を外し、PROCESS のその帯に印を付ける
    // 処理を選んだらキーを取り、選択が外れたら返す（D-072）
    sourcePanel.onSelect = [this](int index) {
        if (index >= 0)
            slicePanel.select(-1);
        process.setSelected(PreStage::source, index);
        if (index >= 0)
            takeKeys();
        else if (slicePanel.getSelected() < 0)
            releaseKeys();
    };
    slicePanel.onSelect = [this](int index) {
        if (index >= 0)
            sourcePanel.select(-1);
        process.setSelected(PreStage::slice, index);
        if (index >= 0)
            takeKeys();
        else if (sourcePanel.getSelected() < 0)
            releaseKeys();
    };
    // PROCESS の帯の見出しをクリック：その段の一覧の行を選ぶ
    process.onSelect = [this](PreStage stage, int index) {
        (stage == PreStage::source ? sourcePanel : slicePanel).select(index);
        (stage == PreStage::source ? slicePanel : sourcePanel).select(-1);
        takeKeys();
    };
    // 足す・消す・並べ替え・オンオフのあとは、帯が古いステップを指すので作り直す
    // 足した処理には uid を振り、消して相手が 1 つになった組は外す
    sourcePanel.onChanged = [this] { linksChanged(); };
    slicePanel.onChanged = [this] { linksChanged(); };
    slicePanel.onStepSlice = [this](int delta) { stepSlice(delta); };
    analysis.onSliceClicked = [this](int index) { selectSlice(index); };
    // 帯で設定を変えた：Linked なら同じ組の処理すべてに写し、見えているほかの帯も読み直す（D-073）
    process.onEdited = [this](PreStage stage, int index) {
        if (auto* chain = chainFor(stage); chain != nullptr && index >= 0 && index < chain->size())
        {
            const auto& step = chain->step(index);
            if (step.link != 0)
            {
                prelinks::syncFrom(allChains(), step);
                process.refreshValues(&step);
            }
        }
        updateAnalysis();
    };
    const auto countLinks = [this](const PreStep& step) { return prelinks::linkCount(allChains(), step.link); };
    // 右クリックのメニュー（行も帯の見出しも同じ中身。設計書 §4.2）
    sourcePanel.onRowMenu = [this](int index) {
        showStepMenu(PreStage::source, index, sourcePanel);
        return true;
    };
    slicePanel.onRowMenu = [this](int index) {
        showStepMenu(PreStage::slice, index, slicePanel);
        return true;
    };
    process.onHeaderMenu = [this](PreStage stage, int index) { showStepMenu(stage, index, process); };
    sourcePanel.linkCountOf = countLinks;
    slicePanel.linkCountOf = countLinks;
    process.linkCountOf = countLinks;
    // PROCESS の帯の並べ替え：その段の一覧で並べ替える（選択も処理を追いかけ、帯は作り直される）
    process.onMove = [this](PreStage stage, int from, int insertIndex) {
        (stage == PreStage::source ? sourcePanel : slicePanel).moveStep(from, insertIndex);
    };
    process.onToggled = [this] {
        // 帯の電源で変えたオンオフを、一覧の電源の表示にも出す（同じチェーンを渡すと行を描き直して選択を保つ）
        sourcePanel.setChain(&source);
        slicePanel.setChain(slicePanel.getChain());
        updateAnalysis();
    };

    prelinks::assignUids(allChains(), nextUid);
    sourcePanel.setChain(&source);
    syncSlice();
}

// ---- コピー・貼り付け・Linked ----
std::vector<PreChain*> PrePage::allChains()
{
    std::vector<PreChain*> list { &source };
    for (auto& [index, chain] : slices)
        list.push_back(&chain);
    return list;
}

PreChain* PrePage::chainFor(PreStage stage)
{
    return stage == PreStage::source ? &source : slicePanel.getChain();
}

void PrePage::linksChanged()
{
    const auto chains = allChains();
    prelinks::assignUids(chains, nextUid);
    prelinks::dropLonely(chains);
    // 同じチェーンを渡すと、選択を保ったまま行を描き直す
    sourcePanel.setChain(&source);
    slicePanel.setChain(slicePanel.getChain());
    updateProcess();
}

int PrePage::insertAndSelect(PreStage stage, int at, PreStep step)
{
    auto* chain = chainFor(stage);
    if (chain == nullptr)
        return 0;
    at = juce::jlimit(0, chain->size(), at);
    step.uid = 0;   // 新しい処理として番号を振り直す
    chain->insert(at, std::move(step));
    linksChanged();
    const int uid = chain->step(at).uid;
    auto& panel = panelFor(stage);
    panel.select(at);
    if (panel.onSelect)
        panel.onSelect(at);
    return uid;
}

void PrePage::copyStep(PreStage stage, int index)
{
    auto* chain = chainFor(stage);
    if (chain == nullptr || index < 0 || index >= chain->size())
        return;
    prelinks::assignUids(allChains(), nextUid);
    clipboard = { true, chain->step(index), chain->step(index).uid };
}

bool PrePage::canPaste(PreStage stage) const
{
    return clipboard.has && isAllowed(clipboard.step.op, stage);
}

bool PrePage::canPasteToAllSlices() const
{
    return canPaste(PreStage::slice);
}

void PrePage::pasteStep(PreStage stage, int afterIndex, bool linked)
{
    auto* chain = chainFor(stage);
    if (chain == nullptr || ! canPaste(stage))
        return;
    auto step = clipboard.step;
    step.link = 0;
    auto* source = linked ? prelinks::pasteSource(allChains(), clipboard) : nullptr;
    if (source != nullptr)
    {
        step.params = source->params;   // 組の今の設定（コピーしたあとに元を変えていても揃える）
        step.link = prelinks::linkForPaste(allChains(), clipboard);
    }
    const int uid = insertAndSelect(stage, afterIndex < 0 ? chain->size() : afterIndex + 1, std::move(step));
    // 元が消えていたら、貼った処理を新しい元にする（続けて Paste Linked した処理と組になる）
    if (linked && source == nullptr)
        clipboard.sourceUid = uid;
}

void PrePage::duplicateStep(PreStage stage, int index, bool linked)
{
    auto* chain = chainFor(stage);
    if (chain == nullptr || index < 0 || index >= chain->size())
        return;
    auto& original = chain->step(index);
    if (linked && original.link == 0)
        original.link = prelinks::newLink(allChains());
    auto step = original;
    step.link = linked ? original.link : 0;
    insertAndSelect(stage, index + 1, std::move(step));
}

void PrePage::pasteToAllSlices(bool linked)
{
    if (! canPasteToAllSlices())
        return;
    if (model.getSliceGeneration() != knownGeneration)
        syncSlice();   // 分け直したあとなら、先に古いスライスのチェーンを消す
    // 組は 1 回の操作で 1 つ（元があれば元の組と、組の今の設定。元が消えていれば新しい組）
    auto* source = linked ? prelinks::pasteSource(allChains(), clipboard) : nullptr;
    auto pasted = clipboard.step;
    pasted.uid = 0;
    pasted.link = 0;
    if (source != nullptr)
    {
        pasted.params = source->params;
        pasted.link = prelinks::linkForPaste(allChains(), clipboard);
    }
    else if (linked)
    {
        pasted.link = prelinks::newLink(allChains());
    }
    for (int i = 0; i < model.size(); ++i)
    {
        auto& chain = slices[i];
        chain.insert(chain.size(), pasted);
    }
    linksChanged();
    // 元が消えていたら、最初のスライスに貼った処理を新しい元にする
    if (linked && source == nullptr && slices[0].size() > 0)
        clipboard.sourceUid = slices[0].step(slices[0].size() - 1).uid;
}

void PrePage::makeUnique(PreStage stage, int index)
{
    auto* chain = chainFor(stage);
    if (chain == nullptr || index < 0 || index >= chain->size())
        return;
    chain->step(index).link = 0;
    linksChanged();
}

bool PrePage::canApplyToOtherSlices(int index)
{
    auto* chain = slicePanel.getChain();
    return chain != nullptr && index >= 0 && index < chain->size() && model.size() > 1;
}

void PrePage::applyToOtherSlices(int index, bool linked)
{
    if (model.getSliceGeneration() != knownGeneration)
        syncSlice();   // 分け直したあとなら、先に古いスライスのチェーンを消す（選んでいた処理もなくなる）
    if (! canApplyToOtherSlices(index))
        return;
    const int current = model.getSelected();
    auto& original = slicePanel.getChain()->step(index);
    if (linked && original.link == 0)
        original.link = prelinks::newLink(allChains());
    auto copy = original;
    copy.uid = 0;
    copy.link = linked ? original.link : 0;
    for (int i = 0; i < model.size(); ++i)
    {
        if (i == current)
            continue;
        auto& chain = slices[i];
        bool hasMember = false;
        for (int k = 0; k < chain.size() && linked; ++k)
            hasMember = hasMember || chain.step(k).link == copy.link;
        if (! hasMember)
            chain.insert(chain.size(), copy);
    }
    linksChanged();
}

juce::PopupMenu PrePage::stepMenu(PreStage stage, int index)
{
    auto* chain = chainFor(stage);
    const int count = chain != nullptr ? chain->size() : 0;
    const bool valid = index >= 0 && index < count;
    const auto id = [](StepMenuItem item) { return (int) item; };
    juce::PopupMenu menu;
    if (stage == PreStage::slice)
    {
        // よく使う方（Linked）を先頭に（2026-12-09 朝の要望「選択中の SLICE の FX をほかの SLICE にも」）
        const bool canApply = canApplyToOtherSlices(index);
        menu.addItem(id(StepMenuItem::applyLinkedToOtherSlices), "Apply Linked to Other Slices", canApply);
        menu.addItem(id(StepMenuItem::applyToOtherSlices), "Apply to Other Slices", canApply);
        menu.addSeparator();
    }
    menu.addItem(id(StepMenuItem::copy), "Copy", valid);
    menu.addItem(id(StepMenuItem::paste), "Paste", canPaste(stage));
    menu.addItem(id(StepMenuItem::pasteLinked), "Paste Linked", canPaste(stage));
    menu.addItem(id(StepMenuItem::duplicate), "Duplicate", valid);
    menu.addItem(id(StepMenuItem::duplicateLinked), "Duplicate Linked", valid);
    menu.addSeparator();
    menu.addItem(id(StepMenuItem::pasteToAllSlices), "Paste to All Slices", canPasteToAllSlices());
    menu.addItem(id(StepMenuItem::pasteLinkedToAllSlices), "Paste Linked to All Slices", canPasteToAllSlices());
    if (valid && chain->step(index).link != 0)
    {
        menu.addSeparator();
        menu.addItem(id(StepMenuItem::makeUnique), "Make Unique");
    }
    menu.addSeparator();
    menu.addItem(id(StepMenuItem::remove), "Remove", valid);
    menu.addItem(id(StepMenuItem::moveUp), "Move up", valid && index > 0);
    menu.addItem(id(StepMenuItem::moveDown), "Move down", valid && index < count - 1);
    return menu;
}

void PrePage::runStepMenu(PreStage stage, int index, int result)
{
    auto& panel = panelFor(stage);
    switch ((StepMenuItem) result)
    {
        case StepMenuItem::copy:                   copyStep(stage, index); break;
        case StepMenuItem::paste:                  pasteStep(stage, index, false); break;
        case StepMenuItem::pasteLinked:            pasteStep(stage, index, true); break;
        case StepMenuItem::duplicate:              duplicateStep(stage, index, false); break;
        case StepMenuItem::duplicateLinked:        duplicateStep(stage, index, true); break;
        case StepMenuItem::pasteToAllSlices:       pasteToAllSlices(false); break;
        case StepMenuItem::pasteLinkedToAllSlices: pasteToAllSlices(true); break;
        case StepMenuItem::makeUnique:             makeUnique(stage, index); break;
        case StepMenuItem::remove:                 panel.removeStep(index); break;
        case StepMenuItem::moveUp:                 panel.moveStep(index, index - 1); break;
        case StepMenuItem::moveDown:               panel.moveStep(index, index + 2); break;
        case StepMenuItem::applyLinkedToOtherSlices: applyToOtherSlices(index, true); break;
        case StepMenuItem::applyToOtherSlices:       applyToOtherSlices(index, false); break;
    }
    // メニューの項目のクリックで返ったキーを、選んでいる処理があれば取り直す（Copy のあとの Ctrl+V のため）
    if (sourcePanel.getSelected() >= 0 || slicePanel.getSelected() >= 0)
        takeKeys();
}

void PrePage::showStepMenu(PreStage stage, int index, juce::Component& target)
{
    stepMenu(stage, index).showMenuAsync(menuAtMouse(target),
                                         [safe = juce::Component::SafePointer<PrePage>(this), stage, index](int result) {
                                             if (safe != nullptr && result > 0)
                                                 safe->runStepMenu(stage, index, result);
                                         });
}

// ---- キー（D-072。D-016 の例外） ----
PrePage::~PrePage()
{
    juce::Desktop::getInstance().removeGlobalMouseListener(&keyRelease);
}

void PrePage::takeKeys()
{
    setWantsKeyboardFocus(true);
    if (isShowing())
    {
        rememberHostFocus(*this);   // 返すときに DAW の窓へ戻すため（D-016、HostFocus.h）
        grabKeyboardFocus();
    }
    if (! takingKeys)
        juce::Desktop::getInstance().addGlobalMouseListener(&keyRelease);
    takingKeys = true;
}

void PrePage::releaseKeys()
{
    if (! takingKeys)
        return;
    takingKeys = false;
    juce::Desktop::getInstance().removeGlobalMouseListener(&keyRelease);
    if (hasKeyboardFocus(true))
        giveAwayKeyboardFocus();
    setWantsKeyboardFocus(false);
    giveBackHostFocus(*this);   // JUCE の中の印を外すだけでは、Windows のフォーカスがプラグインの窓に残る
}

void PrePage::releaseKeysIfOutside(const juce::MouseEvent& e)
{
    auto* c = e.eventComponent;
    // 別の窓（右クリックのメニューの窓など）のクリックでは返さない。メニューの項目は runStepMenu が決める
    if (c != nullptr && c->getTopLevelComponent() != getTopLevelComponent())
        return;
    const auto within = [c](juce::Component& area) { return c == &area || area.isParentOf(c); };
    if (c != nullptr && (within(sourcePanel) || within(slicePanel) || process.isOnHeader(e)))
        return;
    releaseKeys();
}

bool PrePage::keyPressed(const juce::KeyPress& key)
{
    if (! takingKeys)
        return false;
    if (key == juce::KeyPress::escapeKey)
    {
        releaseKeys();
        return true;
    }
    const bool fromSource = sourcePanel.getSelected() >= 0;
    const auto stage = fromSource ? PreStage::source : PreStage::slice;
    const int index = panelFor(stage).getSelected();
    const auto command = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress('c', command, 0))
        copyStep(stage, index);
    else if (key == juce::KeyPress('v', command, 0))
        pasteStep(stage, index, false);
    else if (key == juce::KeyPress('v', juce::ModifierKeys(command | juce::ModifierKeys::shiftModifier), 0))
        pasteStep(stage, index, true);
    else if (key == juce::KeyPress('d', command, 0))
        duplicateStep(stage, index, false);
    else
        return false;   // ほかのキーは DAW に渡す
    return true;
}

juce::String PrePage::sliceTitle() const
{
    return model.isWhole() ? juce::String("REGION") : "SLICE " + juce::String(model.getSelected() + 1);
}

void PrePage::syncSlice()
{
    if (model.getSliceGeneration() != knownGeneration)
    {
        // 分け直した（D-024）：スライスごとのチェーンは番号が合わなくなるので消す
        slicePanel.setChain(nullptr);
        slices.clear();
        knownGeneration = model.getSliceGeneration();
        // 消えたスライスにいた相手を失った組は外す（SOURCE の処理の印が残らないように）
        prelinks::dropLonely(allChains());
        sourcePanel.repaint();
    }
    const int index = model.getSelected();
    slicePanel.setChain(&slices[index]);
    slicePanel.setSliceLabel(sliceTitle());
    // スライスを替えて選択が外れたら、キーを DAW に返す（D-072）
    if (sourcePanel.getSelected() < 0 && slicePanel.getSelected() < 0)
        releaseKeys();
    updateProcess();
}

void PrePage::stepSlice(int delta)
{
    selectSlice(model.getSelected() + delta);
}

void PrePage::selectSlice(int index)
{
    const int before = model.getSelected();
    model.select(index);
    if (model.getSelected() == before)
        return;
    syncSlice();
    analysis.repaint();
    if (sliceChanged)
        sliceChanged();
}

void PrePage::updateProcess()
{
    process.setChains(&source, slicePanel.getChain(), sliceTitle());
    // 帯の印は一覧の選択に合わせる（並べ替え・消したあとも、一覧が選んでいる処理を指す）
    if (sourcePanel.getSelected() >= 0)
        process.setSelected(PreStage::source, sourcePanel.getSelected());
    else
        process.setSelected(PreStage::slice, slicePanel.getSelected());
    updateAnalysis();
}

void PrePage::updateAnalysis()
{
    // 寄せたあとのピッチ曲線：選んでいるスライスのチェーンの、最初のオンの Pitch Flatten の設定で描く
    // （全部の帯が見えるので、選んだかどうかに左右されないようにした。設計書の私の判断）
    const PreStep* flattenStep = nullptr;
    if (auto* chain = slicePanel.getChain(); chain != nullptr)
        for (int i = 0; i < chain->size() && flattenStep == nullptr; ++i)
            if (chain->step(i).op == PreOp::pitchFlatten && chain->step(i).enabled)
                flattenStep = &chain->step(i);
    if (flattenStep != nullptr)
    {
        pitchflatten::Params params;
        params.fromVar(flattenStep->params);
        analysis.showFlatten(&params);
    }
    else
    {
        analysis.showFlatten(nullptr);
    }

    bool normalized = false;
    for (int i = 0; i < source.size(); ++i)
        normalized = normalized || (source.step(i).op == PreOp::normalize && source.step(i).enabled);
    analysis.setNormalized(normalized);
}

void PrePage::visibilityChanged()
{
    if (isVisible())
        syncSlice();
    else
        releaseKeys();   // ほかのページへ移ったら DAW に返す
}

juce::var PrePage::saveState() const
{
    juce::Array<juce::var> list;
    for (auto& [index, chain] : slices)
    {
        if (chain.size() == 0)
            continue;
        auto* item = new juce::DynamicObject();
        item->setProperty("slice", index);
        item->setProperty("chain", chain.toVar());
        list.add(juce::var(item));
    }
    auto* o = new juce::DynamicObject();
    o->setProperty("source", source.toVar());
    o->setProperty("slices", list);
    o->setProperty("generation", knownGeneration);
    return juce::var(o);
}

void PrePage::loadState(const juce::var& state)
{
    if (! state.isObject())
        return;
    // 部品が古いチェーンを指したままにならないよう、先に外す
    process.setChains(nullptr, nullptr, {});
    sourcePanel.setChain(nullptr);
    slicePanel.setChain(nullptr);

    source.fromVar(state["source"]);
    slices.clear();
    if (auto* list = state["slices"].getArray())
        for (auto& item : *list)
            slices[(int) item["slice"]].fromVar(item["chain"]);
    knownGeneration = (int) state["generation"];
    prelinks::assignUids(allChains(), nextUid);

    sourcePanel.setChain(&source);
    syncSlice();
}

void PrePage::paint(juce::Graphics& g)
{
    paintPanelSurfaces(g, *this);
}

void PrePage::resized()
{
    using namespace layout;
    // 2026-12-09 のユーザーの図：左の列の上から下までが PROCESS、右の上に SOURCE CHAIN と SLICE CHAIN を左右に、
    // 右の下に横長の ANALYSIS（高さは MAIN の下段と同じ）
    auto area = getLocalBounds().reduced(margin);
    process.setBounds(area.removeFromLeft(preProcessColumn));
    area.removeFromLeft(gap);
    analysis.setBounds(area.removeFromBottom(lowerRow));
    area.removeFromBottom(gap);
    const int half = (area.getWidth() - gap) / 2;   // 割り切れないときは SLICE を広く
    sourcePanel.setBounds(area.removeFromLeft(half));
    area.removeFromLeft(gap);
    slicePanel.setBounds(area);
}
} // namespace madizer::gui
