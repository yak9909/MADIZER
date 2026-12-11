#pragma once

#include "core/AnalysisWorker.h"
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
    // 読めなければ false（今の素材はそのまま）。全体を使う範囲で読む。
    // analyseNow が false なら解析は頼まない（画面から読んだときは、切り取り窓を閉じてから頼む。設計書 §3-6）
    bool loadMaterialFile(const juce::File& file, bool analyseNow = true);
    // 使う範囲を変える（D-048。元の音声のサンプル位置）。素材がなければ false。解析を頼み直す
    bool setMaterialCrop(juce::int64 start, juce::int64 end);
    juce::Range<juce::int64> getMaterialCrop() const;   // 素材がなければ空
    juce::int64 getOriginalLength() const;               // 読み込んだままの長さ。素材がなければ 0
    double getMaterialSampleRate() const;
    std::vector<float> getOriginalPeaks(int bins) const;  // 読み込んだまま全体の波形（切り取り窓）
    juce::int64 snapToZeroCrossing(juce::int64 pos) const;   // 元の音声で ±5 ms の中の、0 をまたぐ一番近い位置
    juce::Range<juce::int64> trimSilence(juce::Range<juce::int64> range) const;   // 両端の無音（−50 dB）を詰める
    void requestAnalysis();   // 今の素材の解析を頼む
    // 鳴らすリージョンの並び（04。素材のサンプル位置。メッセージスレッドから）。プロジェクトに保存するので、
    // 画面を開いていなくても DAW の書き出しで鳴る
    void setRegionMap(const madizer::RegionMap& map);
    madizer::RegionMapPtr getRegionMap() const { return engine.getRegionMap(); }
    // モジュレーションのつなぎと LFO（M5。メッセージスレッドから）。リージョンの並びと同じく保存する
    void setModMap(const madizer::ModMap& map);
    madizer::ModMapPtr getModMap() const { return engine.getModMap(); }
    int getSequencePosition() const { return engine.getSequencePosition(); }   // 順番の次のステップ（M2）
    void setSequencePosition(int step) { engine.setSequencePosition(step); }
    juce::int64 getMaterialLength() const;   // 切り取ったあとの長さ。素材がなければ 0
    double getHostBpm() const { return hostBpm.load(); }   // DAW のテンポ（わからなければ 120。拍で分けるとき）
    // 切り取り窓の試聴（元の音声のサンプル位置。元の高さで 1 回）
    void startPreview(juce::Range<juce::int64> range) { engine.startPreview(range.getStart(), range.getEnd()); }
    void stopPreview() { engine.stopPreview(); }
    bool isPreviewing() const { return engine.isPreviewing(); }
    // 今の素材（と範囲）の解析。まだ来ていなければ nullptr。先に YIN の結果が来て、あとで Harvest の結果に入れ替わる
    madizer::AnalysisPtr getAnalysis() const;
    bool isAnalysing() const { return analysing; }   // 頼んだ解析（Harvest まで）が終わっていない
    std::function<void()> onAnalysisChanged;          // 解析が入れ替わったあと（メッセージスレッドで呼ぶ）
    madizer::AnalysisWorker& getAnalysisWorker() { return analysisWorker; }   // テスト用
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
    // プールの今の素材を、エンジンと保存する場所に入れ、画面に知らせる
    void materialInstalled(bool analyseNow);
    void analysisArrived(madizer::MaterialId id, int version, madizer::AnalysisPtr analysis, bool isFinal);
    void retireEngineAnalysis(madizer::AnalysisPtr next);   // エンジンの解析を替える（古いものは預かる）

    juce::AudioProcessorValueTreeState state;
    madizer::MaterialPool pool;
    madizer::MaterialId materialId = 0;
    juce::File materialFile;       // snapshotLock で守る（getStateInformation はメッセージスレッドの外からも読む）
    juce::Range<juce::int64> materialCrop;   // snapshotLock で守る。保存する範囲
    bool materialLoaded = false;   // メッセージスレッドだけで使う
    madizer::Engine engine;

    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector guiMidi;
    juce::MidiBuffer guiBlock, combined;
    bool prepared = false;
    std::atomic<double> hostBpm { 120.0 };

    mutable juce::CriticalSection snapshotLock;   // getStateInformation はメッセージスレッドの外からも呼ばれる
    juce::String snapshotJson;
    juce::String regionJson;                          // snapshotLock で守る。保存するリージョンの並び
    std::vector<madizer::RegionMapPtr> retiredMaps;   // エンジンがまだ持っているかもしれない古い並び（メッセージスレッドで解放する）
    juce::String modJson;                             // snapshotLock で守る。保存するモジュレーション
    std::vector<madizer::ModMapPtr> retiredModMaps;
    std::array<std::atomic<float>*, 8> rawMacros {};

    struct Raw
    {
        std::atomic<float>*oct, *sem, *fin, *crs, *vol, *pan, *attack, *decay, *sustain, *release, *attackCurve, *decayCurve,
            *releaseCurve, *bendUp, *bendDown, *master, *voices, *unison, *detune, *spread, *randomStart, *playback, *speed,
            *formantKeep, *formantShift, *wave, *frame, *scan;
    } raw {};

    // 解析（メッセージスレッドだけで読み書きする）
    madizer::AnalysisPtr currentAnalysis;
    int currentAnalysisVersion = 0;
    bool analysing = false;
    madizer::AnalysisPtr engineAnalysis;                  // エンジンに渡している解析
    std::vector<madizer::AnalysisPtr> retiredAnalyses;    // ボイスがまだ持っているかもしれない古い解析
    madizer::WavetablePtr materialWavetable;              // 素材から作った波形テーブル（エンジンの slot 0）
    std::vector<madizer::WavetablePtr> retiredWavetables;
    // 最後に置く：最初に消える（裏のスレッドを止めてから、ほかのものを消す）
    madizer::AnalysisWorker analysisWorker;

    JUCE_DECLARE_WEAK_REFERENCEABLE(MadizerAudioProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessor)
};
