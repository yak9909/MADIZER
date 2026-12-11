#pragma once

#include "core/Engine.h"
#include "core/MaterialPool.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

class MadizerAudioProcessor : public juce::AudioProcessor
{
public:
    MadizerAudioProcessor();
    ~MadizerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() { return state; }

    // ---- 素材（メッセージスレッドから）----
    bool loadMaterialFile(const juce::File& file);   // 読めなければ false（今の素材はそのまま）
    // 素材のファイルの場所。保存した場所にファイルが見つからなくても、場所は持ち続ける（保存し直しても消えない）
    juce::File getMaterialFile() const;
    bool isMaterialLoaded() const { return materialLoaded; }   // 素材を鳴らせる状態か（見つからないときは false）
    // 素材の波形：bins 個の区間ごとの絶対値の最大（全チャンネル。0〜1 に収める）。素材がなければ空
    std::vector<float> getMaterialPeaks(int bins) const;
    std::function<void()> onMaterialChanged;   // 素材が変わったあと（メッセージスレッドで呼ぶ）

    // ---- 画面からの演奏（下段の鍵盤と PITCH ホイール）----
    juce::MidiKeyboardState& getKeyboardState() { return keyboardState; }
    void postGuiMidi(const juce::MidiMessage& m);

    // ---- 画面の見本の中身の写し（D-080）。メッセージスレッドから ----
    juce::var getEditorSnapshot() const;
    void setEditorSnapshot(const juce::var& snapshot);
    // setStateInformation で写しが変わったとき、メッセージスレッドで呼ぶ（開いている画面が中身を戻す）
    std::function<void()> onSnapshotRestored;

    madizer::Engine& getEngine() { return engine; }   // テスト用

private:
    void applyParameters();

    juce::AudioProcessorValueTreeState state;
    madizer::MaterialPool pool;
    madizer::MaterialId materialId = 0;
    juce::File materialFile;       // snapshotLock で守る（getStateInformation はメッセージスレッドの外からも読む）
    bool materialLoaded = false;   // メッセージスレッドだけで使う
    madizer::Engine engine;

    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector guiMidi;
    juce::MidiBuffer guiBlock, combined;
    bool prepared = false;

    mutable juce::CriticalSection snapshotLock;   // getStateInformation はメッセージスレッドの外からも呼ばれる
    juce::String snapshotJson;

    struct Raw
    {
        std::atomic<float>*oct, *sem, *fin, *crs, *vol, *pan, *attack, *decay, *sustain, *release, *attackCurve, *decayCurve,
            *releaseCurve, *bendUp, *bendDown, *master, *voices;
    } raw {};

    JUCE_DECLARE_WEAK_REFERENCEABLE(MadizerAudioProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessor)
};
