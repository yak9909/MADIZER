#pragma once

#include "gui/AbSlots.h"
#include "gui/Chrome.h"
#include "gui/CropWindow.h"
#include "gui/FxPage.h"
#include "gui/MadizerLookAndFeel.h"
#include "gui/ModPage.h"
#include "gui/Modulation.h"
#include "plugin/ParamBridge.h"
#include "plugin/PluginProcessor.h"

#include <juce_audio_processors/juce_audio_processors.h>

class MadizerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    public juce::DragAndDropContainer,
                                    public madizer::gui::ModulationHost,
                                    private juce::Timer
{
public:
    explicit MadizerAudioProcessorEditor(MadizerAudioProcessor& processor);
    ~MadizerAudioProcessorEditor() override;

    void paint(juce::Graphics& g) override;
    void resized() override;

    void showPage(int index);       // 0:MAIN 1:PRE 2:MOD 3:FX
    int getCurrentPage() const { return currentPage; }

    madizer::gui::ModulationHub& getModulationHub() override { return modulationHub; }

    // A/B（10 §3.9）：画面の設定一式を取り出す・戻す
    juce::var captureState();
    // setParameters が true（A/B の切り替え・貼り付け）なら、4 レイヤー分のパラメータも写しの値にする。
    // 画面を開くとき（写しを戻すとき）はパラメータが正なので false（D-080）
    void applyState(const juce::var& state, bool setParameters = true);
    void switchAb(int slot);
    void copySettings();
    void pasteSettings();

    // 見本の中身の写し（D-080）：A/B の 2 つの組と選んでいる組。プロセッサに預ける
    juce::var snapshot();
    void storeSnapshot();      // 前と変わっていればプロセッサに預ける
    ParamBridge& getBridge() { return *bridge; }   // テスト用
    madizer::gui::MainPage& getMainPage() { return mainPage; }
    madizer::gui::HeaderBar& getHeader() { return header; }
    madizer::gui::BottomBar& getBottom() { return bottom; }
    madizer::gui::CropWindow& getCropWindow() { return cropWindow; }
    madizer::gui::PrePage& getPrePage() { return prePage; }
    // 切り取り窓を開く（D-009、D-048）。素材がなければ何もしない
    void openCropWindow();

protected:
    void dragOperationEnded(const juce::DragAndDropTarget::SourceDetails&) override;

private:
    std::array<juce::Component*, 5> abRoots();   // A/B で出し入れする部品の根（この順に集め、この順に戻す）
    void restoreSnapshot();    // プロセッサの写しを画面に戻す（つないだ部品はあとでパラメータの値に直す）
    void attachParameters();
    void showMaterial();
public:
    static madizer::PreSpec preSpecFromState(const juce::var& prePageState);   // PRE の画面の状態 → プロセッサに送るチェーン（D-110）
    void pushPreSpecs();
private:
    bool preProcessingShown = false;
    madizer::WaveformPyramidPtr currentPyramid, basePyramid;   // SAMPLE・ANALYSIS の波形の表（D-109・D-110）
    void updateAnalysisViews();   // 解析を SAMPLE のループ候補と PRE の ANALYSIS のピッチに渡す（段階 2）
    int analysisViewVersion = 0;
    std::array<bool, 4> resliceOnAnalysis {};   // レイヤーごと：画面から読み込んだ・切り直した素材の、最初の解析で分け直す
    // レイヤー（M6b）
    int shownLayer() const { return mainPage.getCurrentLayer(); }
    void attachLayerParameters();   // 選んでいるレイヤーの LAYER のつまみ・PLAYBACK・WAVE をつなぐ
    void layerChanged(int oldLayer, int newLayer);
    void updateLayerRows();         // LAYERS の行の名前（素材のファイル名）と再生方式
    void resliceIfPending();        // 出しているレイヤーの分け直しが待っていて、解析があれば分け直す
    std::array<juce::var, 4> preStates;   // 出していないレイヤーの PRE の中身
    juce::var defaultPreState;            // 中身のないレイヤーを初めて出すときの PRE
    bool restoringState = false;          // applyState の中（レイヤーを替えても PRE を写さない）
    void timerCallback() override;   // 50 ms ごと：リージョンの並びをプロセッサに渡し、1 秒ごとに写しを預ける
public:
    void pushRegionMap();            // 画面のスライス（SampleModel）と ENV のセット B を、鳴らすリージョンの並びにして渡す
    void updatePlaybackOverlay();    // 再生方式に合わせて SAMPLE に重ねるもの（⑦）
    void pushModMap();               // MATRIX のつなぎと LFO 1〜6 を、エンジンのモジュレーションにして渡す（M5）
private:
    int timerTicks = 0;

    MadizerAudioProcessor& owner;
    madizer::gui::MadizerLookAndFeel lookAndFeel; // 子より先に作り、後に壊す
    madizer::gui::ModulationHub modulationHub;    // つまみより先に作り、後に壊す
    madizer::gui::AbSlots abSlots;
    juce::String lastSnapshotJson;

    madizer::gui::HeaderBar header { { "MAIN", "PRE", "MOD", "FX" } };
    madizer::gui::MainPage mainPage;
    madizer::gui::PrePage prePage { mainPage.getModel(), [this] { mainPage.refreshSelection(); } };
    madizer::gui::ModPage modPage { mainPage.getLfoPanel() };
    madizer::gui::FxPage fxPage;
    madizer::gui::BottomBar bottom { owner.getKeyboardState() };
    madizer::gui::CropWindow cropWindow;   // ほかの部品の上に重ねる（最後に足す）
    juce::TooltipWindow tooltips { this, 700 };

    // パラメータとのつなぎ（D-080）。部品より後に作り、先に壊す
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> sliderAttachments;
    std::unique_ptr<juce::ComboBoxParameterAttachment> voicesAttachment, playbackAttachment, waveAttachment;
    std::unique_ptr<juce::ButtonParameterAttachment> stretchAttachment;   // 出しているレイヤーの STRETCH
    std::unique_ptr<juce::ButtonParameterAttachment> grainAttachment, grainSyncAttachment;   // 出しているレイヤーの GRAIN・SYNC
    std::vector<std::unique_ptr<juce::ButtonParameterAttachment>> layerButtonAttachments;   // GRAIN の PERIOD・SEAM（2026-12-12 夜）
    std::vector<std::unique_ptr<juce::SliderParameterAttachment>> layerAttachments;   // 選んでいるレイヤーのつまみ
    std::array<std::unique_ptr<juce::ButtonParameterAttachment>, 4> powerAttachments;  // LAYERS の電源ボタン
    std::unique_ptr<ParamBridge> bridge;

    std::array<juce::Component*, 4> pages { &mainPage, &prePage, &modPage, &fxPage };
    int currentPage = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MadizerAudioProcessorEditor)
};
