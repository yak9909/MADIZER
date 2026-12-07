#pragma once

#include "gui/EnvScale.h"
#include "gui/Widgets.h"

#include <array>
#include <memory>
#include <vector>

namespace madizer::gui
{
// LAYERS：番号・名前・オンオフの並び（D-037、D-041。最大 4）
class LayerList : public Panel
{
public:
    LayerList();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    std::function<void(int)> onSelect;
    juce::String getName(int index) const { return rows[(size_t) index].name; }

private:
    juce::Rectangle<int> rowBounds(int index) const;

    struct Row { juce::String name, detail; bool used; };
    std::array<Row, 4> rows {{ { "Voice", "PSOLA", true }, { "Voice -1 oct", "PSOLA", true },
                               { "Saw", "Wavetable", true }, { "(empty)", "", false } }};
    std::array<std::unique_ptr<IconButton>, 4> powerButtons;
    int selected = 0;
};

// LAYER：選んでいるレイヤーの再生方式、ピッチ、フォルマント、音量・パン・ユニゾン
class LayerPanel : public Panel
{
public:
    LayerPanel();
    void resized() override;
    void showLayer(int index, const juce::String& name);

private:
    juce::ComboBox playback, formantMode;
    juce::Label playbackLabel, formantLabel;
    std::unique_ptr<Knob> oct, sem, fin, crs, keep, shift, vol, pan, unison, detune;
};

// SAMPLE：波形とスライス（Simpler と同じく、分け方のつまみを波形のすぐ下に置く）
class WaveformView : public Panel
{
public:
    WaveformView();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void setLayerName(const juce::String& name);
    std::function<void(int)> onSliceSelected;
    int getSelectedSlice() const { return selectedSlice; }
    int getNumSlices() const { return (int) sliceStarts.size(); }

private:
    juce::Rectangle<int> waveBounds() const;

    std::vector<float> peaks;                 // 見本用の波形（決まった式で作る）
    std::vector<float> sliceStarts;           // 0〜1
    int selectedSlice = 2;
    juce::ComboBox sliceMethod;
    std::unique_ptr<Knob> sensitivity;
    juce::TextButton resliceButton { "RE-SLICE" }, autoLoopButton { "AUTO LOOP ALL" };
    juce::Label sourceLabel, sliceByLabel;
};

// 1 つのスライスの設定（04 §3.4.1、§3.4.2、§3.2.5）
struct SliceSettings
{
    int envSet = 0;       // 0:A 1:B
    int end = 0;          // 0:Gate 1:Trigger
    int loop = 1;         // 0:Off 1:Auto 2:Manual
    int noteOff = 0;      // 0:ループを抜けない 1:離したら抜ける
    int key = 0;          // C3 からの半音
};

// SLICE：選んだスライスの設定（Slicex と同じく、選ぶと中身が切り替わる）
class SlicePanel : public Panel
{
public:
    SlicePanel();
    void resized() override;
    void showSlice(int index, SliceSettings* settings);
    std::function<void()> onEnvSetChanged;

private:
    void store();

    SliceSettings* current = nullptr;
    juce::ComboBox envSet, loop, key;
    Segmented end { { "GATE", "TRIGGER" } }, noteOff { { "STAY", "EXIT" } };
    juce::Label envSetLabel, endLabel, loopLabel, noteOffLabel, keyLabel;
    std::unique_ptr<Knob> vol, pan, tune, fade;
};

// ENV のグラフ：時間の目盛り、縮尺の固定と自動（10 §3.8、D-062）
class EnvGraph : public juce::Component
{
public:
    EnvGraph();
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    void setEnvelope(const envscale::Adsr& env);
    void setLocked(bool shouldLock);
    bool isLocked() const { return locked; }
    void beginEdit();   // つまみのドラッグの間は、Lock 中でも縮尺を変えない
    void endEdit();
    double getVisibleMs() const;
    std::function<void(bool)> onLockChanged;

private:
    juce::Rectangle<float> plotBounds() const;
    void zoomBy(double factor);

    envscale::Adsr env;
    bool locked = false;
    bool editing = false;
    double visibleMs = 1000.0;   // 固定の縮尺のときの表示の長さ
    double frozenMs = 1000.0;    // ドラッグ中に保つ表示の長さ
    double dragStartMs = 1000.0;
};

// ENV：ENV 1〜4 とスライスの ENV のセット（D-027、D-057）
class EnvPanel : public Panel
{
public:
    EnvPanel();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void showSet(int setIndex, int sliceIndex);

private:
    void loadKnobs();
    void storeKnobs();

    Segmented envIndex { { "1", "2", "3", "4" } };
    IconButton lockButton { "lock", IconButton::Icon::lock };
    EnvGraph graph;
    std::unique_ptr<Knob> a, d, s, r;
    std::array<envscale::Adsr, 2> sets {{ { 12.0, 320.0, 0.72, 180.0 }, { 4.0, 90.0, 0.0, 60.0 } }};
    int currentSet = 0, currentSlice = 2;
    bool loading = false;
};

// MODE：鳴らし方のモード（D-054）と、モードで変わる中身（順番ならステップ列）
class SequencePanel : public Panel
{
public:
    SequencePanel();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<int> listBounds() const;
    juce::Rectangle<int> stepRow(int index) const;
    juce::ComboBox mode;
    juce::StringArray steps { "L1:3 + L2:7", "L3:2", "L1:4 + L2:8", "L1:5 + L2:9", "L3:6", "L1:6 + L2:10" };
    int current = 1;
    juce::TextButton addButton { "+ STEP" }, autoButton { "AUTO" };
};

// MACRO 1〜8（D-045）。下段に置き、どのページでも触れる
class MacroStrip : public juce::Component
{
public:
    MacroStrip();
    void resized() override;

private:
    juce::Label caption;
    std::array<std::unique_ptr<Knob>, 8> macros;
};
} // namespace madizer::gui
