#include "plugin/PluginProcessor.h"
#include "core/AudioFileLoader.h"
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
            p(params::voices) };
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
}

void MadizerAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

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
bool MadizerAudioProcessor::loadMaterialFile(const juce::File& file)
{
    auto loaded = madizer::loadAudioFile(file);
    if (!loaded.has_value())
        return false;
    if (materialId == 0)
        materialId = pool.add(file.getFileName(), file, loaded->sampleRate, std::move(loaded->audio));
    else
        pool.replace(materialId, file, loaded->sampleRate, std::move(loaded->audio));
    {
        const juce::ScopedLock lock(snapshotLock);
        materialFile = file;
    }
    materialLoaded = true;
    engine.setMaterial(pool.get(materialId));
    pool.collectGarbage();
    if (onMaterialChanged)
        onMaterialChanged();
    return true;
}

std::vector<float> MadizerAudioProcessor::getMaterialPeaks(int bins) const
{
    const auto material = pool.get(materialId);
    if (!materialLoaded || material == nullptr || bins <= 0)
        return {};
    const auto& audio = material->audio;
    const int total = audio.getNumSamples();
    std::vector<float> peaks((size_t) bins, 0.0f);
    for (int b = 0; b < bins; ++b)
    {
        const int from = (int) ((juce::int64) total * b / bins);
        const int to = juce::jmax(from + 1, (int) ((juce::int64) total * (b + 1) / bins));
        float m = 0.0f;
        for (int c = 0; c < audio.getNumChannels(); ++c)
            m = juce::jmax(m, audio.getMagnitude(c, from, juce::jmin(to, total) - from));
        peaks[(size_t) b] = juce::jlimit(0.0f, 1.0f, m);
    }
    return peaks;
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
    tree.removeProperty("materialPath", nullptr);
    tree.removeProperty("editorState", nullptr);
    state.replaceState(tree);
    {
        const juce::ScopedLock lock(snapshotLock);
        snapshotJson = editorJson;
    }

    // 素材の読み込みと画面への通知はメッセージスレッドで行う
    auto finish = [this, path] {
        const juce::File file = path.isNotEmpty() ? juce::File(path) : juce::File();
        if (file == juce::File() || !loadMaterialFile(file))
        {
            // ファイルがない・読めない：前の素材は鳴らさず、場所だけは持ち続ける（保存し直しても消えない）
            {
                const juce::ScopedLock lock(snapshotLock);
                materialFile = file;
            }
            materialLoaded = false;
            engine.setMaterial(nullptr);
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
