#pragma once

#include "gui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace madizer::gui
{
// 切り取り窓（D-009、D-048、01 §3.6。設計書 2026-12-11-phase2-analysis-design.md §3-9）。
// エディタ全体に重ねて暗くし、中央のパネルで素材の使う範囲を選ぶ。位置は元の音声のサンプル。キーは受け取らない（D-016）
class CropWindow : public juce::Component
{
public:
    struct Source
    {
        juce::String name;
        std::vector<float> peaks;   // 元の音声全体の波形（0〜1）
        juce::int64 length = 0;
        double sampleRate = 44100.0;
        std::function<juce::int64(juce::int64)> snap;   // 0 をまたぐ位置に寄せる
        std::function<juce::Range<juce::int64>(juce::Range<juce::int64>)> trim;   // 両端の無音を詰める
        // 試聴（スペース）：範囲を鳴らす・止める・鳴っているか
        std::function<void(juce::Range<juce::int64>)> preview;
        std::function<void()> stopPreview;
        std::function<bool()> isPreviewing;
    };

    // 波形の欄：ドラッグで範囲を引き、範囲の端の近く（6 画素）をつかむと端だけ動かす
    class Wave : public juce::Component
    {
    public:
        explicit Wave(CropWindow& owner);
        void paint(juce::Graphics& g) override;
        void mouseDown(const juce::MouseEvent& e) override;
        void mouseDrag(const juce::MouseEvent& e) override;
        void mouseMove(const juce::MouseEvent& e) override;

    private:
        juce::int64 positionAt(int x) const;
        float xOf(juce::int64 pos) const;
        CropWindow& owner;
        enum class Grab { none, start, end, fresh } grab = Grab::none;
        juce::int64 anchor = 0;
    };

    CropWindow();
    ~CropWindow() override;
    void open(Source source, juce::Range<juce::int64> current);
    juce::Range<juce::int64> getRange() const { return range; }
    void dismiss();   // 何も呼ばずに閉じる（素材が入れ替わったとき）
    // 開いている間だけキーを受け取る（D-086。D-016 の例外）：スペースで試聴の再生・停止、Enter で OK、Esc で CANCEL
    bool keyPressed(const juce::KeyPress& key) override;
    void togglePreview();
    std::function<void(juce::Range<juce::int64>)> onApply;
    std::function<void()> onCancel;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override {}   // 窓の外のクリックを下の画面に通さない

private:
    class Body;
    void setRange(juce::int64 start, juce::int64 end, bool snapEdges);
    void updateInfo();
    void close(bool apply);
    void releaseKeys();

    Source source;
    juce::Range<juce::int64> range, initial;
    std::unique_ptr<Body> body;
    Wave wave { *this };
    juce::Label info;
    juce::TextButton snapButton { "SNAP TO ZERO" }, trimButton { "TRIM SILENCE" }, wholeButton { "WHOLE" },
        cancelButton { "CANCEL" }, okButton { "OK" };
};
} // namespace madizer::gui
