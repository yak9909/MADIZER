#include "plugin/PluginProcessor.h"
#include "core/AudioFileLoader.h"
#include "core/Crop.h"
#include "plugin/Parameters.h"
#include "plugin/PluginEditor.h"

namespace params = madizer::params;

MadizerAudioProcessor::MadizerAudioProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      state(*this, nullptr, "MADIZER", params::createLayout())
{
    const auto p = [this](const juce::String& id) { return state.getRawParameterValue(id); };
    raw = { p(params::attack), p(params::decay), p(params::sustain), p(params::release), p(params::attackCurve),
            p(params::decayCurve), p(params::releaseCurve), p(params::bendUp), p(params::bendDown), p(params::master),
            p(params::voices) };
    for (int l = 0; l < numLayers; ++l)
    {
        const auto q = [&](const char* base) { return p(params::layerId(base, l)); };
        layerRaw[(size_t) l] = { q(params::oct), q(params::sem), q(params::fin), q(params::crs), q(params::vol), q(params::pan),
                                 q(params::unison), q(params::detune), q(params::spread), q(params::randomStart),
                                 q(params::playback), q(params::speed), q(params::formantKeep), q(params::formantShift),
                                 q(params::wave), q(params::frame), q(params::scan), p(params::layerOnId(l)), q(params::blend), q(params::stretch),
                                 q(params::grain), q(params::grainSize), q(params::grainDensity), q(params::grainSpray),
                                 q(params::grainPitch), q(params::grainPan), q(params::grainSync), q(params::resynthHarmonics),
                                 q(params::resynthNoise), q(params::grainPeriod), q(params::grainRandom), q(params::grainMelt),
                                 q(params::grainBreath), q(params::grainHuman), q(params::grainSeam), q(params::grainSeamWidth),
                                 q(params::grainLayers), q(params::grainWidth) };
    }
    for (int i = 0; i < 8; ++i)
        rawMacros[(size_t) i] = state.getRawParameterValue(params::macroId(i));
    for (int k = 1; k < madizer::Engine::waveSlots; ++k)   // 内蔵波形（01 §3.8）
        engine.setWavetable(k, madizer::makeBuiltInWavetable((madizer::BuiltInWave) k));
    // PRE（D-110）：予定の時刻が来たレイヤーを作り始める
    preTimer.tick = [this] {
        const auto now = juce::Time::getMillisecondCounter();
        bool waiting = false;
        for (int l = 0; l < numLayers; ++l)
        {
            auto& s = slot(l);
            if (s.preDue != 0 && now >= s.preDue)
                startPre(l);
            waiting = waiting || s.preDue != 0;
        }
        if (! waiting)
            preTimer.stopTimer();
    };
}

void MadizerAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate, samplesPerBlock);
    // タイムストレッチの鳴らし始めを計算する裏のスレッド（3 本。コアが少なければ減らす）
    engine.startStretchWorkers(juce::jlimit(1, 3, juce::SystemStats::getNumCpus() - 1));
    guiMidi.reset(sampleRate);
    guiBlock.ensureSize(4096);
    combined.ensureSize(8192);
    keyboardState.reset();
    prepared = true;
}

bool MadizerAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void MadizerAudioProcessor::applyParameters()
{
    madizer::AdsrSettings env;
    env.attackSec = raw.attack->load() / 1000.0f;
    env.decaySec = raw.decay->load() / 1000.0f;
    env.sustainLevel = raw.sustain->load();
    env.releaseSec = raw.release->load() / 1000.0f;
    env.attackCurve = raw.attackCurve->load();
    env.decayCurve = raw.decayCurve->load();
    env.releaseCurve = raw.releaseCurve->load();
    engine.setAdsrSettings(env);

    for (int l = 0; l < numLayers; ++l)
    {
        const auto& r = layerRaw[(size_t) l];
        madizer::PitchSettings pitch;
        pitch.octave = juce::roundToInt(r.oct->load());
        pitch.semitone = juce::roundToInt(r.sem->load());
        pitch.fineCents = r.fin->load();
        pitch.coarseSemitones = r.crs->load();
        pitch.bendUpSemitones = raw.bendUp->load();   // ベンドの幅は全レイヤーで共通
        pitch.bendDownSemitones = raw.bendDown->load();
        engine.setPitchSettings(pitch, l);
        engine.setLayerMix({ r.vol->load(), r.pan->load() }, l);
        engine.setUnison({ juce::roundToInt(r.unison->load()), r.detune->load() / 100.0f, r.spread->load() / 100.0f,
                           r.randomStart->load() / 100.0f, r.blend->load() / 100.0f }, l);
        madizer::GrainSettings grain { r.grain->load() >= 0.5f, r.grainSize->load(), r.grainDensity->load(), r.grainSpray->load(),
                                       r.grainPitch->load(), r.grainPan->load() / 100.0f, r.grainSync->load() >= 0.5f };
        grain.period = r.grainPeriod->load() >= 0.5f;
        auto& ps = grain.periodSettings;
        ps.random = r.grainRandom->load() / 100.0f;
        ps.meltMs = r.grainMelt->load();
        ps.breath = r.grainBreath->load() / 100.0f;
        ps.human = r.grainHuman->load() / 100.0f;
        ps.seam = r.grainSeam->load() >= 0.5f;
        ps.seamWidth = r.grainSeamWidth->load() / 100.0f;
        ps.layers = juce::roundToInt(r.grainLayers->load());
        ps.width = r.grainWidth->load() / 100.0f;
        engine.setPlayback({ (madizer::PlaybackMethod) juce::jlimit(0, 3, juce::roundToInt(r.playback->load())),
                             r.speed->load() / 100.0f, r.formantKeep->load() / 100.0f, r.formantShift->load(),
                             juce::roundToInt(r.wave->load()), r.frame->load() / 100.0f, r.scan->load() / 100.0f,
                             r.stretch->load() >= 0.5f, grain, juce::roundToInt(r.resynthHarmonics->load()),
                             r.resynthNoise->load() / 100.0f }, l);
        engine.setLayerEnabled(l, r.on->load() >= 0.5f);
    }
    engine.setMasterGainDb(raw.master->load());
    const int choice = juce::jlimit(0, (int) params::voiceChoices.size() - 1, juce::roundToInt(raw.voices->load()));
    engine.setMaxVoices(params::voiceChoices[(size_t) choice]);
    std::array<float, 8> macros {};
    for (size_t i = 0; i < macros.size(); ++i)
        macros[i] = rawMacros[i]->load() / 100.0f;
    engine.setMacros(macros);
    engine.setTempo(hostBpm.load());
}

void MadizerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (auto* head = getPlayHead())
        if (const auto position = head->getPosition())
            if (const auto bpm = position->getBpm(); bpm.hasValue() && *bpm > 0.0)
                hostBpm = *bpm;

    // DAW の MIDI に、画面の鍵盤と PITCH ホイールを混ぜる（設計書 §3-6 のロックの例外）
    combined.clear();
    combined.addEvents(midi, 0, n, 0);
    if (prepared)
    {
        guiBlock.clear();
        guiMidi.removeNextBlockOfMessages(guiBlock, n);
        combined.addEvents(guiBlock, 0, n, 0);
    }
    keyboardState.processNextMidiBuffer(combined, 0, n, true);

    applyParameters();
    engine.setRealtime(! isNonRealtime());   // 書き出しのときは鳴らし始めをその場で計算する（遅れなし）
    engine.process(buffer, combined);
}

juce::AudioProcessorEditor* MadizerAudioProcessor::createEditor()
{
    return new MadizerAudioProcessorEditor(*this);
}

// ---- 素材 ----
bool MadizerAudioProcessor::loadMaterialFile(const juce::File& file, bool analyseNow, int layer)
{
    auto loaded = madizer::loadAudioFile(file);
    if (!loaded.has_value())
        return false;
    auto& s = slot(layer);
    if (s.materialId == 0)
        s.materialId = pool.add(file.getFileName(), file, loaded->sampleRate, std::move(loaded->audio));
    else
        pool.replace(s.materialId, file, loaded->sampleRate, std::move(loaded->audio));
    s.loaded = true;
    materialInstalled(layer, analyseNow);
    return true;
}

bool MadizerAudioProcessor::setMaterialCrop(juce::int64 start, juce::int64 end, int layer)
{
    auto& s = slot(layer);
    if (!s.loaded || !pool.recrop(s.materialId, start, end))
        return false;
    materialInstalled(layer, true);
    return true;
}

void MadizerAudioProcessor::materialInstalled(int layer, bool analyseNow)
{
    layer = juce::jlimit(0, numLayers - 1, layer);
    auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    {
        const juce::ScopedLock lock(snapshotLock);
        s.file = material->sourceFile;
        s.crop = { material->cropStart, material->cropEnd };
    }
    // 素材が替わった（読み込み・切り直し）：PRE の結果はもう合わない。元の素材を鳴らし、チェーンがあれば作り直す（D-110）
    ++preTickets[(size_t) layer];
    s.processed = nullptr;
    s.pending = nullptr;
    s.baseAnalysis = nullptr;
    s.baseAnalysisVersion = -1;
    s.preDue = 0;
    s.preRendering = false;
    // 解析を先に外してから素材を替える（オーディオスレッドが新しい素材と古い解析を組み合わせないように）
    retireEngineAnalysis(layer, nullptr);
    engine.setMaterial(material, layer);
    pool.collectGarbage();
    // 前の素材の解析はもう合わない：捨てる。このレイヤーの解析が走っていれば止め、順番待ちからも外す（ほかのレイヤーはそのまま）
    s.analysis = nullptr;
    s.analysing = false;
    std::erase(analysisQueue, layer);
    if (workingLayer == layer)
    {
        analysisWorker.cancel();
        workingLayer = -1;
    }
    if (analyseNow)
        requestAnalysis(layer);
    else
        startNextAnalysis();
    if (! s.pre.empty())
        schedulePre(layer, 0);
    if (onMaterialChanged)
        onMaterialChanged(layer);
}

void MadizerAudioProcessor::requestAnalysis(int layer)
{
    layer = juce::jlimit(0, numLayers - 1, layer);
    auto& s = slot(layer);
    if (!s.loaded || analysisTarget(layer) == nullptr)
        return;
    s.analysing = true;
    if (workingLayer == layer)
    {
        // 同じレイヤーの頼み直し：走っているものを止めて最初から
        workingLayer = -1;
        analysisWorker.cancel();
    }
    if (std::find(analysisQueue.begin(), analysisQueue.end(), layer) == analysisQueue.end())
        analysisQueue.push_back(layer);
    startNextAnalysis();
}

void MadizerAudioProcessor::startNextAnalysis()
{
    if (workingLayer >= 0 || analysisQueue.empty())
        return;
    const int layer = analysisQueue.front();
    analysisQueue.pop_front();
    const auto material = analysisTarget(layer);   // PRE の作りたての素材があればそれ（D-110）
    if (material == nullptr)
    {
        startNextAnalysis();
        return;
    }
    workingLayer = layer;
    const int ticket = ++analysisTicket;
    // 結果は裏のスレッドから来る。メッセージスレッドに送り、プロセッサが生きていて、頼みと素材が同じときだけ使う
    analysisWorker.request(material, madizer::AnalysisSettings {},
                           [weak = juce::WeakReference<MadizerAudioProcessor>(this), layer, ticket](
                               madizer::MaterialId id, int version, madizer::AnalysisPtr analysis, bool isFinal) {
                               juce::MessageManager::callAsync([weak, layer, ticket, id, version, analysis, isFinal] {
                                   if (auto* self = weak.get())
                                       self->analysisArrived(layer, ticket, id, version, analysis, isFinal);
                               });
                           });
}

void MadizerAudioProcessor::analysisArrived(int layer, int ticket, madizer::MaterialId id, int version,
                                            madizer::AnalysisPtr analysis, bool isFinal)
{
    if (ticket != analysisTicket || layer != workingLayer)
        return;   // 取り消した頼みの結果
    auto& s = slot(layer);
    const auto material = analysisTarget(layer);
    if (id != s.materialId || material == nullptr || material->version != version || !s.loaded)
        return;   // 古い素材の解析
    if (material == s.pending)
    {
        // PRE の新しい素材の最初の解析：素材と解析を組で入れ替える（Q-301。D-110）。元の素材の解析は、空のチェーンに戻すときのために取っておく
        const auto base = pool.get(s.materialId);
        if (s.processed == nullptr && base != nullptr && s.analysisVersion == base->version && s.analysis != nullptr)
        {
            s.baseAnalysis = s.analysis;
            s.baseAnalysisVersion = s.analysisVersion;
        }
        s.processed = s.pending;
        s.pending = nullptr;
        engine.setMaterial(s.processed, layer);   // ボイスは解析の版を比べるので、入れ替えの間も食い違った組で鳴らない
        if (onMaterialChanged)
            onMaterialChanged(layer);
    }
    s.analysis = std::move(analysis);
    s.analysisVersion = version;
    retireEngineAnalysis(layer, s.analysis);
    if (isFinal)
    {
        s.analysing = false;
        workingLayer = -1;
    }
    if (onAnalysisChanged)
        onAnalysisChanged(layer);
    if (isFinal)
        startNextAnalysis();
}

void MadizerAudioProcessor::retireEngineAnalysis(int layer, madizer::AnalysisPtr next)
{
    // エンジンとボイスが持っている古い解析は、ここで預かってからメッセージスレッドで解放する（包絡は数十 MB ある）。
    // 素材から作る波形テーブルも、解析と一緒に作り直す
    auto& s = slot(layer);
    retiredAnalyses.push_back(s.engineAnalysis);
    s.engineAnalysis = std::move(next);
    engine.setAnalysis(s.engineAnalysis, layer);
    retiredWavetables.push_back(s.materialWavetable);
    s.materialWavetable = s.engineAnalysis != nullptr ? madizer::makeWavetableFromAnalysis(*s.engineAnalysis) : nullptr;
    engine.setMaterialWavetable(s.materialWavetable, layer);
    std::erase_if(retiredWavetables, [](const madizer::WavetablePtr& w) { return w == nullptr || w.use_count() == 1; });
    std::erase_if(retiredAnalyses, [](const madizer::AnalysisPtr& a) { return a == nullptr || a.use_count() == 1; });
}

madizer::AnalysisPtr MadizerAudioProcessor::getAnalysis(int layer) const
{
    const auto& s = slot(layer);
    const auto material = currentMaterial(layer);
    if (!s.loaded || material == nullptr || material->version != s.analysisVersion)
        return nullptr;
    return s.analysis;
}

juce::Range<juce::int64> MadizerAudioProcessor::getMaterialCrop(int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    if (!s.loaded || material == nullptr)
        return {};
    return { material->cropStart, material->cropEnd };
}

void MadizerAudioProcessor::setRegionMap(const madizer::RegionMap& map, int layer)
{
    layer = juce::jlimit(0, numLayers - 1, layer);
    if (const auto old = engine.getRegionMap(layer); old != nullptr && *old == map)
        return;
    if (auto old = engine.getRegionMap(layer))
        retiredMaps.push_back(std::move(old));
    engine.setRegionMap(std::make_shared<const madizer::RegionMap>(map), layer);
    std::erase_if(retiredMaps, [](const madizer::RegionMapPtr& m) { return m.use_count() == 1; });
    const auto json = juce::JSON::toString(madizer::toVar(map), true);
    {
        const juce::ScopedLock lock(snapshotLock);
        slot(layer).regionJson = json;
    }
    // スライスの範囲が変わった：スライスのチェーンがあれば作り直す（D-110）
    if (auto& s = slot(layer); s.loaded && ! s.pre.slices.empty())
        schedulePre(layer, preDelayMs);
}

void MadizerAudioProcessor::setModMap(const madizer::ModMap& map)
{
    if (const auto old = engine.getModMap(); old != nullptr && *old == map)
        return;
    if (auto old = engine.getModMap())
        retiredModMaps.push_back(std::move(old));
    engine.setModMap(std::make_shared<const madizer::ModMap>(map));
    std::erase_if(retiredModMaps, [](const madizer::ModMapPtr& m) { return m.use_count() == 1; });
    const auto json = juce::JSON::toString(madizer::toVar(map), true);
    const juce::ScopedLock lock(snapshotLock);
    modJson = json;
}

juce::int64 MadizerAudioProcessor::getMaterialLength(int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    return s.loaded && material != nullptr ? material->audio.getNumSamples() : 0;
}

juce::int64 MadizerAudioProcessor::getOriginalLength(int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    return s.loaded && material != nullptr ? material->original->getNumSamples() : 0;
}

double MadizerAudioProcessor::getMaterialSampleRate(int layer) const
{
    const auto material = pool.get(slot(layer).materialId);
    return material != nullptr ? material->sampleRate : 44100.0;
}

std::vector<float> MadizerAudioProcessor::getOriginalPeaks(int bins, int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    if (!s.loaded || material == nullptr)
        return {};
    return madizer::peaksOf(*material->original, 0, material->original->getNumSamples(), bins);
}

juce::int64 MadizerAudioProcessor::snapToZeroCrossing(juce::int64 pos, int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    if (!s.loaded || material == nullptr)
        return pos;
    return madizer::nearestZeroCrossing(*material->original, pos, (juce::int64) std::lround(material->sampleRate * 0.005));
}

juce::Range<juce::int64> MadizerAudioProcessor::trimSilence(juce::Range<juce::int64> range, int layer) const
{
    const auto& s = slot(layer);
    const auto material = pool.get(s.materialId);
    if (!s.loaded || material == nullptr)
        return range;
    return madizer::trimSilence(*material->original, range);
}

std::vector<float> MadizerAudioProcessor::getMaterialPeaks(int bins, int layer) const
{
    const auto& s = slot(layer);
    const auto material = currentMaterial(layer);   // PRE を通した音（D-110）
    if (!s.loaded || material == nullptr)
        return {};
    return madizer::peaksOf(material->audio, 0, material->audio.getNumSamples(), bins);
}

madizer::MaterialPtr MadizerAudioProcessor::getMaterial(int layer) const
{
    return slot(layer).loaded ? currentMaterial(layer) : nullptr;
}

madizer::MaterialPtr MadizerAudioProcessor::getBaseMaterial(int layer) const
{
    const auto& s = slot(layer);
    return s.loaded ? pool.get(s.materialId) : nullptr;
}

// ---- PRE（D-110。設計書 2026-12-13-pre-processing-design.md） ----
madizer::MaterialPtr MadizerAudioProcessor::currentMaterial(int layer) const
{
    const auto& s = slot(layer);
    return s.processed != nullptr ? s.processed : pool.get(s.materialId);
}

madizer::MaterialPtr MadizerAudioProcessor::analysisTarget(int layer) const
{
    const auto& s = slot(layer);
    return s.pending != nullptr ? s.pending : currentMaterial(layer);
}

bool MadizerAudioProcessor::isPreProcessing(int layer) const
{
    const auto& s = slot(layer);
    return s.preRendering || s.pending != nullptr;
}

void MadizerAudioProcessor::setPreSpec(const madizer::PreSpec& spec, int layer)
{
    layer = juce::jlimit(0, numLayers - 1, layer);
    auto& s = slot(layer);
    if (spec == s.pre)
        return;
    s.pre = spec;
    {
        const auto json = juce::JSON::toString(spec.toVar(), true);
        const juce::ScopedLock lock(snapshotLock);
        s.preJson = json;
    }
    if (! s.loaded)
        return;
    if (spec.empty())
    {
        // 空：作りかけを捨て、元の素材に戻す（作り直さない）
        ++preTickets[(size_t) layer];
        s.preDue = 0;
        s.preRendering = false;
        s.pending = nullptr;
        if (s.processed != nullptr)
            revertToBase(layer);
        return;
    }
    schedulePre(layer, preDelayMs);
}

void MadizerAudioProcessor::schedulePre(int layer, int delayMs)
{
    auto& s = slot(layer);
    ++preTickets[(size_t) layer];   // 作っている途中のものは捨てる
    s.preRendering = true;
    s.preDue = juce::jmax<juce::uint32>(1, juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax(0, delayMs));
    if (! preTimer.isTimerRunning())
        preTimer.startTimer(20);
}

void MadizerAudioProcessor::startPre(int layer)
{
    auto& s = slot(layer);
    s.preDue = 0;
    const auto base = pool.get(s.materialId);
    if (! s.loaded || base == nullptr || s.pre.empty())
    {
        s.preRendering = false;
        return;
    }
    // スライスのチェーンの範囲は、プロセッサのリージョンの並び（画面と同じ順）から
    std::vector<madizer::RegionSpec> regions;
    if (const auto map = engine.getRegionMap(layer))
        regions = map->regions;
    const int ticket = ++preTickets[(size_t) layer];
    const auto spec = s.pre;
    auto* tickets = &preTickets[(size_t) layer];
    preThreads.addJob([weak = juce::WeakReference<MadizerAudioProcessor>(this), layer, ticket, base, spec, regions, tickets] {
        auto audio = std::make_shared<juce::AudioBuffer<float>>(base->audio);
        const bool done = madizer::renderPre(*audio, base->sampleRate, spec, regions, [tickets, ticket] { return tickets->load() != ticket; });
        if (! done)
            return;
        juce::MessageManager::callAsync([weak, layer, ticket, version = base->version, audio] {
            if (auto* self = weak.get())
                self->preRendered(layer, ticket, version, audio);
        });
    });
}

void MadizerAudioProcessor::preRendered(int layer, int ticket, int baseVersion, std::shared_ptr<juce::AudioBuffer<float>> audio)
{
    auto& s = slot(layer);
    const auto base = pool.get(s.materialId);
    if (ticket != preTickets[(size_t) layer].load() || base == nullptr || base->version != baseVersion || ! s.loaded)
        return;   // 取り消した頼み・古い素材の結果
    s.preRendering = false;
    auto m = std::make_shared<madizer::Material>();
    m->id = base->id;
    m->version = nextProcessedVersion++;
    m->name = base->name;
    m->sourceFile = base->sourceFile;
    m->sampleRate = base->sampleRate;
    m->original = base->original;
    m->cropStart = base->cropStart;
    m->cropEnd = base->cropEnd;
    m->audio = std::move(*audio);
    // 新しい素材は、最初の解析が届いてから解析と組で入れ替える（Q-301：それまでは前の素材と前の解析のまま鳴らす）
    s.pending = std::move(m);
    requestAnalysis(layer);
    if (onMaterialChanged)
        onMaterialChanged(layer);   // 見出しの PROCESSING
}

void MadizerAudioProcessor::revertToBase(int layer)
{
    auto& s = slot(layer);
    const auto base = pool.get(s.materialId);
    s.processed = nullptr;
    retireEngineAnalysis(layer, nullptr);
    engine.setMaterial(base, layer);
    if (base != nullptr && s.baseAnalysis != nullptr && s.baseAnalysisVersion == base->version)
    {
        s.analysis = s.baseAnalysis;
        s.analysisVersion = s.baseAnalysisVersion;
        retireEngineAnalysis(layer, s.analysis);
    }
    else
    {
        s.analysis = nullptr;
        requestAnalysis(layer);
    }
    s.baseAnalysis = nullptr;
    s.baseAnalysisVersion = -1;
    if (onMaterialChanged)
        onMaterialChanged(layer);
}

juce::File MadizerAudioProcessor::getMaterialFile(int layer) const
{
    const juce::ScopedLock lock(snapshotLock);
    return slot(layer).file;
}

// ---- 画面からの演奏 ----
void MadizerAudioProcessor::postGuiMidi(const juce::MidiMessage& m)
{
    if (!prepared)
        return;
    auto stamped = m;
    stamped.setTimeStamp(juce::Time::getMillisecondCounterHiRes() * 0.001);
    guiMidi.addMessageToQueue(stamped);
}

// ---- 画面の見本の中身の写し ----
juce::var MadizerAudioProcessor::getEditorSnapshot() const
{
    const juce::ScopedLock lock(snapshotLock);
    return snapshotJson.isEmpty() ? juce::var() : juce::JSON::parse(snapshotJson);
}

void MadizerAudioProcessor::setEditorSnapshot(const juce::var& snapshot)
{
    const auto json = snapshot.isVoid() ? juce::String() : juce::JSON::toString(snapshot, true);
    const juce::ScopedLock lock(snapshotLock);
    snapshotJson = json;
}

// ---- 保存（D-080）----
// レイヤー 1 は M5 までと同じキー（materialPath・materialCropStart・materialCropEnd・regions）。
// レイヤー 2〜4 は layers（JSON の配列。path・cropStart・cropEnd・regions）に入れる（M6）
void MadizerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    {
        const juce::ScopedLock lock(snapshotLock);
        const auto& first = slots[0];
        tree.setProperty("materialPath", first.file.getFullPathName(), nullptr);
        tree.setProperty("materialCropStart", first.crop.getStart(), nullptr);
        tree.setProperty("materialCropEnd", first.crop.getEnd(), nullptr);
        tree.setProperty("regions", first.regionJson, nullptr);
        juce::Array<juce::var> others;
        for (int l = 1; l < numLayers; ++l)
        {
            const auto& s = slots[(size_t) l];
            auto* o = new juce::DynamicObject();
            o->setProperty("path", s.file.getFullPathName());
            o->setProperty("cropStart", s.crop.getStart());
            o->setProperty("cropEnd", s.crop.getEnd());
            o->setProperty("regions", s.regionJson);
            others.add(juce::var(o));
        }
        tree.setProperty("layers", juce::JSON::toString(others, true), nullptr);
        // PRE のチェーン（D-110）：レイヤーごと
        juce::Array<juce::var> pre;
        for (const auto& s : slots)
            pre.add(s.preJson);
        tree.setProperty("pre", juce::JSON::toString(pre, true), nullptr);
        tree.setProperty("modulation", modJson, nullptr);
        tree.setProperty("editorState", snapshotJson, nullptr);
    }
    if (auto xml = tree.createXml())
        copyXmlToBinary(*xml, destData);
}

void MadizerAudioProcessor::forgetMaterial(int layer)
{
    // ファイルがない・読めない：前の素材は鳴らさず、場所と範囲だけは持ち続ける（保存し直しても消えない）
    auto& s = slot(layer);
    s.loaded = false;
    ++preTickets[(size_t) layer];   // PRE の作りかけも捨てる（D-110）
    s.processed = s.pending = nullptr;
    s.baseAnalysis = nullptr;
    s.preDue = 0;
    s.preRendering = false;
    retireEngineAnalysis(layer, nullptr);
    engine.setMaterial(nullptr, layer);
    s.analysis = nullptr;
    s.analysing = false;
    std::erase(analysisQueue, layer);
    if (workingLayer == layer)
    {
        analysisWorker.cancel();
        workingLayer = -1;
        startNextAnalysis();
    }
    if (onMaterialChanged)
        onMaterialChanged(layer);
}

void MadizerAudioProcessor::restoreLayer(int layer, const juce::String& path, bool hasCrop, juce::Range<juce::int64> crop,
                                         const juce::String& regionsJson)
{
    // リージョンの並び（段階 1・2 の保存にはない：素材全体を鳴らす）
    setRegionMap(regionsJson.isEmpty() ? madizer::RegionMap {} : madizer::regionMapFromVar(juce::JSON::parse(regionsJson)), layer);
    const juce::File file = path.isNotEmpty() ? juce::File(path) : juce::File();
    if (file != juce::File() && loadMaterialFile(file, false, layer))
    {
        // 範囲で切ってから解析を頼む（ファイルが短くなっていたら範囲を収める）。
        // 範囲が空（ファイルが見つからないまま保存し直した段階 1 のプロジェクト）や、始まりがファイルの外のときは、
        // 範囲を使わず全体のまま（1 サンプルの素材にしない）
        const bool usable = hasCrop && ! crop.isEmpty() && crop.getStart() < getOriginalLength(layer);
        if (! usable || ! setMaterialCrop(crop.getStart(), crop.getEnd(), layer))
            requestAnalysis(layer);
        return;
    }
    {
        const juce::ScopedLock lock(snapshotLock);
        slot(layer).file = file;
        slot(layer).crop = crop;
    }
    if (slot(layer).loaded || layer == 0 || file != juce::File())
        forgetMaterial(layer);
}

void MadizerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml(*xml);
    struct Saved
    {
        juce::String path, regions;
        bool hasCrop = false;
        juce::Range<juce::int64> crop;
    };
    std::array<Saved, numLayers> saved;
    // レイヤー 1。範囲がない（段階 1 で保存した）ときは全体を使う
    saved[0] = { tree.getProperty("materialPath").toString(), tree.getProperty("regions").toString(),
                 tree.hasProperty("materialCropEnd"),
                 { (juce::int64) tree.getProperty("materialCropStart", 0), (juce::int64) tree.getProperty("materialCropEnd", 0) } };
    // レイヤー 2〜4（M5 までの保存にはない：素材なし）
    if (const auto others = juce::JSON::parse(tree.getProperty("layers").toString()); auto* list = others.getArray())
        for (int l = 1; l < numLayers && l - 1 < list->size(); ++l)
        {
            const auto& o = (*list)[l - 1];
            saved[(size_t) l] = { o["path"].toString(), o["regions"].toString(), o.hasProperty("cropEnd"),
                                  { (juce::int64) o.getProperty("cropStart", 0), (juce::int64) o.getProperty("cropEnd", 0) } };
        }
    const juce::String editorJson = tree.getProperty("editorState").toString();
    const juce::String modulationJson = tree.getProperty("modulation").toString();
    std::array<madizer::PreSpec, numLayers> preSpecs;   // PRE のチェーン（前の保存にはない：空）
    if (const auto pre = juce::JSON::parse(tree.getProperty("pre").toString()); auto* list = pre.getArray())
        for (int l = 0; l < numLayers && l < list->size(); ++l)
            if (const auto text = (*list)[l].toString(); text.isNotEmpty())
                preSpecs[(size_t) l] = madizer::PreSpec::fromVar(juce::JSON::parse(text));
    for (auto* key : { "materialPath", "editorState", "materialCropStart", "materialCropEnd", "regions", "modulation", "layers", "pre" })
        tree.removeProperty(key, nullptr);
    state.replaceState(tree);
    {
        const juce::ScopedLock lock(snapshotLock);
        snapshotJson = editorJson;
    }

    // 素材の読み込みと画面への通知はメッセージスレッドで行う
    auto finish = [this, saved, modulationJson, preSpecs] {
        // モジュレーション（M4 までの保存にはない：つなぎなし）
        setModMap(modulationJson.isEmpty() ? madizer::ModMap {} : madizer::modMapFromVar(juce::JSON::parse(modulationJson)));
        for (int l = 0; l < numLayers; ++l)
        {
            setPreSpec(preSpecs[(size_t) l], l);   // 素材を読む前に入れる（読んだら作る）
            const auto& s = saved[(size_t) l];
            restoreLayer(l, s.path, s.hasCrop, s.crop, s.regions);
        }
        if (onSnapshotRestored)
            onSnapshotRestored();
    };
    if (juce::MessageManager::existsAndIsCurrentThread())
        finish();
    else
        juce::MessageManager::callAsync([weak = juce::WeakReference<MadizerAudioProcessor>(this), finish] {
            if (weak != nullptr)
                finish();
        });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MadizerAudioProcessor();
}
