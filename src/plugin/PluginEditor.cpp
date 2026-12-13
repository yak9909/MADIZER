#include "plugin/PluginEditor.h"
#include "gui/Demo.h"
#include "gui/HostFocus.h"
#include "gui/Layout.h"
#include "gui/Palette.h"
#include "gui/Widgets.h"
#include "plugin/Parameters.h"
#include "plugin/PluginProcessor.h"
#include "core/LoopCandidates.h"
#include "core/PeriodGrain.h"
#include "core/Slicing.h"

#include <cmath>
#include <limits>

namespace
{
// 高さの名前とセント（例 "A2 -12c"）。ノート 60 を C3 と呼ぶ（画面の鍵盤と同じ）
juce::String pitchName(float hz)
{
    const double note = 69.0 + 12.0 * std::log2(hz / 440.0);
    const int nearest = juce::roundToInt(note);
    const int cents = juce::roundToInt((note - nearest) * 100.0);
    return juce::MidiMessage::getMidiNoteName(nearest, true, true, 3) + (cents >= 0 ? " +" : " ") + juce::String(cents) + "c";
}
} // namespace

MadizerAudioProcessorEditor::MadizerAudioProcessorEditor(MadizerAudioProcessor& processor)
    : AudioProcessorEditor(processor), owner(processor)
{
    setLookAndFeel(&lookAndFeel);

    addAndMakeVisible(header);
    for (auto* page : pages)
        addChildComponent(page);
    addAndMakeVisible(bottom);
    addChildComponent(cropWindow);

    header.tabs.onChange = [this](int index) { showPage(index); };
    header.ab.onChange = [this](int slot) { switchAb(slot); };
    header.copy.onClick = [this] { copySettings(); };
    header.paste.onClick = [this] { pasteSettings(); };
    showPage(0);

    setSize(madizer::gui::layout::windowW, madizer::gui::layout::windowH);

    // 値・文字列の入力中以外はキーボード入力を受け取らない（D-016）
    madizer::gui::disableKeyboardFocus(*this);

    // レイヤー（M6b）：替えたら LAYER のつまみをつなぎ直し、PRE の中身を出し入れする。写しを戻す前につなぐ
    defaultPreState = prePage.saveState();
    mainPage.onLayerChanged = [this](int oldLayer, int newLayer) { layerChanged(oldLayer, newLayer); };

    // ---- プロセッサとのつなぎ（D-080）。順番が大事：写しを戻す → つなぐ（パラメータの値が部品に入る） ----
    restoreSnapshot();
    attachParameters();
    updateLayerRows();
    bridge = std::make_unique<ParamBridge>(owner.getState(), mainPage.getEnvPanel());
    updateAnalysisViews();
    lastSnapshotJson = juce::JSON::toString(snapshot(), true);
    showMaterial();

    // 画面から読み込んだときは、切り取り窓を開き、閉じてから解析を頼む（設計書 §3-6）
    mainPage.getWaveform().onFileChosen = [this](const juce::File& file) {
        if (owner.loadMaterialFile(file, false, shownLayer()))
        {
            resliceOnAnalysis[(size_t) shownLayer()] = true;
            openCropWindow();
        }
    };
    mainPage.getWaveform().onCropRequested = [this] { openCropWindow(); };
    mainPage.getSequencePanel().onPositionChosen = [this](int step) { owner.setSequencePosition(step); };
    cropWindow.onApply = [this](juce::Range<juce::int64> range) {
        const int layer = shownLayer();
        if (range != owner.getMaterialCrop(layer))
            resliceOnAnalysis[(size_t) layer] = true;   // 切り直したら、前の区切りは別の音を指すので分け直す
        owner.setMaterialCrop(range.getStart(), range.getEnd(), layer);
    };
    cropWindow.onCancel = [this] {
        // 最初の読み込みで取り消したときは全体のまま。まだ解析していなければ頼む
        const int layer = shownLayer();
        if (!owner.isAnalysing(layer) && owner.getAnalysis(layer) == nullptr)
            owner.requestAnalysis(layer);
    };
    // 出しているレイヤーのものだけを画面に出す。ほかのレイヤーの分け直しは、そのレイヤーを出したときに行う
    owner.onMaterialChanged = [this](int layer) {
        updateLayerRows();
        if (layer != shownLayer())
            return;
        showMaterial();
        updateAnalysisViews();
    };
    owner.onAnalysisChanged = [this](int layer) {
        if (layer != shownLayer())
            return;
        showMaterial();   // 見出しの ANALYZING・代表ピッチ
        updateAnalysisViews();
        resliceIfPending();
    };
    owner.onSnapshotRestored = [this] {
        // 状態を戻したあと（DAW がプロジェクトを開いた）：つなぎを外してから写しを戻し、つなぎ直す。
        // 切り取り窓は前の素材の長さと波形を持っているので、開いていたら閉じる
        cropWindow.dismiss();
        sliderAttachments.clear();
        layerAttachments.clear();
        for (auto& a : powerAttachments)
            a.reset();
        voicesAttachment.reset();
        playbackAttachment.reset();
        stretchAttachment.reset();
        grainAttachment.reset();
        grainSyncAttachment.reset();
        layerButtonAttachments.clear();
        waveAttachment.reset();
        restoreSnapshot();
        attachParameters();
        updateLayerRows();
        bridge->pullFromParameters();
        updateAnalysisViews();   // 戻したスライスの範囲で、ループ候補を選び直す
        lastSnapshotJson = juce::JSON::toString(snapshot(), true);
    };
    bottom.onPitchWheel = [this](double value) {
        const int wheel = juce::jlimit(0, 16383, juce::roundToInt((value + 1.0) * 8192.0));
        owner.postGuiMidi(juce::MidiMessage::pitchWheel(1, wheel));
    };
    bottom.onModWheel = [this](double value) {
        owner.postGuiMidi(juce::MidiMessage::controllerEvent(1, 1, juce::jlimit(0, 127, juce::roundToInt(value * 127.0))));
    };
    pushRegionMap();
    pushModMap();
    startTimer(50);
}

void MadizerAudioProcessorEditor::timerCallback()
{
    pushRegionMap();
    pushModMap();
    pushPreSpecs();
    updateLayerRows();
    mainPage.getSequencePanel().setPosition(owner.getSequencePosition());
    mainPage.getWaveform().setPlayhead(owner.getPlayhead(shownLayer()));
    updatePlaybackOverlay();
    if (++timerTicks % 20 == 0)
        storeSnapshot();
}

// 再生方式に合わせて SAMPLE の波形に重ねるもの（⑦）：PSOLA は周期の位置とピッチ、Wavetable はフレームの区切り、GRAIN は SPRAY の範囲
void MadizerAudioProcessorEditor::updatePlaybackOverlay()
{
    namespace params = madizer::params;
    using Overlay = madizer::gui::WaveformView::PlaybackOverlay;
    const int layer = shownLayer();
    auto& state = owner.getState();
    const auto value = [&](const char* id) { return state.getRawParameterValue(params::layerId(id, layer))->load(); };
    const int method = juce::roundToInt(value(params::playback));
    Overlay o;
    const auto analysis = owner.getAnalysis(layer);
    const double n = (double) owner.getMaterialLength(layer);
    const bool grainUsable = method >= 0 && method <= 2;   // GRAIN は Resample・PSOLA・Resynth（2026-12-13）
    if (grainUsable && value(params::grain) >= 0.5f && value(params::grainPeriod) >= 0.5f && n > 0.0)
    {
        // GRAIN の PERIOD：ゾーン（決めていなければ、鳴らすときと同じく一番長い有声の区間）
        o.mode = Overlay::grainZone;
        const auto& model = mainPage.getModel();
        if (model.hasGrainZone())
        {
            o.zoneStart = model.getGrainZoneStart();
            o.zoneEnd = model.getGrainZoneEnd();
        }
        else if (analysis != nullptr && analysis->numSamples > 0)
        {
            const auto [from, to] = madizer::PeriodGrain::defaultZone(*analysis);
            o.zoneStart = (float) (from / analysis->numSamples);
            o.zoneEnd = (float) (to / analysis->numSamples);
            o.zoneAuto = true;
        }
    }
    else if (grainUsable && value(params::grain) >= 0.5f && n > 0.0)
    {
        o.mode = Overlay::grain;
        const double rate = analysis != nullptr ? analysis->sampleRate : 44100.0;
        o.spray = (float) ((double) value(params::grainSpray) * 0.001 * rate / n);
    }
    else if (method == 2)
    {
        // Resynth：倍音の動き（D-109。解析が届くまではなし）
        o.mode = Overlay::resynth;
        if (analysis != nullptr && analysis->harmonic != nullptr && analysis->numSamples == (int) n)
            o.harmonics = analysis->harmonic;
    }
    else if (method == 0 && value(params::stretch) >= 0.5f)
        o.mode = Overlay::stretch;
    else if (method == 1 && analysis != nullptr && analysis->numSamples > 0)
    {
        o.mode = Overlay::psola;
        const double total = (double) analysis->numSamples;
        const auto& times = analysis->pitchMarkTimes;
        o.marks.reserve(times.size());
        for (double t : times)
            o.marks.push_back((float) (t / total));
        o.pitchHz = analysis->f0;
        o.frameStep = (float) (analysis->framePeriodSec * analysis->sampleRate / total);
    }
    else if (method == 3 && value(params::wave) < 0.5f)
    {
        o.mode = Overlay::wavetable;
        if (const auto table = owner.getMaterialWavetable(layer); table != nullptr && analysis != nullptr && analysis->numSamples > 0)
            for (double source : table->frameSources)
                o.frames.push_back((float) (source / (double) analysis->numSamples));
    }
    mainPage.getWaveform().setPlaybackOverlay(std::move(o));
}

void MadizerAudioProcessorEditor::pushRegionMap()
{
    // 位置は伸び縮みの印を無視した素材の割合（D-076 の伸ばし方は M4 で決める）。
    // 素材がないときは送らない（画面の見本のスライスで、保存した並びを消さないため）
    const int layer = shownLayer();
    const auto n = owner.getMaterialLength(layer);
    if (n <= 0)
        return;
    using madizer::gui::SliceSettings;
    const auto& model = mainPage.getModel();
    const auto at = [n](float t) { return (juce::int64) std::llround((double) juce::jlimit(0.0f, 1.0f, t) * (double) n); };
    madizer::RegionMap map;
    map.sliced = !model.isWhole();
    for (const auto& m : model.getStretchMarkers())   // 伸び縮みの印（割合 → サンプル）
        map.stretch.push_back({ (double) m.source * (double) n, (double) m.position * (double) n });
    if (model.hasGrainZone())   // GRAIN の PERIOD のゾーン（割合 → サンプル）
    {
        map.grainZoneStart = (double) model.getGrainZoneStart() * (double) n;
        map.grainZoneEnd = (double) model.getGrainZoneEnd() * (double) n;
    }
    const auto analysis = owner.getAnalysis(layer);
    for (int i = 0; i < model.size(); ++i)
    {
        const auto& region = model.region(i);
        const auto& s = region.settings;
        madizer::RegionSpec r;
        r.start = model.isWhole() ? 0 : at(region.start);
        r.end = model.isWhole() ? n : at(region.end);
        r.playStart = at(region.playStart);
        const bool hasLoop = s.loop != SliceSettings::loopOff && s.loopEnd > s.loopStart;
        r.loop = !hasLoop ? madizer::RegionSpec::Loop::off
                          : (s.loopDir == 1 ? madizer::RegionSpec::Loop::pingPong : madizer::RegionSpec::Loop::forward);
        r.loopStart = at(s.loopStart);
        r.loopEnd = at(s.loopEnd);
        r.loopFade = s.loopFade;
        r.trigger = s.end == 1;
        r.exitLoopOnRelease = s.noteOff == 1;
        r.key = 60 + s.key;
        r.tuneSemitones = s.tune;
        r.volumeDb = s.volume;
        r.pan = s.pan;
        r.envSet = s.envSet;
        if (analysis != nullptr)   // 近い音高・順番でキーの高さに合わせる基準（解析がまだなら 0：C3 が元の高さ）
            r.pitchHz = madizer::representativePitch(*analysis, (int) r.start, (int) r.end);
        map.regions.push_back(r);
        if (model.isWhole())
            break;
    }
    const auto b = mainPage.getEnvPanel().getSet(1);
    map.envB = { (float) b.attack / 1000.0f, (float) b.decay / 1000.0f, (float) b.sustain, (float) b.release / 1000.0f,
                 (float) b.attackCurve, (float) b.decayCurve, (float) b.releaseCurve };
    owner.setRegionMap(map, layer);   // 同じなら何もしない
}

// PRE のチェーン（D-110）：レイヤーごとに、PRE の画面の状態（表示中のレイヤーは画面、ほかは預かり）から、オンの処理だけを送る
madizer::PreSpec MadizerAudioProcessorEditor::preSpecFromState(const juce::var& state)
{
    const auto steps = [](const juce::var& chain) {
        std::vector<madizer::PreStepSpec> out;
        if (const auto* list = chain.getArray())
            for (const auto& item : *list)
            {
                const int op = (int) item["op"];
                if ((bool) item["on"] && op >= 0 && op <= (int) madizer::PreOpId::breath)
                    out.push_back({ op, item["params"] });
            }
        return out;
    };
    madizer::PreSpec spec;
    if (! state.isObject())
        return spec;
    spec.source = steps(state["source"]);
    if (const auto* list = state["slices"].getArray())
        for (const auto& item : *list)
            if (auto chain = steps(item["chain"]); ! chain.empty())
                spec.slices[(int) item["slice"]] = std::move(chain);
    return spec;
}

void MadizerAudioProcessorEditor::pushPreSpecs()
{
    for (int l = 0; l < 4; ++l)
    {
        const auto state = l == shownLayer() ? prePage.saveState()
                                             : (preStates[(size_t) l].isVoid() ? defaultPreState : preStates[(size_t) l]);
        owner.setPreSpec(preSpecFromState(state), l);   // 同じなら何もしない
    }
    // SAMPLE の見出しの PROCESSING（作り直し始め・終わりで出し入れする）
    if (const bool processing = owner.isPreProcessing(shownLayer()); processing != preProcessingShown)
    {
        preProcessingShown = processing;
        showMaterial();
    }
}

void MadizerAudioProcessorEditor::pushModMap()
{
    // MATRIX の行（バイパスと、エンジンに対応のないつなぐ先は入れない）と LFO 1〜6。素材がなくても送る（内蔵波形は鳴る）
    madizer::ModMap map;
    for (const auto& link : modulationHub.matrix.all())
    {
        if (link.bypass)
            continue;
        const auto source = madizer::modSourceFromName(link.source);
        const auto target = madizer::modTargetFromName(link.target);
        if (source && target)
            map.links.push_back({ *source, *target, (float) link.amount, link.bipolar });
    }
    auto& lfoPanel = mainPage.getLfoPanel();
    for (int i = 0; i < (int) map.lfos.size(); ++i)
    {
        auto& spec = map.lfos[(size_t) i];
        const auto& shape = lfoPanel.shapeOf(i);
        for (int k = 0; k < madizer::lfoTableSize; ++k)
            spec.table[(size_t) k] = (float) shape.valueAt((double) k / madizer::lfoTableSize);
        spec.table[madizer::lfoTableSize] = (float) shape.point(shape.numPoints() - 1).y;   // 形の終わり（Envelope で止まる値）
        const auto t = lfoPanel.timingOf(i);
        spec.mode = juce::jlimit(0, 2, t.mode);
        spec.timing = juce::jlimit(0, 3, t.timing);
        spec.rateHz = (float) t.hz;
        spec.division = juce::roundToInt(t.division);
        spec.fadeMs = (float) t.fade;
        spec.delayMs = (float) t.delay;
    }
    // ENV 2〜4（画面は ms）
    for (int i = 0; i < (int) map.envs.size(); ++i)
    {
        const auto e = mainPage.getEnvPanel().getSet(madizer::gui::EnvPanel::firstModEnv + i);
        map.envs[(size_t) i] = { (float) e.attack / 1000.0f, (float) e.decay / 1000.0f, (float) e.sustain, (float) e.release / 1000.0f,
                                 (float) e.attackCurve, (float) e.decayCurve, (float) e.releaseCurve };
    }
    // 鳴らし方のモードと順番のステップ列（全体で 1 つ。M6c）
    map.hasPlayMode = true;
    map.mode = (madizer::PlayMode) juce::jlimit(0, 2, mainPage.getSequencePanel().getMode());
    map.steps = mainPage.getModel().steps;
    map.sequenceToKey = mainPage.getModel().sequenceToKey;
    // ENV 1 のセット B（全レイヤーで共通。M6b）
    const auto b = mainPage.getEnvPanel().getSet(1);
    map.hasEnvB = true;
    map.envB = { (float) b.attack / 1000.0f, (float) b.decay / 1000.0f, (float) b.sustain, (float) b.release / 1000.0f,
                 (float) b.attackCurve, (float) b.decayCurve, (float) b.releaseCurve };
    owner.setModMap(map);   // 同じなら何もしない
}

MadizerAudioProcessorEditor::~MadizerAudioProcessorEditor()
{
    stopTimer();
    storeSnapshot();
    owner.onMaterialChanged = nullptr;
    owner.onAnalysisChanged = nullptr;
    owner.onSnapshotRestored = nullptr;
    setLookAndFeel(nullptr);
}

// ---- プロセッサとのつなぎ（D-080） ----
void MadizerAudioProcessorEditor::attachParameters()
{
    namespace params = madizer::params;
    auto& state = owner.getState();
    const auto attach = [&](madizer::gui::Knob& knob, const juce::String& id) {
        sliderAttachments.push_back(std::make_unique<juce::SliderParameterAttachment>(*state.getParameter(id), knob.getSlider()));
    };
    attachLayerParameters();
    for (int l = 0; l < 4; ++l)
        powerAttachments[(size_t) l] = std::make_unique<juce::ButtonParameterAttachment>(
            *state.getParameter(params::layerOnId(l)), mainPage.getLayerList().getPower(l));
    attach(*header.master, params::master);
    for (int i = 0; i < 8; ++i)
        attach(bottom.getMacros().knob(i), params::macroId(i));
    voicesAttachment = std::make_unique<juce::ComboBoxParameterAttachment>(*state.getParameter(params::voices), bottom.getVoices());
}

void MadizerAudioProcessorEditor::attachLayerParameters()
{
    namespace params = madizer::params;
    auto& state = owner.getState();
    auto& panel = mainPage.getLayerPanel();
    const int layer = shownLayer();
    layerAttachments.clear();
    playbackAttachment.reset();
    stretchAttachment.reset();
    grainAttachment.reset();
    grainSyncAttachment.reset();
    layerButtonAttachments.clear();
    waveAttachment.reset();
    for (auto id : { params::grainSize, params::grainDensity, params::grainSpray, params::grainPitch, params::grainPan, params::grainRandom,
                     params::grainMelt, params::grainBreath, params::grainHuman, params::grainSeamWidth, params::grainLayers, params::grainWidth })
        layerAttachments.push_back(std::make_unique<juce::SliderParameterAttachment>(*state.getParameter(params::layerId(id, layer)),
                                                                                     panel.knob(id).getSlider()));
    for (auto id : { params::oct, params::sem, params::fin, params::crs, params::vol, params::pan, params::unison,
                     params::detune, params::spread, params::randomStart, params::blend, params::speed, params::formantKeep,
                     params::formantShift, params::frame, params::scan, params::resynthHarmonics, params::resynthNoise })
        layerAttachments.push_back(std::make_unique<juce::SliderParameterAttachment>(*state.getParameter(params::layerId(id, layer)),
                                                                                     panel.knob(id).getSlider()));
    playbackAttachment = std::make_unique<juce::ComboBoxParameterAttachment>(*state.getParameter(params::layerId(params::playback, layer)),
                                                                             panel.getPlayback());
    waveAttachment = std::make_unique<juce::ComboBoxParameterAttachment>(*state.getParameter(params::layerId(params::wave, layer)),
                                                                         panel.getWave());
    stretchAttachment = std::make_unique<juce::ButtonParameterAttachment>(*state.getParameter(params::layerId(params::stretch, layer)),
                                                                          panel.getStretch());
    grainAttachment = std::make_unique<juce::ButtonParameterAttachment>(*state.getParameter(params::layerId(params::grain, layer)),
                                                                        panel.getGrain());
    grainSyncAttachment = std::make_unique<juce::ButtonParameterAttachment>(*state.getParameter(params::layerId(params::grainSync, layer)),
                                                                            panel.getGrainSync());
    layerButtonAttachments.push_back(std::make_unique<juce::ButtonParameterAttachment>(
        *state.getParameter(params::layerId(params::grainPeriod, layer)), panel.getGrainPeriod()));
    layerButtonAttachments.push_back(std::make_unique<juce::ButtonParameterAttachment>(
        *state.getParameter(params::layerId(params::grainSeam, layer)), panel.getGrainSeam()));
}

void MadizerAudioProcessorEditor::layerChanged(int oldLayer, int newLayer)
{
    // PRE の中身をレイヤーごとに出し入れする（A/B で戻している間は、PRE は後で写しから戻すので写さない）
    if (! restoringState)
    {
        preStates[(size_t) oldLayer] = prePage.saveState();
        const auto next = preStates[(size_t) newLayer];
        prePage.loadState(next.isVoid() ? defaultPreState : next);
        preStates[(size_t) newLayer] = juce::var();
        attachLayerParameters();
    }
    else
    {
        // 写しを戻している間はつながない：このあと部品に写しの値を入れるので、つないでいるとパラメータに書いてしまう
        // （画面を開くときはパラメータが正。D-080）。つなぐのは applyState の終わりか attachParameters
        layerAttachments.clear();
        playbackAttachment.reset();
        stretchAttachment.reset();
        grainAttachment.reset();
        grainSyncAttachment.reset();
        layerButtonAttachments.clear();
        waveAttachment.reset();
    }
    showMaterial();
    updateAnalysisViews();
    updateLayerRows();
    resliceIfPending();
}

void MadizerAudioProcessorEditor::resliceIfPending()
{
    // 画面から読み込んだ（切り直した）素材は、最初の解析が届いたら今の分け方で分け直す（見本の区切りを残さない）。
    // プロジェクトを開いたときは分け直さない（保存したスライスを消さないため）
    const int layer = shownLayer();
    if (resliceOnAnalysis[(size_t) layer] && owner.getAnalysis(layer) != nullptr)
    {
        resliceOnAnalysis[(size_t) layer] = false;
        mainPage.getWaveform().reslice();
    }
}

void MadizerAudioProcessorEditor::updateLayerRows()
{
    auto& list = mainPage.getLayerList();
    for (int l = 0; l < 4; ++l)
    {
        const auto file = owner.getMaterialFile(l);
        const int method = juce::roundToInt(owner.getState().getRawParameterValue(madizer::params::layerId(madizer::params::playback, l))->load());
        list.setRow(l, file != juce::File() ? file.getFileNameWithoutExtension() : juce::String("(empty)"),
                    madizer::params::playbackNames[juce::jlimit(0, 3, method)]);
    }
}

juce::var MadizerAudioProcessorEditor::snapshot()
{
    return abSlots.toVar(captureState());
}

void MadizerAudioProcessorEditor::storeSnapshot()
{
    const auto snap = snapshot();
    const auto json = juce::JSON::toString(snap, true);
    if (json == lastSnapshotJson)
        return;
    owner.setEditorSnapshot(snap);
    lastSnapshotJson = json;
}

void MadizerAudioProcessorEditor::restoreSnapshot()
{
    const auto current = abSlots.fromVar(owner.getEditorSnapshot());
    if (!current.isVoid())
        applyState(current, false);
    header.ab.setSelected(abSlots.getActive());
}

void MadizerAudioProcessorEditor::showMaterial()
{
    // 文字は英語（D-059）。素材がないときは見本の波形のまま、読み込み方を出す
    const int layer = shownLayer();
    const auto file = owner.getMaterialFile(layer);
    juce::String name;
    if (owner.isMaterialLoaded(layer))
    {
        // 解析の様子（段階 2）：解析中、代表ピッチ（素材全体）、Harvest で求め直している間は REFINING
        name = file.getFileName();
        const auto analysis = owner.getAnalysis(layer);
        if (analysis == nullptr)
            name += owner.isAnalysing(layer) ? "  /  ANALYZING" : "";
        else
        {
            const float hz = madizer::representativePitch(*analysis, 0, analysis->numSamples);
            name += "  /  " + (hz > 0.0f ? pitchName(hz) : juce::String("NO PITCH"));
            if (owner.isAnalysing(layer))
                name += "  /  REFINING";
        }
        if (owner.isPreProcessing(layer))
            name += "  /  PROCESSING";   // PRE を作り直している（D-110）
    }
    else if (file != juce::File())
        name = "MISSING: " + file.getFileName();
    else
        name = "NO FILE - CLICK TO LOAD";
    mainPage.showMaterial(owner.getMaterialPeaks(900, layer), name);
    mainPage.getWaveform().setCropAvailable(owner.isMaterialLoaded(layer));
    // 拡大に合わせて描く波形の表（D-109）。素材が同じなら作り直さない
    const auto material = owner.getMaterial(layer);
    auto& waveform = mainPage.getWaveform();
    if (material == nullptr)
        currentPyramid = nullptr;
    else if (currentPyramid == nullptr || currentPyramid->source() != material.get())
        currentPyramid = std::make_shared<const madizer::WaveformPyramid>(material);
    waveform.setWaveSource(currentPyramid);
    // PRE の ANALYSIS（D-110）：処理後（鳴らしている素材）と、PRE を通しているときは処理前（元の素材）
    const auto base = owner.isPreApplied(layer) ? owner.getBaseMaterial(layer) : nullptr;
    if (base == nullptr)
        basePyramid = nullptr;
    else if (basePyramid == nullptr || basePyramid->source() != base.get())
        basePyramid = std::make_shared<const madizer::WaveformPyramid>(base);
    prePage.getAnalysisView().setWaveSources(basePyramid, currentPyramid);
    prePage.repaint();
}

void MadizerAudioProcessorEditor::showPage(int index)
{
    currentPage = juce::jlimit(0, (int) pages.size() - 1, index);
    for (int i = 0; i < (int) pages.size(); ++i)
        pages[(size_t) i]->setVisible(i == currentPage);
    header.tabs.setSelected(currentPage);
}

void MadizerAudioProcessorEditor::dragOperationEnded(const juce::DragAndDropTarget::SourceDetails&)
{
    modulationHub.dragging = {};
    modulationHub.changed();
    // ドラッグの写しが取ったキーボードのフォーカスを DAW の窓に返す（写しが消えてから。D-016）
    madizer::gui::giveBackHostFocusAsync(*this);
}

// ---- A/B（10 §3.9）----
// 見本にはまだパラメータの仕組み（本番の保存形式）がないので、画面の部品の値をそのまま集める。
// 部品の並びは変わらないので、集めた順に戻せばよい。部品の中だけにある状態（スライス、ENV のセット、
// LFO 1〜6）は StateHolder から、接続の一覧はハブから出し入れする。
namespace
{
bool skipsAb(juce::Component& c)
{
    return (bool) c.getProperties().getWithDefault("ab-skip", false);
}

void collectState(juce::Component& c, juce::Array<juce::var>& holders, juce::Array<juce::var>& values)
{
    if (skipsAb(c))
        return;
    if (auto* holder = dynamic_cast<madizer::gui::StateHolder*>(&c))
        holders.add(holder->saveState());
    if (auto* slider = dynamic_cast<juce::Slider*>(&c))
        values.add(slider->getValue());
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(&c))
        values.add(combo->getSelectedItemIndex());
    else if (auto* segmented = dynamic_cast<madizer::gui::Segmented*>(&c))
        values.add(segmented->getSelected());
    else if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getClickingTogglesState())
        values.add(button->getToggleState());
    for (auto* child : c.getChildren())
        collectState(*child, holders, values);
}

void loadHolders(juce::Component& c, const juce::Array<juce::var>& holders, int& index)
{
    if (skipsAb(c))
        return;
    if (auto* holder = dynamic_cast<madizer::gui::StateHolder*>(&c); holder != nullptr && index < holders.size())
        holder->loadState(holders[index++]);
    for (auto* child : c.getChildren())
        loadHolders(*child, holders, index);
}

void loadValues(juce::Component& c, const juce::Array<juce::var>& values, int& index)
{
    if (skipsAb(c))
        return;
    const auto next = [&]() -> juce::var { return index < values.size() ? values[index++] : juce::var(); };
    if (auto* slider = dynamic_cast<juce::Slider*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            slider->setValue((double) v, juce::sendNotificationSync);
    }
    else if (auto* combo = dynamic_cast<juce::ComboBox*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            combo->setSelectedItemIndex((int) v, juce::sendNotificationSync);
    }
    else if (auto* segmented = dynamic_cast<madizer::gui::Segmented*>(&c))
    {
        if (const auto v = next(); !v.isVoid())
            segmented->setSelected((int) v, true);
    }
    else if (auto* button = dynamic_cast<juce::Button*>(&c); button != nullptr && button->getClickingTogglesState())
    {
        if (const auto v = next(); !v.isVoid())
            button->setToggleState((bool) v, juce::sendNotificationSync);
    }
    for (auto* child : c.getChildren())
        loadValues(*child, values, index);
}
} // namespace

std::array<juce::Component*, 5> MadizerAudioProcessorEditor::abRoots()
{
    return { &header, &mainPage, &prePage, &fxPage, &bottom };
}

juce::var MadizerAudioProcessorEditor::captureState()
{
    juce::Array<juce::var> holders, values;
    for (auto* root : abRoots())
        collectState(*root, holders, values);
    auto* o = new juce::DynamicObject();
    o->setProperty("holders", holders);
    o->setProperty("values", values);
    o->setProperty("modulation", modulationHub.matrix.toVar());
    // レイヤー（M6b）：出していないレイヤーの PRE と、4 レイヤー分のパラメータ（部品の値には出しているレイヤーの分しか入らない）
    juce::Array<juce::var> pre, layerParams;
    for (int l = 0; l < 4; ++l)
    {
        pre.add(l == shownLayer() ? juce::var() : preStates[(size_t) l]);
        auto* values = new juce::DynamicObject();
        for (auto* id : madizer::params::layerParams)
        {
            const auto full = madizer::params::layerId(id, l);
            values->setProperty(full, owner.getState().getRawParameterValue(full)->load());
        }
        layerParams.add(juce::var(values));
    }
    auto* layers = new juce::DynamicObject();
    layers->setProperty("pre", pre);
    layers->setProperty("params", layerParams);
    o->setProperty("layers", juce::var(layers));
    return juce::var(o);
}

void MadizerAudioProcessorEditor::applyState(const juce::var& state, bool setParameters)
{
    const auto* holders = state["holders"].getArray();
    const auto* values = state["values"].getArray();
    if (holders == nullptr || values == nullptr)
        return;
    // レイヤー（M6b）：先に出していないレイヤーの PRE とパラメータを戻す（M6a までの写しにはない）
    const juce::ScopedValueSetter<bool> restoring(restoringState, true);
    const auto& layers = state["layers"];
    for (int l = 0; l < 4; ++l)
        preStates[(size_t) l] = juce::var();
    if (const auto* pre = layers["pre"].getArray())
        for (int l = 0; l < juce::jmin(4, pre->size()); ++l)
            preStates[(size_t) l] = (*pre)[l];
    if (setParameters)
        if (const auto* list = layers["params"].getArray())
            for (const auto& item : *list)
                if (const auto* obj = item.getDynamicObject())
                    for (const auto& [name, value] : obj->getProperties())
                        if (auto* p = owner.getState().getParameter(name.toString()))
                        {
                            const float normalised = p->convertTo0to1((float) value);
                            if (std::abs(p->getValue() - normalised) > 1e-7f)
                            {
                                p->beginChangeGesture();
                                p->setValueNotifyingHost(normalised);
                                p->endChangeGesture();
                            }
                        }
    // 先に部品の中の状態を戻し（スライスの数・出しているレイヤーが決まる）、そのあとで部品の値を戻す
    // PRE は MAIN のあと：分け直しの回数を MAIN の区切りと合わせて戻してから、スライスのチェーンを戻す
    // 部品の中の状態と部品の値は並び順で当てるので、数が今の画面と違う写し（部品を足す前に保存したもの）は当てない。
    // 当てると、足した所より後ろの部品に 1 つずつずれた値が入る（2026-12-12）。音に効く値はパラメータ（APVTS と layers.params）で戻る
    juce::Array<juce::var> currentHolders, currentValues;
    for (auto* root : abRoots())
        collectState(*root, currentHolders, currentValues);
    int index = 0;
    if (holders->size() == currentHolders.size())
        for (auto* root : abRoots())
            loadHolders(*root, *holders, index);
    preStates[(size_t) shownLayer()] = juce::var();
    index = 0;
    if (values->size() == currentValues.size())
        for (auto* root : abRoots())
            loadValues(*root, *values, index);
    // A/B の切り替え・貼り付け：出しているレイヤーのつまみをつなぐ（値はさきほどパラメータに入れた）。
    // 写しを戻すとき（画面を開く・DAW がプロジェクトを開く）は、このあと attachParameters がつなぐ
    if (setParameters)
        attachLayerParameters();
    modulationHub.matrix.fromVar(state["modulation"]);
    modulationHub.changed();
    modPage.refresh();   // MOD ページは A/B の値の集め方に入れない（中身はハブと LFO の欄にある）ので、表示だけ追いつかせる
    repaint();
}

void MadizerAudioProcessorEditor::switchAb(int slot)
{
    if (slot != abSlots.getActive())
        applyState(abSlots.switchTo(slot, captureState()));
    header.ab.setSelected(abSlots.getActive());
}

void MadizerAudioProcessorEditor::copySettings()
{
    abSlots.copy(captureState());
    header.paste.setEnabled(true);
}

void MadizerAudioProcessorEditor::pasteSettings()
{
    if (abSlots.canPaste())
        applyState(abSlots.paste());
}

void MadizerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(madizer::gui::palette::window());
}

void MadizerAudioProcessorEditor::resized()
{
    using namespace madizer::gui;
    auto area = getLocalBounds();
    header.setBounds(area.removeFromTop(layout::header));
    bottom.setBounds(area.removeFromBottom(layout::bottom));
    for (auto* page : pages)
        page->setBounds(area);
    cropWindow.setBounds(getLocalBounds());
}

void MadizerAudioProcessorEditor::updateAnalysisViews()
{
    using madizer::gui::LoopCandidate;
    auto& model = mainPage.getModel();
    auto& view = prePage.getAnalysisView();
    const int layer = shownLayer();
    const auto analysis = owner.getAnalysis(layer);
    ++analysisViewVersion;
    if (!owner.isMaterialLoaded(layer))
    {
        // 素材がない：見本の候補と見本のピッチ
        // 素材がない：候補なし、分けても全体で 1 つ（見本の値は出さない。M7）。見本を出すとき（テスト・PNG）は見本の候補と区切り
        if (madizer::gui::demo::enabled())
        {
            model.setCandidateSource({}, analysisViewVersion);
            model.setSliceSource({});
        }
        else
        {
            model.setCandidateSource([](float, float) { return std::vector<LoopCandidate> {}; }, analysisViewVersion);
            model.setSliceSource([](int, float) { return std::vector<std::pair<float, float>> { { 0.0f, 1.0f } }; });
        }
        view.setPitchSource({});
    }
    else if (analysis == nullptr)
    {
        // 解析中：候補もピッチもまだない（見本の値を本物の音に重ねない）。分け直すと全体で 1 つ
        model.setCandidateSource([](float, float) { return std::vector<LoopCandidate> {}; }, analysisViewVersion);
        model.setSliceSource([](int, float) { return std::vector<std::pair<float, float>> { { 0.0f, 1.0f } }; });
        view.setPitchSource([](float, float, int points, float, float) {
            return std::vector<float>((size_t) juce::jmax(0, points), std::numeric_limits<float>::quiet_NaN());
        });
    }
    else
    {
        const auto n = analysis->numSamples;
        const auto toSample = [n](float t) { return juce::jlimit(0, n, (int) std::lround((double) t * n)); };
        model.setCandidateSource(
            [analysis, n, toSample](float from, float to) {
                std::vector<LoopCandidate> out;
                if (n <= 0)
                    return out;
                for (const auto& c : madizer::findLoopCandidates(*analysis, toSample(from), toSample(to)))
                    out.push_back({ (float) c.start / (float) n, (float) c.end / (float) n, c.cycles, c.score });
                return out;
            },
            analysisViewVersion);
        model.setSliceSource([analysis, n, this](int method, float sensitivity) {
            std::vector<std::pair<float, float>> out;
            if (n <= 0)
                return out;
            for (const auto& s : madizer::makeSlices(*analysis, (madizer::SliceMethod) method, sensitivity, owner.getHostBpm()))
                out.push_back({ (float) s.start / (float) n, (float) s.end / (float) n });
            return out;
        });
        // ピッチ（半音。スライスの代表ピッチから）。処理前と処理後で同じ代表ピッチを基準にする（処理後の解析の代表ピッチ）
        const auto pitchOf = [n, toSample](madizer::AnalysisPtr shown, madizer::AnalysisPtr reference) {
            return [shown, reference, n, toSample](float from, float to, int points, float regionStart, float regionEnd) {
                std::vector<float> out((size_t) juce::jmax(0, points), std::numeric_limits<float>::quiet_NaN());
                float centre = madizer::representativePitch(*reference, toSample(regionStart), toSample(regionEnd));
                if (centre <= 0.0f)
                    centre = madizer::representativePitch(*reference, 0, n);   // スライスに声がなければ素材全体の代表ピッチ
                if (centre <= 0.0f || points <= 0)
                    return out;
                for (int k = 0; k < points; ++k)
                {
                    const float t = points > 1 ? from + (to - from) * (float) k / (float) (points - 1) : from;
                    if (const float hz = shown->f0At(toSample(t)); hz > 0.0f)
                        out[(size_t) k] = 12.0f * std::log2(hz / centre);
                }
                return out;
            };
        };
        view.setPitchSource(pitchOf(analysis, analysis));
        // PRE を通しているとき：処理前（元の素材）の解析のピッチも（細い線。D-110）
        const auto before = owner.isPreApplied(layer) ? owner.getBaseAnalysis(layer) : nullptr;
        if (before != nullptr && before->numSamples == n)
            view.setBeforePitchSource(pitchOf(before, analysis));
        else
            view.setBeforePitchSource({});
    }
    mainPage.refreshSelection();
    prePage.repaint();
}

void MadizerAudioProcessorEditor::openCropWindow()
{
    const int layer = shownLayer();
    if (!owner.isMaterialLoaded(layer))
        return;
    madizer::gui::CropWindow::Source source;
    source.name = owner.getMaterialFile(layer).getFileName();
    source.peaks = owner.getOriginalPeaks(1400, layer);
    source.length = owner.getOriginalLength(layer);
    source.sampleRate = owner.getMaterialSampleRate(layer);
    source.snap = [this, layer](juce::int64 pos) { return owner.snapToZeroCrossing(pos, layer); };
    source.trim = [this, layer](juce::Range<juce::int64> range) { return owner.trimSilence(range, layer); };
    source.preview = [this, layer](juce::Range<juce::int64> range) { owner.startPreview(range, layer); };
    source.stopPreview = [this] { owner.stopPreview(); };
    source.isPreviewing = [this] { return owner.isPreviewing(); };
    cropWindow.open(std::move(source), owner.getMaterialCrop(layer));
}
