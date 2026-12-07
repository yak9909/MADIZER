#pragma once

#include "gui/EnvScale.h"
#include "gui/SampleModel.h"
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
// ふつうのサンプラーとしても使う（10 §3.5.1）：
//   波形の上の細い帯をクリック・ドラッグ → 再生の開始位置（Q-419）
//   Ctrl ＋ドラッグ → ループの範囲。ループの両端の印をドラッグして動かす（Harmor と同じ）
class WaveformView : public Panel
{
public:
    explicit WaveformView(SampleModel& model);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void setLayerName(const juce::String& name);
    void refresh();
    std::function<void(int)> onSliceSelected;   // スライスを選んだ・分け直した
    std::function<void()> onRegionEdited;       // 開始位置・ループを動かした

private:
    enum class Drag { none, playStart, loopNew, loopStart, loopEnd };
    juce::Rectangle<int> waveBounds() const;
    juce::Rectangle<int> cursorLane() const;   // 開始位置のカーソルを置く帯
    float toTime(int x) const;
    float toX(float t) const;
    Drag hitTest(juce::Point<int> p) const;

    SampleModel& model;
    juce::String layerName { "Voice" };
    std::vector<float> peaks;                 // 見本用の波形（決まった式で作る）
    Drag drag = Drag::none;
    float dragAnchor = 0.0f;
    juce::ComboBox sliceMethod;
    std::unique_ptr<Knob> sensitivity;
    juce::TextButton resliceButton { "RE-SLICE" }, autoLoopButton { "AUTO LOOP ALL" };
    juce::Label sourceLabel, sliceByLabel, hintLabel;
};

// SLICE：選んだスライスの設定（Slicex と同じく、選ぶと中身が切り替わる）。分けないときは REGION
class SlicePanel : public Panel
{
public:
    SlicePanel();
    void resized() override;
    void showRegion(int index, Region* region, bool whole);
    std::function<void()> onEnvSetChanged;
    std::function<void()> onRegionEdited;   // 開始位置・ループの設定を変えた（波形を描き直す）

private:
    void store();

    Region* current = nullptr;
    juce::ComboBox envSet, loop, key;
    Segmented end { { "GATE", "TRIGGER" } }, loopDir { { "FWD", "PING" } }, noteOff { { "STAY", "EXIT" } };
    juce::Label envSetLabel, endLabel, loopLabel, noteOffLabel, keyLabel;
    std::unique_ptr<Knob> start, tune, vol, pan;
    bool loading = false;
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

// MACRO 1〜8（D-045）。下段に 4 個 × 2 段で置き、どのページでも触れる（10 §3.5.1）
class MacroStrip : public juce::Component
{
public:
    MacroStrip();
    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    std::array<std::unique_ptr<Knob>, 8> macros;
};
} // namespace madizer::gui
