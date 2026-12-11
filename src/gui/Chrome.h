#pragma once

#include "gui/MainPanels.h"
#include "gui/PreLinks.h"
#include "gui/PrePanels.h"
#include "gui/ProcessStack.h"

#include <map>

#include <juce_audio_utils/juce_audio_utils.h>

namespace madizer::gui
{
// ページのタブ（見出しの中、ロゴのすぐ右。10 §3.5）
class PageTabs : public Segmented
{
public:
    explicit PageTabs(const juce::StringArray& pageNames);
};

// 見出し：ロゴ、ページのタブ、プリセット、マスターボリューム、A/B と COPY・PASTE、元に戻す・やり直す、設定
class HeaderBar : public juce::Component
{
public:
    explicit HeaderBar(const juce::StringArray& pageNames);
    void paint(juce::Graphics& g) override;
    void resized() override;
    PageTabs tabs;
    Segmented ab { { "A", "B" } };                  // A/B（10 §3.9。参考画像 1 の右上と同じ形）
    juce::TextButton copy { "COPY" }, paste { "PASTE" };
    std::unique_ptr<Knob> master;                   // マスターボリューム（Serum と同じく見出しの右）

private:
    IconButton prevPreset { "prev", IconButton::Icon::chevronLeft }, nextPreset { "next", IconButton::Icon::chevronRight };
    juce::ComboBox preset;
    IconButton undo { "undo", IconButton::Icon::undo }, redo { "redo", IconButton::Icon::redo },
        settings { "settings", IconButton::Icon::gear };
};

// キースイッチの鍵盤の色を変える鍵盤
class MadizerKeyboard : public juce::MidiKeyboardComponent
{
public:
    explicit MadizerKeyboard(juce::MidiKeyboardState& state);

protected:
    void drawWhiteNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour lineColour, juce::Colour textColour) override;
    void drawBlackNote(int note, juce::Graphics& g, juce::Rectangle<float> area, bool isDown, bool isOver,
                       juce::Colour noteFillColour) override;

private:
    // 見本：C0〜B0（ノート番号 24〜35。真ん中の C＝C3 の表記）
    static bool isKeyswitch(int note) { return note >= 24 && note < 36; }
};

// 下段（演奏）：ホイール、MACRO、鍵盤、ボイス数・ボイスモード・グライド。どのページでも見える
class BottomBar : public juce::Component
{
public:
    explicit BottomBar(juce::MidiKeyboardState& state);
    void paint(juce::Graphics& g) override;
    void resized() override;
    juce::ComboBox& getVoices() { return voices; }
    juce::Slider& getPitchWheel() { return pitchWheel; }
    std::function<void(double)> onPitchWheel;   // -1〜1。動かしたとき・手を離して真ん中に戻ったとき
    std::function<void(double)> onModWheel;     // 0〜1（CC 1 として送る。M5）
    MacroStrip& getMacros() { return macros; }
    juce::Slider& getModWheel() { return modWheel; }

private:
    juce::Slider pitchWheel, modWheel;
    juce::Label pitchLabel, modLabel;
    MacroStrip macros;
    std::unique_ptr<Knob> glide;
    juce::ComboBox voices, voiceMode;
    MadizerKeyboard keyboard;
};

// まだ配置を決めていないページ
class PlaceholderPage : public juce::Component
{
public:
    PlaceholderPage(const juce::String& componentId, const juce::String& title, const juce::String& note);
    void paint(juce::Graphics& g) override;

private:
    juce::String title, note;
};

// MAIN ページ（案 1。10 §3.5）
class MainPage : public juce::Component, public StateHolder
{
public:
    MainPage();
    void paint(juce::Graphics& g) override;
    void resized() override;
    juce::var saveState() const override;   // スライスの区切りと設定（A/B）
    void loadState(const juce::var& state) override;

    SampleModel& getModel() { return model; }   // PRE ページと共有する
    LfoPanel& getLfoPanel() { return lfo; }     // MOD ページの LFO の大きな表示と共有する
    void refreshSelection();                    // ほかのページで選ぶスライスを変えたあと
    // パラメータとのつなぎ（D-080）
    EnvPanel& getEnvPanel() { return env; }
    LayerPanel& getLayerPanel() { return layer; }
    WaveformView& getWaveform() { return waveform; }
    SequencePanel& getSequencePanel() { return sequence; }
    // 素材を読み込んだあと：波形と名前を差し替えて描き直す（peaks が空なら見本の波形のまま）
    void showMaterial(std::vector<float> peaks, const juce::String& name);

    // レイヤー（M6b）：スライスの区切りと設定・伸び縮みの印はレイヤーごとに持ち、選んだレイヤーのものを出す。
    // ステップ列は全体で 1 本（D-038）なので、替えても残す
    LayerList& getLayerList() { return layers; }
    int getCurrentLayer() const { return currentLayer; }
    void selectLayer(int index);
    std::function<void(int oldLayer, int newLayer)> onLayerChanged;   // レイヤーを替えたあと（エディタがつなぎ直す）

private:
    void selectSlice(int index);
    juce::var layerModelVar() const;   // 今のモデルの中身（ステップ列は除かない。読むときに今のステップ列で上書きする）
    void loadLayerModel(const juce::var& v);
    int currentLayer = 0;
    std::array<juce::var, 4> layerModels;   // 出していないレイヤーの中身（出しているレイヤーの分は model にある）
    juce::var defaultModel;                 // 中身のないレイヤーを初めて出すときの形

    SampleModel model;   // 部品より先に作る
    LayerList layers;
    LayerPanel layer;
    WaveformView waveform { model };
    SlicePanel slice;
    EnvPanel env;
    LfoPanel lfo;
    SequencePanel sequence { model };
};

// PRE の処理の右クリックのメニューの項目（CHAIN の行と PROCESS の帯の見出しで同じ。設計書 §4.2）
enum class StepMenuItem
{
    copy = 1, paste, pasteLinked, duplicate, duplicateLinked, pasteToAllSlices, pasteLinkedToAllSlices, makeUnique,
    remove, moveUp, moveDown, applyLinkedToOtherSlices, applyToOtherSlices
};

// PRE ページ（案 A。設計書：docs/superpowers/specs/2026-12-08-pre-page-design.md、2026-12-08-pre-stack-design.md）
// 左に素材単位のチェーン、右にリージョン単位のチェーン、中央の上に処理の設定を全部並べる PROCESS、下に解析。
// スライスの区切りと選択は MAIN の SampleModel を共有する
class PrePage : public juce::Component, public StateHolder
{
public:
    PrePage(SampleModel& model, std::function<void()> onSliceChanged);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void visibilityChanged() override;
    juce::var saveState() const override;   // チェーン（SOURCE とスライスごと。A/B）
    void loadState(const juce::var& state) override;

    void stepSlice(int delta);    // SLICE CHAIN の ◀ ▶
    void selectSlice(int index);  // そのスライスを選ぶ（MAIN の選択も変わる）。ANALYSIS のクリック
    ProcessStack& getProcessStack() { return process; }
    AnalysisView& getAnalysisView() { return analysis; }

    // ---- コピー・貼り付け・Linked（設計書 2026-12-09-pre-copy-linked-design.md §4.1・§4.2） ----
    std::vector<PreChain*> allChains();   // SOURCE と、今あるすべてのスライスのチェーン
    void copyStep(PreStage stage, int index);
    bool canPaste(PreStage stage) const;   // クリップボードがあり、その段に置ける
    bool canPasteToAllSlices() const;      // クリップボードがあり、SLICE に置ける
    void pasteStep(PreStage stage, int afterIndex, bool linked);   // afterIndex の下（-1 なら末尾）に入れて選ぶ
    void duplicateStep(PreStage stage, int index, bool linked);    // すぐ下に入れて選ぶ。クリップボードは変えない
    void pasteToAllSlices(bool linked);                            // すべてのスライスの末尾へ
    void makeUnique(PreStage stage, int index);
    // 今のスライスの index の処理を、ほかのすべてのスライスの末尾へ（2026-12-09 朝の要望。クリップボードは使わない）。
    // linked なら元と同じ組にし、同じ組の処理をすでに持つスライスには足さない
    void applyToOtherSlices(int index, bool linked);
    bool canApplyToOtherSlices(int index);
    const PreClipboard& getClipboard() const { return clipboard; }

    // 右クリックのメニュー。できない項目は灰色、Make Unique は Linked のときだけ
    juce::PopupMenu stepMenu(PreStage stage, int index);
    void runStepMenu(PreStage stage, int index, int result);
    void showStepMenu(PreStage stage, int index, juce::Component& target);

    // ---- キー（D-072）：処理を選んでいる間だけ Ctrl+C・Ctrl+V・Ctrl+Shift+V・Ctrl+D・Esc を受け取る ----
    void takeKeys();
    void releaseKeys();
    bool isTakingKeys() const { return takingKeys; }
    // CHAIN の欄と PROCESS の帯の見出しの外を押したら返す（窓のどこを押しても、全体のマウスの通知から呼ぶ）
    void releaseKeysIfOutside(const juce::MouseEvent& e);
    bool keyPressed(const juce::KeyPress& key) override;
    ~PrePage() override;

private:
    PreChain* chainFor(PreStage stage);
    ChainPanel& panelFor(PreStage stage) { return stage == PreStage::source ? sourcePanel : slicePanel; }
    int insertAndSelect(PreStage stage, int at, PreStep step);   // 入れた処理の uid を返す
    void linksChanged();   // 処理を足した・組を変えたあと：uid を振り、1 つだけの組を外し、一覧と帯を直す
    void syncSlice();       // 選んでいるスライスのチェーンを出す。分け直していたらスライスのチェーンを消す
    void updateProcess();   // チェーンが変わったあと：PROCESS の帯を作り直し、ANALYSIS を描き直す
    void updateAnalysis();
    juce::String sliceTitle() const;

    SampleModel& model;
    std::function<void()> sliceChanged;
    PreChain source;
    std::map<int, PreChain> slices;
    int knownGeneration = 0;
    PreClipboard clipboard;
    int nextUid = 1;   // 次に振る処理の番号。戻らない（消した番号を使い回さない）
    bool takingKeys = false;

    struct KeyRelease : juce::MouseListener
    {
        explicit KeyRelease(PrePage& p) : page(p) {}
        void mouseDown(const juce::MouseEvent& e) override { page.releaseKeysIfOutside(e); }
        PrePage& page;
    };
    KeyRelease keyRelease { *this };

    ChainPanel sourcePanel { "source-chain", "SOURCE CHAIN", PreStage::source };
    ChainPanel slicePanel { "slice-chain", "SLICE CHAIN", PreStage::slice };
    ProcessStack process;
    AnalysisView analysis { model };
};
} // namespace madizer::gui
