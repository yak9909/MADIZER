#pragma once

#include "core/AnalysisWorker.h"
#include "core/Engine.h"
#include "core/MaterialPool.h"
#include "core/PreProcess.h"

#include <deque>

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

    // ---- 素材（メッセージスレッドから）。layer はレイヤーの番号（0〜3。M6）。省くとレイヤー 1 ----
    static constexpr int numLayers = madizer::Engine::numLayers;
    // 読めなければ false（今の素材はそのまま）。全体を使う範囲で読む。
    // analyseNow が false なら解析は頼まない（画面から読んだときは、切り取り窓を閉じてから頼む。設計書 §3-6）
    bool loadMaterialFile(const juce::File& file, bool analyseNow = true, int layer = 0);
    // 使う範囲を変える（D-048。元の音声のサンプル位置）。素材がなければ false。解析を頼み直す
    bool setMaterialCrop(juce::int64 start, juce::int64 end, int layer = 0);
    juce::Range<juce::int64> getMaterialCrop(int layer = 0) const;   // 素材がなければ空
    juce::int64 getOriginalLength(int layer = 0) const;               // 読み込んだままの長さ。素材がなければ 0
    double getMaterialSampleRate(int layer = 0) const;
    std::vector<float> getOriginalPeaks(int bins, int layer = 0) const;  // 読み込んだまま全体の波形（切り取り窓）
    juce::int64 snapToZeroCrossing(juce::int64 pos, int layer = 0) const;   // 元の音声で ±5 ms の中の、0 をまたぐ一番近い位置
    juce::Range<juce::int64> trimSilence(juce::Range<juce::int64> range, int layer = 0) const;   // 両端の無音（−50 dB）を詰める
    // 解析を頼む。裏の仕組みは 1 つなので、レイヤーごとに順番に処理する（ほかのレイヤーの解析は止めない）
    void requestAnalysis(int layer = 0);
    // 鳴らすリージョンの並び（04。素材のサンプル位置。メッセージスレッドから）。プロジェクトに保存するので、
    // 画面を開いていなくても DAW の書き出しで鳴る
    void setRegionMap(const madizer::RegionMap& map, int layer = 0);
    madizer::RegionMapPtr getRegionMap(int layer = 0) const { return engine.getRegionMap(layer); }
    // モジュレーションのつなぎと LFO（M5。メッセージスレッドから）。リージョンの並びと同じく保存する
    void setModMap(const madizer::ModMap& map);
    madizer::ModMapPtr getModMap() const { return engine.getModMap(); }
    int getSequencePosition() const { return engine.getSequencePosition(); }   // 順番の次のステップ（M2）
    float getPlayhead(int layer) const { return engine.playhead(layer); }        // 鳴っている位置（0〜1、なければ -1。2026-12-13）
    void setSequencePosition(int step) { engine.setSequencePosition(step); }
    juce::int64 getMaterialLength(int layer = 0) const;   // 切り取ったあとの長さ。素材がなければ 0
    double getHostBpm() const { return hostBpm.load(); }   // DAW のテンポ（わからなければ 120。拍で分けるとき）
    // 切り取り窓の試聴（元の音声のサンプル位置。元の高さで 1 回）
    void startPreview(juce::Range<juce::int64> range, int layer = 0) { engine.startPreview(range.getStart(), range.getEnd(), layer); }
    void stopPreview() { engine.stopPreview(); }
    bool isPreviewing() const { return engine.isPreviewing(); }
    // 素材（と範囲）の解析。まだ来ていなければ nullptr。先に YIN の結果が来て、あとで Harvest の結果に入れ替わる
    madizer::AnalysisPtr getAnalysis(int layer = 0) const;
    madizer::WavetablePtr getMaterialWavetable(int layer = 0) const { return slot(layer).materialWavetable; }   // メッセージスレッド
    bool isAnalysing(int layer = 0) const { return slot(layer).analysing; }   // 頼んだ解析（Harvest まで）が終わっていない
    std::function<void(int layer)> onAnalysisChanged;   // 解析が入れ替わったあと（メッセージスレッドで呼ぶ）
    madizer::AnalysisWorker& getAnalysisWorker() { return analysisWorker; }   // テスト用
    bool isAnalysisQueueIdle() const { return workingLayer < 0 && analysisQueue.empty(); }   // テスト用
    // 素材のファイルの場所。保存した場所にファイルが見つからなくても、場所は持ち続ける（保存し直しても消えない）
    juce::File getMaterialFile(int layer = 0) const;
    bool isMaterialLoaded(int layer = 0) const { return slot(layer).loaded; }   // 素材を鳴らせる状態か（見つからないときは false）
    // 素材の波形：bins 個の区間ごとの絶対値の最大（全チャンネル。0〜1 に収める）。素材がなければ空
    std::vector<float> getMaterialPeaks(int bins, int layer = 0) const;
    madizer::MaterialPtr getMaterial(int layer = 0) const;   // 鳴らしている素材（PRE を通したもの。SAMPLE の波形。D-109）。なければ nullptr
    madizer::MaterialPtr getBaseMaterial(int layer = 0) const;   // PRE を通す前の素材（切り取ったあと）。なければ nullptr

    // ---- PRE（事前処理。D-110、設計書 2026-12-13-pre-processing-design.md）。メッセージスレッドから ----
    // 画面が 50 ms ごとに送る（同じなら何もしない）。変わったら 200 ms 待ってから裏で作り直す。空なら元の素材に戻す
    void setPreSpec(const madizer::PreSpec& spec, int layer = 0);
    const madizer::PreSpec& getPreSpec(int layer = 0) const { return slot(layer).pre; }
    bool isPreProcessing(int layer = 0) const;   // 作り直している（新しい素材かその最初の解析を待っている）
    bool isPreApplied(int layer = 0) const { return slot(layer).processed != nullptr; }
    // PRE を通す前の素材の解析（通していなければ今の解析と同じ）。PRE の ANALYSIS の処理前のピッチ
    madizer::AnalysisPtr getBaseAnalysis(int layer = 0) const
    {
        return slot(layer).processed != nullptr ? slot(layer).baseAnalysis : getAnalysis(layer);
    }
    static constexpr int preDelayMs = 200;
    std::function<void(int layer)> onMaterialChanged;   // 素材が変わったあと（メッセージスレッドで呼ぶ）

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
    // プールのレイヤーの素材を、エンジンと保存する場所に入れ、画面に知らせる
    void materialInstalled(int layer, bool analyseNow);
    void analysisArrived(int layer, int ticket, madizer::MaterialId id, int version, madizer::AnalysisPtr analysis, bool isFinal);
    void retireEngineAnalysis(int layer, madizer::AnalysisPtr next);   // エンジンの解析を替える（古いものは預かる）
    void startNextAnalysis();         // 順番待ちの次のレイヤーの解析を始める
    void forgetMaterial(int layer);   // ファイルが見つからない：鳴らさず、場所と範囲だけ持つ
    void restoreLayer(int layer, const juce::String& path, bool hasCrop, juce::Range<juce::int64> crop, const juce::String& regionsJson);

    juce::AudioProcessorValueTreeState state;
    madizer::MaterialPool pool;
    madizer::Engine engine;

    // レイヤー 1 つぶんの素材と解析（M6）
    struct LayerSlot
    {
        madizer::MaterialId materialId = 0;
        juce::File file;                   // snapshotLock で守る（getStateInformation はメッセージスレッドの外からも読む）
        juce::Range<juce::int64> crop;     // snapshotLock で守る。保存する範囲
        juce::String regionJson;           // snapshotLock で守る。保存するリージョンの並び
        bool loaded = false;               // 以下はメッセージスレッドだけ
        madizer::AnalysisPtr analysis;     // 今の解析
        int analysisVersion = 0;
        bool analysing = false;
        madizer::AnalysisPtr engineAnalysis;       // エンジンに渡している解析
        madizer::WavetablePtr materialWavetable;   // 素材から作った波形テーブル
        // PRE（D-110）。processed は鳴らしている処理した素材（なければ元の素材を鳴らす）、pending は作り終えて最初の解析を待っているもの
        madizer::PreSpec pre;
        juce::String preJson;                      // snapshotLock で守る。保存するチェーン
        madizer::MaterialPtr processed, pending;
        madizer::AnalysisPtr baseAnalysis;         // 処理した素材を鳴らしている間、元の素材の解析を取っておく（空のチェーンに戻すとき使う）
        int baseAnalysisVersion = -1;
        bool preRendering = false;                 // 裏で作っているか、作り始めを待っている
        juce::uint32 preDue = 0;                   // 作り始める時刻（0 なら予定なし）
    };
    madizer::MaterialPtr currentMaterial(int layer) const;    // 鳴らしている素材（processed か元）
    madizer::MaterialPtr analysisTarget(int layer) const;     // 解析する素材（pending があればそれ）
    void schedulePre(int layer, int delayMs);
    void startPre(int layer);
    void preRendered(int layer, int ticket, int baseVersion, std::shared_ptr<juce::AudioBuffer<float>> audio);
    void revertToBase(int layer);
    std::array<std::atomic<int>, numLayers> preTickets {};
    int nextProcessedVersion = 1 << 24;   // 処理した素材の版（プールの版と重ならない）
    struct PreTimer : juce::Timer
    {
        std::function<void()> tick;
        void timerCallback() override { tick(); }
    } preTimer;
    std::array<LayerSlot, numLayers> slots;
    LayerSlot& slot(int layer) { return slots[(size_t) juce::jlimit(0, numLayers - 1, layer)]; }
    const LayerSlot& slot(int layer) const { return slots[(size_t) juce::jlimit(0, numLayers - 1, layer)]; }

    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector guiMidi;
    juce::MidiBuffer guiBlock, combined;
    bool prepared = false;
    std::atomic<double> hostBpm { 120.0 };

    mutable juce::CriticalSection snapshotLock;   // getStateInformation はメッセージスレッドの外からも呼ばれる
    juce::String snapshotJson;
    std::vector<madizer::RegionMapPtr> retiredMaps;   // エンジンがまだ持っているかもしれない古い並び（メッセージスレッドで解放する）
    juce::String modJson;                             // snapshotLock で守る。保存するモジュレーション
    std::vector<madizer::ModMapPtr> retiredModMaps;
    std::array<std::atomic<float>*, 8> rawMacros {};

    // 全体のパラメータと、レイヤーごとのパラメータ
    struct Raw
    {
        std::atomic<float>*attack, *decay, *sustain, *release, *attackCurve, *decayCurve, *releaseCurve, *bendUp, *bendDown,
            *master, *voices;
    } raw {};
    struct LayerRaw
    {
        std::atomic<float>*oct, *sem, *fin, *crs, *vol, *pan, *unison, *detune, *spread, *randomStart, *playback, *speed,
            *formantKeep, *formantShift, *wave, *frame, *scan, *on, *blend, *stretch,
            *grain, *grainSize, *grainDensity, *grainSpray, *grainPitch, *grainPan, *grainSync, *resynthHarmonics, *resynthNoise,
            *grainPeriod, *grainRandom, *grainMelt, *grainBreath, *grainHuman, *grainSeam, *grainSeamWidth, *grainLayers, *grainWidth;
    };
    std::array<LayerRaw, numLayers> layerRaw {};

    // 解析の順番待ち（メッセージスレッドだけ）。裏の仕組みは 1 つ
    std::deque<int> analysisQueue;
    int workingLayer = -1;   // 今解析しているレイヤー（なければ -1）
    int analysisTicket = 0;  // 頼むたびに増やす。古い頼みの結果は捨てる
    std::vector<madizer::AnalysisPtr> retiredAnalyses;    // ボイスがまだ持っているかもしれない古い解析
    std::vector<madizer::WavetablePtr> retiredWavetables;
    // 最後に置く：最初に消える（裏のスレッドを止めてから、ほかのものを消す）
    juce::ThreadPool preThreads { juce::ThreadPoolOptions {}.withNumberOfThreads(1).withThreadName("MADIZER pre") };
    madizer::AnalysisWorker analysisWorker;

    JUCE_DECLARE_WEAK_REFERENCEABLE(MadizerAudioProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessor)
};
