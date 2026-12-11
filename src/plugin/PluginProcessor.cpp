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
    const auto p = [this](const char* id) { return state.getRawParameterValue(id); };
    raw = { p(params::oct), p(params::sem), p(params::fin), p(params::crs), p(params::vol), p(params::pan),
            p(params::attack), p(params::decay), p(params::sustain), p(params::release), p(params::attackCurve),
            p(params::decayCurve), p(params::releaseCurve), p(params::bendUp), p(params::bendDown), p(params::master),
            p(params::voices), p(params::unison), p(params::detune), p(params::spread), p(params::randomStart),
            p(params::playback), p(params::speed), p(params::formantKeep), p(params::formantShift), p(params::wave),
            p(params::frame), p(params::scan) };
    for (int i = 0; i < 8; ++i)
        rawMacros[(size_t) i] = state.getRawParameterValue(params::macroId(i));
    for (int k = 1; k < madizer::Engine::waveSlots; ++k)   // 内蔵波形（01 §3.8）
        engine.setWavetable(k, madizer::makeBuiltInWavetable((madizer::BuiltInWave) k));
}

void MadizerAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    engine.prepare(sampleRate, samplesPerBlock);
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
    madizer::PitchSettings pitch;
    pitch.octave = juce::roundToInt(raw.oct->load());
    pitch.semitone = juce::roundToInt(raw.sem->load());
    pitch.fineCents = raw.fin->load();
    pitch.coarseSemitones = raw.crs->load();
    pitch.bendUpSemitones = raw.bendUp->load();
    pitch.bendDownSemitones = raw.bendDown->load();
    engine.setPitchSettings(pitch);

    madizer::AdsrSettings env;
    env.attackSec = raw.attack->load() / 1000.0f;
    env.decaySec = raw.decay->load() / 1000.0f;
    env.sustainLevel = raw.sustain->load();
    env.releaseSec = raw.release->load() / 1000.0f;
    env.attackCurve = raw.attackCurve->load();
    env.decayCurve = raw.decayCurve->load();
    env.releaseCurve = raw.releaseCurve->load();
    engine.setAdsrSettings(env);

    engine.setLayerMix({ raw.vol->load(), raw.pan->load() });
    engine.setMasterGainDb(raw.master->load());
    const int choice = juce::jlimit(0, (int) params::voiceChoices.size() - 1, juce::roundToInt(raw.voices->load()));
    engine.setMaxVoices(params::voiceChoices[(size_t) choice]);
    engine.setUnison({ juce::roundToInt(raw.unison->load()), raw.detune->load() / 100.0f, raw.spread->load() / 100.0f,
                       raw.randomStart->load() / 100.0f });
    engine.setPlayback({ (madizer::PlaybackMethod) juce::jlimit(0, 3, juce::roundToInt(raw.playback->load())),
                         raw.speed->load() / 100.0f, raw.formantKeep->load() / 100.0f, raw.formantShift->load(),
                         juce::roundToInt(raw.wave->load()), raw.frame->load() / 100.0f, raw.scan->load() / 100.0f });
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
    engine.process(buffer, combined);
}

juce::AudioProcessorEditor* MadizerAudioProcessor::createEditor()
{
    return new MadizerAudioProcessorEditor(*this);
}

// ---- 素材 ----
bool MadizerAudioProcessor::loadMaterialFile(const juce::File& file, bool analyseNow)
{
    auto loaded = madizer::loadAudioFile(file);
    if (!loaded.has_value())
        return false;
    if (materialId == 0)
        materialId = pool.add(file.getFileName(), file, loaded->sampleRate, std::move(loaded->audio));
    else
        pool.replace(materialId, file, loaded->sampleRate, std::move(loaded->audio));
    materialLoaded = true;
    materialInstalled(analyseNow);
    return true;
}

bool MadizerAudioProcessor::setMaterialCrop(juce::int64 start, juce::int64 end)
{
    if (!materialLoaded || !pool.recrop(materialId, start, end))
        return false;
    materialInstalled(true);
    return true;
}

void MadizerAudioProcessor::materialInstalled(bool analyseNow)
{
    const auto material = pool.get(materialId);
    {
        const juce::ScopedLock lock(snapshotLock);
        materialFile = material->sourceFile;
        materialCrop = { material->cropStart, material->cropEnd };
    }
    // 解析を先に外してから素材を替える（オーディオスレッドが新しい素材と古い解析を組み合わせないように）
    retireEngineAnalysis(nullptr);
    engine.setMaterial(material);
    pool.collectGarbage();
    // 前の素材の解析はもう合わない：捨てて、走っているものも止める
    currentAnalysis = nullptr;
    analysing = false;
    analysisWorker.cancel();
    if (analyseNow)
        requestAnalysis();
    if (onMaterialChanged)
        onMaterialChanged();
}

void MadizerAudioProcessor::requestAnalysis()
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return;
    analysing = true;
    // 結果は裏のスレッドから来る。メッセージスレッドに送り、プロセッサが生きていて素材が同じときだけ使う
    analysisWorker.request(material, madizer::AnalysisSettings {},
                           [weak = juce::WeakReference<MadizerAudioProcessor>(this)](
                               madizer::MaterialId id, int version, madizer::AnalysisPtr analysis, bool isFinal) {
                               juce::MessageManager::callAsync([weak, id, version, analysis, isFinal] {
                                   if (auto* self = weak.get())
                                       self->analysisArrived(id, version, analysis, isFinal);
                               });
                           });
}

void MadizerAudioProcessor::analysisArrived(madizer::MaterialId id, int version, madizer::AnalysisPtr analysis, bool isFinal)
{
    const auto material = pool.get(materialId);
    if (id != materialId || material == nullptr || material->version != version || !materialLoaded)
        return;   // 古い素材の解析
    currentAnalysis = std::move(analysis);
    currentAnalysisVersion = version;
    retireEngineAnalysis(currentAnalysis);
    if (isFinal)
        analysing = false;
    if (onAnalysisChanged)
        onAnalysisChanged();
}

void MadizerAudioProcessor::retireEngineAnalysis(madizer::AnalysisPtr next)
{
    // エンジンとボイスが持っている古い解析は、ここで預かってからメッセージスレッドで解放する（包絡は数十 MB ある）。
    // 素材から作る波形テーブル（slot 0）も、解析と一緒に作り直す
    retiredAnalyses.push_back(engineAnalysis);
    engineAnalysis = std::move(next);
    engine.setAnalysis(engineAnalysis);
    retiredWavetables.push_back(materialWavetable);
    materialWavetable = engineAnalysis != nullptr ? madizer::makeWavetableFromAnalysis(*engineAnalysis) : nullptr;
    engine.setWavetable(0, materialWavetable);
    std::erase_if(retiredWavetables, [](const madizer::WavetablePtr& w) { return w == nullptr || w.use_count() == 1; });
    std::erase_if(retiredAnalyses, [](const madizer::AnalysisPtr& a) { return a == nullptr || a.use_count() == 1; });
}

madizer::AnalysisPtr MadizerAudioProcessor::getAnalysis() const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr || material->version != currentAnalysisVersion)
        return nullptr;
    return currentAnalysis;
}

juce::Range<juce::int64> MadizerAudioProcessor::getMaterialCrop() const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return {};
    return { material->cropStart, material->cropEnd };
}

void MadizerAudioProcessor::setRegionMap(const madizer::RegionMap& map)
{
    if (const auto old = engine.getRegionMap(); old != nullptr && *old == map)
        return;
    if (auto old = engine.getRegionMap())
        retiredMaps.push_back(std::move(old));
    engine.setRegionMap(std::make_shared<const madizer::RegionMap>(map));
    std::erase_if(retiredMaps, [](const madizer::RegionMapPtr& m) { return m.use_count() == 1; });
    const auto json = juce::JSON::toString(madizer::toVar(map), true);
    const juce::ScopedLock lock(snapshotLock);
    regionJson = json;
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

juce::int64 MadizerAudioProcessor::getMaterialLength() const
{
    const auto material = pool.get(materialId);
    return materialLoaded && material != nullptr ? material->audio.getNumSamples() : 0;
}

juce::int64 MadizerAudioProcessor::getOriginalLength() const
{
    const auto material = pool.get(materialId);
    return materialLoaded && material != nullptr ? material->original->getNumSamples() : 0;
}

double MadizerAudioProcessor::getMaterialSampleRate() const
{
    const auto material = pool.get(materialId);
    return material != nullptr ? material->sampleRate : 44100.0;
}

std::vector<float> MadizerAudioProcessor::getOriginalPeaks(int bins) const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return {};
    return madizer::peaksOf(*material->original, 0, material->original->getNumSamples(), bins);
}

juce::int64 MadizerAudioProcessor::snapToZeroCrossing(juce::int64 pos) const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return pos;
    return madizer::nearestZeroCrossing(*material->original, pos, (juce::int64) std::lround(material->sampleRate * 0.005));
}

juce::Range<juce::int64> MadizerAudioProcessor::trimSilence(juce::Range<juce::int64> range) const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return range;
    return madizer::trimSilence(*material->original, range);
}

std::vector<float> MadizerAudioProcessor::getMaterialPeaks(int bins) const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr)
        return {};
    return madizer::peaksOf(material->audio, 0, material->audio.getNumSamples(), bins);
}

juce::File MadizerAudioProcessor::getMaterialFile() const
{
    const juce::ScopedLock lock(snapshotLock);
    return materialFile;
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
void MadizerAudioProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    auto tree = state.copyState();
    {
        const juce::ScopedLock lock(snapshotLock);
        tree.setProperty("materialPath", materialFile.getFullPathName(), nullptr);
        tree.setProperty("materialCropStart", materialCrop.getStart(), nullptr);
        tree.setProperty("materialCropEnd", materialCrop.getEnd(), nullptr);
        tree.setProperty("regions", regionJson, nullptr);
        tree.setProperty("modulation", modJson, nullptr);
        tree.setProperty("editorState", snapshotJson, nullptr);
    }
    if (auto xml = tree.createXml())
        copyXmlToBinary(*xml, destData);
}

void MadizerAudioProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName(state.state.getType()))
        return;
    auto tree = juce::ValueTree::fromXml(*xml);
    const juce::String path = tree.getProperty("materialPath").toString();
    const juce::String editorJson = tree.getProperty("editorState").toString();
    // 範囲がない（段階 1 で保存した）ときは全体を使う
    const bool hasCrop = tree.hasProperty("materialCropEnd");
    const juce::Range<juce::int64> crop { (juce::int64) tree.getProperty("materialCropStart", 0),
                                          (juce::int64) tree.getProperty("materialCropEnd", 0) };
    const juce::String regionsJson = tree.getProperty("regions").toString();
    const juce::String modulationJson = tree.getProperty("modulation").toString();
    for (auto* key : { "materialPath", "editorState", "materialCropStart", "materialCropEnd", "regions", "modulation" })
        tree.removeProperty(key, nullptr);
    state.replaceState(tree);
    {
        const juce::ScopedLock lock(snapshotLock);
        snapshotJson = editorJson;
    }

    // 素材の読み込みと画面への通知はメッセージスレッドで行う
    auto finish = [this, path, hasCrop, crop, regionsJson, modulationJson] {
        // リージョンの並び（段階 1・2 の保存にはない：素材全体を鳴らす）
        setRegionMap(regionsJson.isEmpty() ? madizer::RegionMap {} : madizer::regionMapFromVar(juce::JSON::parse(regionsJson)));
        // モジュレーション（M4 までの保存にはない：つなぎなし）
        setModMap(modulationJson.isEmpty() ? madizer::ModMap {} : madizer::modMapFromVar(juce::JSON::parse(modulationJson)));
        const juce::File file = path.isNotEmpty() ? juce::File(path) : juce::File();
        if (file != juce::File() && loadMaterialFile(file, false))
        {
            // 範囲で切ってから解析を頼む（ファイルが短くなっていたら範囲を収める）。
            // 範囲が空（ファイルが見つからないまま保存し直した段階 1 のプロジェクト）や、始まりがファイルの外のときは、
            // 範囲を使わず全体のまま（1 サンプルの素材にしない）
            const bool usable = hasCrop && ! crop.isEmpty() && crop.getStart() < getOriginalLength();
            if (! usable || ! setMaterialCrop(crop.getStart(), crop.getEnd()))
                requestAnalysis();
        }
        else
        {
            // ファイルがない・読めない：前の素材は鳴らさず、場所と範囲だけは持ち続ける（保存し直しても消えない）
            {
                const juce::ScopedLock lock(snapshotLock);
                materialFile = file;
                materialCrop = crop;
            }
            materialLoaded = false;
            retireEngineAnalysis(nullptr);
            engine.setMaterial(nullptr);
            currentAnalysis = nullptr;
            analysing = false;
            analysisWorker.cancel();
            if (onMaterialChanged)
                onMaterialChanged();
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
