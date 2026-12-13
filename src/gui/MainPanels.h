#pragma once

#include "core/HarmonicModel.h"
#include "core/WaveformPyramid.h"
#include "gui/EnvScale.h"
#include "gui/LfoShape.h"
#include "gui/SampleModel.h"
#include "gui/WaveView.h"
#include "gui/Widgets.h"

#include <array>
#include <memory>
#include <optional>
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
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    std::function<void(int)> onSelect;
    juce::String getName(int index) const { return rows[(size_t) index].name; }
    // 行の中身（M6b）：名前は素材のファイル名、detail は再生方式。オンオフは電源ボタン（パラメータにつなぐ）
    void setRow(int index, const juce::String& name, const juce::String& detail);
    void setSelected(int index);
    int getSelected() const { return selected; }
    IconButton& getPower(int index) { return *powerButtons[(size_t) juce::jlimit(0, 3, index)]; }
    juce::Rectangle<int> rowBounds(int index) const;
    int getHoveredRow() const { return hovered; }   // カーソルの下の行（なければ -1）

private:
    void setHovered(int index);
    int rowAt(juce::Point<int> p) const;

    struct Row { juce::String name, detail; bool used; };
    // 最初は素材なし（見本の名前は出さない。M7）。名前と再生方式はエディタが入れ、オンオフはパラメータ（レイヤー 1 だけオン）
    std::array<Row, 4> rows {{ { "(empty)", "Resample", true }, { "(empty)", "Resample", false },
                               { "(empty)", "Resample", false }, { "(empty)", "Resample", false } }};
    std::array<std::unique_ptr<IconButton>, 4> powerButtons;
    int selected = 0;
    int hovered = -1;
};

// LAYER：選んでいるレイヤーの再生方式と方式ごとのつまみ、ピッチ、フォルマント、音量・パン、ユニゾン
// 段ごとに「見出しの文字＋細い横線」で区切り、つまみは 56 px の 4 列にそろえる（10 §3.5.2）
class LayerPanel : public Panel
{
public:
    LayerPanel();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void showLayer(int index, const juce::String& name);
    // パラメータにつなぐつまみ（D-080）："oct" "sem" "fin" "crs" "vol" "pan"、ユニゾン "unison" "detune" "spread" "randstart"
    Knob& knob(const juce::String& id);   // ほかに再生方式の "speed"、フォルマントの "keep" "shift"（M4）
    juce::ComboBox& getPlayback() { return playback; }
    juce::ComboBox& getWave() { return wave; }   // 波形テーブルの元（Wavetable のときだけ出す。D-014）
    juce::Button& getStretch() { return stretchButton; }   // リサンプル再生のタイムストレッチ（2026-12-12）
    // グラニュラー（2026-12-12、設計書 2026-12-12-granular-design.md）：オン・オフと SYNC。つまみは knob("grainsize") など
    juce::Button& getGrain() { return grainButton; }
    juce::Button& getGrainSync() { return grainSyncButton; }
    // GRAIN の PERIOD（1 周期の粒。オフで CLOUD）と SEAM（2026-12-12 夜）。つまみは knob("grainrandom") など
    juce::Button& getGrainPeriod() { return grainPeriodButton; }
    juce::Button& getGrainSeam() { return grainSeamButton; }
    // 見出しの右の SOUND / GRAIN の切り替え（0：ピッチ〜ユニゾン、1：グラニュラー）
    void showPage(int page);
    int getPage() const { return page; }

private:
    void showMethodKnobs();   // 再生方式に合うつまみだけを出す（05 §3.6・§3.7）
    bool stretchShown = false, grainShown = false, periodShown = true;
    int page = 0;
    Segmented pageTabs { { "SOUND", "GRAIN" } };   // 見出しの素材の名前（VOICE など）と紛らわしくない名前
    juce::TextButton grainButton { "GRAIN" }, grainSyncButton { "SYNC" };
    std::unique_ptr<Knob> grainSize, grainDensity, grainSpray, grainPitch, grainPan;
    juce::TextButton grainPeriodButton { "PERIOD" }, grainSeamButton { "SEAM" };
    std::unique_ptr<Knob> grainRandom, grainMelt, grainBreath, grainHuman, grainSeamWidth, grainLayers, grainWidth;
    std::unique_ptr<Knob> harmonics, noise;   // 再合成の倍音の数と残りの大きさ（2026-12-12 夜）
    juce::Label grainNote;   // Resample 以外のときの説明

    struct Heading
    {
        juce::String text;
        juce::Rectangle<int> area;   // 文字と横線を描く範囲（右に部品があるときは、その手前まで）
    };
    std::vector<Heading> headings;
    juce::Rectangle<int> formantStageName;   // 前段・後段の切り替えの下の名前

    juce::ComboBox playback, wave;
    juce::TextButton stretchButton { "STRETCH" };
    Segmented formantStage { { "PRE", "POST" }, 1 };   // フォルマントを再生方式の前でかけるか後でかけるか（D-019）
    juce::Label methodNote;
    std::unique_ptr<Knob> speed, scan, frame;   // 再生方式ごと：PSOLA・再合成の速さ、再合成の位置、波形テーブルのフレーム
    std::unique_ptr<Knob> oct, sem, fin, crs, keep, shift, vol, pan, unison, detune, spread, randomStart, blend;
};

// SAMPLE の右クリックのメニューの項目（D-076）：範囲の両端に印、その位置に印、印を消す
enum class StretchMenuItem { addMarkers = 1, addMarker, removeMarker, cropSample, addSlice, removeSlice, findLoop, setGrainZone, clearGrainZone };

// SAMPLE：波形とスライス（Simpler と同じく、分け方のつまみを波形のすぐ下に置く）
// ふつうのサンプラーとしても使う（10 §3.5.1）：
//   波形の上の細い帯をクリック・ドラッグ → 再生の開始位置（Q-419）
//   ドラッグ → 範囲の選択。右クリックで伸び縮みの印を付け、印を左右にドラッグして伸び縮み（D-076。REAPER と同じ）
//   Ctrl ＋ドラッグ → ループを探す範囲（D-067）。ループの両端の印をドラッグして動かす（Harmor と同じ）

// 押すと onClick を呼ぶ文字（SAMPLE の見出しのファイル名）
class ClickLabel : public juce::Label
{
public:
    std::function<void()> onClick;
    void mouseUp(const juce::MouseEvent& e) override
    {
        if (onClick && e.mouseWasClicked() && !e.mods.isPopupMenu())
            onClick();
    }
};

class WaveformView : public Panel, public juce::FileDragAndDropTarget
{
    void paintOverlay(juce::Graphics& g, juce::Rectangle<int> area, float waveTop, float midY, float half);
public:
    explicit WaveformView(SampleModel& model);
    // 素材の読み込み（D-080）：見出しのファイル名を押す、または波形の欄にファイルを落とす
    std::function<void(const juce::File&)> onFileChosen;
    // 右クリックの Crop Sample...（切り取り窓を開き直す。D-048）。素材がないときは灰色
    std::function<void()> onCropRequested;
    void setCropAvailable(bool available) { cropAvailable = available; }
    void reslice();   // 今の SLICE BY と SENS で分け直す（D-024：手で直した内容は残さない）
    int boundaryAt(int x) const;
    // スライスの区切り（スライスの印）をつかめる所：区切りの線の ±6 px か、番号の札（スライス 2 から。札はその区切りのつまみ）。
    // なければ -1（2026-12-12 の指摘「SLICE マーカーを編集する機能がない」：線しかつかめず、印もカーソルもなかった）
    int boundaryAtPoint(juce::Point<int> p) const;
    juce::Rectangle<float> sliceTag(int index) const;   // x の近く（5 画素）にあるスライスの区切りの番号。なければ −1
    void chooseFile();
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    // ホイールで拡大縮小（マウスの位置を中心に）、Shift ＋ホイールで左右に送る（waveview::applyWheel）。
    // ミドルクリック＋ドラッグで左右にスクロール（10 §3.5.1）
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void setLayerName(const juce::String& name);
    void setView(float start, float length);   // 表示する範囲（0〜1 の中の位置と長さ）
    // 鳴っている位置のカーソル（素材の長さに対する 0〜1。負なら出さない。2026-12-13）
    void setPlayhead(float t);
    float getPlayhead() const { return playhead; }
    // 再生方式に合わせて波形に重ねるもの（⑦、設計書 2026-12-12-playback-rework-design.md §1-7）。位置はすべて素材の長さに対する 0〜1
    // 素材の波形（拡大に合わせた最小・最大。D-109）。なければ見本の山（peaks）で描く
    void setWaveSource(madizer::WaveformPyramidPtr source)
    {
        if (source == waveSource)
            return;
        waveSource = std::move(source);
        harmonicImageKey = {};
        repaint();
    }
    bool hasWaveSource() const { return waveSource != nullptr; }

    struct PlaybackOverlay
    {
        // 再生方式ごとの見え方（D-109）：resample・stretch は波形、psola は周期の位置とピッチ、resynth は倍音の動き、
        // wavetable はフレーム、grain・grainZone は粒を取る所
        enum Mode { none, psola, wavetable, grain, grainZone, resynth, stretch };
        Mode mode = none;
        std::shared_ptr<const madizer::HarmonicModel> harmonics;   // Resynth：倍音の動き（なければ波形だけ）
        float zoneStart = 0.0f, zoneEnd = 0.0f;   // GRAIN の PERIOD：ゾーン（決めていなければ一番長い有声の区間）
        bool zoneAuto = false;                    // 決めていない（自動の区間）
        std::vector<float> marks;           // PSOLA：周期の位置
        std::vector<float> pitchHz;         // PSOLA：刻みごとのピッチ（無声は 0）
        float frameStep = 0.0f;             // pitchHz の 1 刻みの長さ（0〜1）
        std::vector<float> frames;          // Wavetable：素材から作ったフレームの位置
        float spray = 0.0f;                 // GRAIN：SPRAY の片側の幅（0〜1）
        bool operator==(const PlaybackOverlay& o) const
        {
            // 中身まで比べる（素材を読み直しても数は同じことが多い：声の波形テーブルはほぼいつも 64 フレーム）
            return mode == o.mode && marks == o.marks && pitchHz == o.pitchHz && frames == o.frames && spray == o.spray
                   && frameStep == o.frameStep && zoneStart == o.zoneStart && zoneEnd == o.zoneEnd && zoneAuto == o.zoneAuto
                   && harmonics == o.harmonics;
        }
    };
    void setPlaybackOverlay(PlaybackOverlay o);
    const PlaybackOverlay& getPlaybackOverlay() const { return overlay; }
    float getViewStart() const { return viewStart; }
    float getViewLength() const { return viewLength; }
    int xOf(float t) const;                     // 素材の位置 t（0〜1）の x
    int getHoveredSlice() const { return hoveredSlice; }   // カーソルの下のスライス（なければ -1。分けないときも -1）
    static constexpr float minViewLength = 1.0f / 32.0f;   // 一番拡大したとき：全体の 1/32
    void refresh();
    std::function<void(int)> onSliceSelected;   // スライスを選んだ・分け直した
    std::function<void()> onRegionEdited;       // 開始位置・ループを動かした

    // ループ候補を送る（04 §3.2.5.1）。delta は +1（次）か -1（前）
    void stepCandidate(int delta);
    // 選んでいるリージョンの、ループを探す範囲を決める（Ctrl ＋ドラッグを離したとき。D-067）
    void setSearchRange(float a, float b);

    // ---- 伸び縮みの印（D-076。REAPER のストレッチマーカー。設計書 2026-12-09-stretch-markers-design.md、
    //      印を素材全体のものにしてうしろを押す形は 2026-12-09-stretch-push-design.md） ----
    // 範囲：波形の上を横に layout::dragStart 以上ドラッグして選ぶ。スライスをまたいでよい（素材の位置で持つ）
    bool hasSelection() const { return selectionEnd > selectionStart; }
    float getSelectionStart() const { return selectionStart; }
    float getSelectionEnd() const { return selectionEnd; }
    void setSelection(float a, float b);
    void clearSelection();
    // 右クリックのメニュー（x は波形の上の位置）：印の上なら Remove Stretch Marker、範囲の中なら Add Stretch Markers、
    // ほかは Add Stretch Marker（その位置に 1 つ）
    // y を渡すと、その点がスライスの区切りの札の上でも Remove Slice Boundary を出す（2026-12-13）。-1 なら x だけで見る
    juce::PopupMenu stretchMenu(int x, int y = -1);
    void runStretchMenu(int x, int result, int y = -1);
    int getHoveredBoundary() const { return hoveredBoundary; }
    int stretchMarkerAt(juce::Point<int> p) const;   // 印の縦の線の上（左右 5 px）なら印の番号、なければ -1
    int stretchMarkerX(int index) const;             // 印の x

private:
    PlaybackOverlay overlay;
    madizer::WaveformPyramidPtr waveSource;
    void paintWave(juce::Graphics& g, juce::Rectangle<int> area, float waveTop, float midY, float half, const Region& region);
    void paintHarmonics(juce::Graphics& g, juce::Rectangle<int> area, float waveTop);
    juce::Image harmonicImage;   // Resynth の倍音の動き（表示の範囲・大きさが変わったときだけ作り直す）
    struct HarmonicImageKey
    {
        const void* model = nullptr;
        float viewStart = 0.0f, viewLength = 0.0f, stretched = 0.0f;
        int width = 0, height = 0;
        bool operator==(const HarmonicImageKey&) const = default;
    } harmonicImageKey;
    enum class Drag { none, playStart, searchNew, loopStart, loopEnd, scroll, select, stretchMarker, boundary, loopFade };
public:
    // ループのフェードのつまみ（フェードの始まり。波形の上の方。前向きのループのときだけ。2026-12-13）。なければ {-1, -1}
    juce::Point<float> loopFadeHandle() const;
private:
    int draggedBoundary = -1;
    void stretchChanged();                            // 描き直しと onRegionEdited
    float selectionStart = 0.0f, selectionEnd = 0.0f;
    float playhead = -1.0f;
    bool pressedOnWave = false;     // 波形を左ボタンで押した（動いたら範囲の選択を始める）
    float pressTime = 0.0f;
    int draggedMarker = -1;         // ドラッグしている印の番号
    // 表示の長さ：伸び縮みのあとの素材全体の長さ。印をドラッグしている間は、つかんだときの長さに止める
    // （止めないと目盛りが変わって印がカーソルから逃げる。離したら新しい長さで画面に収め直す）
    float frozenLength = 1.0f;
    float displayLength() const;
    // 表示の範囲を最後に収めたときの素材の長さ。長さが変わったら rescaleView で収め直す
    float fittedLength = 1.0f;
    // 新しい素材の長さで画面に収め直す。全体を見ていたら全体のまま、拡大していたら同じ時間の所を見続ける
    void rescaleView();
    // 印をつかんだときに決める、伸び縮みさせる区間（SampleModel の区間の番号）と、その向き。
    // 右の区間を伸ばすとき（pushLeft）は、区間より前を左へ押す（データでは区間のうしろを右へずらし、
    // ドラッグの間は表示を leftShift だけずらして、前が左へ動いて見えるようにする）
    // 区間の番号は SampleModel::stretchSegmentFor。-1 なら印が 1 つで、印が動くだけ
    int draggedSegment = -1;
    bool pushLeft = false;
    int grabX = 0;                  // つかんだ x（動いた量だけを使うので、つかんだだけでは印が跳ばない）
    float grabDuration = 0.0f;      // つかんだときの区間の長さ（印が 1 つのときは印の素材の位置）
    float leftShift = 0.0f;         // ドラッグの間の表示のずれ（鳴らすときの位置）。離したら収め直して 0 に
    bool markerMoved = false;       // layout::dragStart 以上動いたら印を動かし始める
    juce::Rectangle<int> waveBounds() const;
    juce::Rectangle<int> cursorLane() const;   // 開始位置のカーソルを置く帯
    // 表示の位置：鳴らすときの位置（伸び縮みのあと）と x の行き来
    float viewTime(int x) const;
    float viewX(float position) const;
    // 素材の位置と x の行き来（伸び縮みの印で読み替える）。開始位置・ループ・範囲などはこちら
    float toTime(int x) const;
    float toX(float t) const;
    Drag hitTest(juce::Point<int> p) const;
    int candidateAt(juce::Point<int> p) const; // 候補の印の上なら番号、なければ -1
    int sliceAt(juce::Point<int> p) const;     // 波形の欄の中ならその位置のスライス、なければ -1
    void setHoveredSlice(int index);
    void updateCandidateLabel();
    int hoveredSlice = -1;
    int hoveredBoundary = -1;   // カーソルの下のスライスの区切り（線か札。光らせる）
    int boundaryForMenu(int x, int y) const { return y >= 0 ? boundaryAtPoint({ x, y }) : boundaryAt(x); }

    SampleModel& model;
    juce::String layerName { "Voice" };
    const std::vector<float>& peaks;          // 描く波形（SampleModel::peaks。素材を読むまでは見本の波形）
    std::unique_ptr<juce::FileChooser> chooser;
    bool cropAvailable = false;
    Drag drag = Drag::none;
    float dragAnchor = 0.0f, dragCurrent = 0.0f;   // 探す範囲を引いている間の両端
    float viewStart = 0.0f, viewLength = 1.0f;     // 表示している範囲
    float scrollStartView = 0.0f;                  // ミドルクリックでスクロールを始めたときの viewStart
    juce::ComboBox sliceMethod;
    std::unique_ptr<Knob> sensitivity;
    // ループのクロスフェード（選んでいるスライスのループの長さに対する %。前向きのループだけ効く。2026-12-13）
    std::unique_ptr<Knob> loopFade;
    juce::ComboBox cycleGroup;   // ループ候補の周期の数の絞り込み（ANY・1・2-3・4-6・8-12・16+。2026-12-13）
    juce::Label cycleLabel;
public:
    Knob& getLoopFade() { return *loopFade; }
    juce::ComboBox& getCycleGroup() { return cycleGroup; }
private:
    juce::TextButton resliceButton { "RE-SLICE" }, autoLoopButton { "AUTO LOOP ALL" };
    IconButton prevLoop { "previous loop", IconButton::Icon::chevronLeft }, nextLoop { "next loop", IconButton::Icon::chevronRight };
    ClickLabel sourceLabel;
    juce::Label sliceByLabel, loopLabel, candidateLabel;
};

// SLICE：選んだスライスの設定（Slicex と同じく、選ぶと中身が切り替わる）。分けないときは REGION
class SlicePanel : public Panel
{
public:
    SlicePanel();
    void paint(juce::Graphics& g) override;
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
    juce::Rectangle<int> soundHeading;   // つまみの段の見出し（LAYER と同じ形）
    bool loading = false;
};

// ENV のグラフ：時間の目盛り、縮尺の固定と自動（10 §3.8、D-062）。
// A・D・R の区間の真ん中の丸を上下にドラッグしてカーブを曲げる（LFO と同じ操作。D-077）。
// Shift ＋ダブルクリックで直線に戻す
class EnvGraph : public juce::Component
{
public:
    EnvGraph();
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    void setEnvelope(const envscale::Adsr& env);
    const envscale::Adsr& getEnvelope() const { return env; }
    void setLocked(bool shouldLock);
    bool isLocked() const { return locked; }
    void beginEdit();   // つまみのドラッグの間は、Lock 中でも縮尺を変えない
    void endEdit();
    double getVisibleMs() const;
    std::function<void(bool)> onLockChanged;
    std::function<void(const envscale::Adsr&)> onCurveChanged;   // 丸でカーブを変えたあと
    // 点のドラッグで時間・サステインを変えたあと（Serum・Vital と同じ操作。2026-12-12 の要望）
    std::function<void(const envscale::Adsr&)> onPointsChanged;
    int pointAt(juce::Point<float> pos) const;   // 動かせる点（1：ATTACK の頂点、2：DECAY の終わり、3：サステインの終わり、4：RELEASE の終わり）。なければ -1
    juce::Point<float> pointPosition(int index) const { return geometry().p[(size_t) juce::jlimit(0, 4, index)]; }

    // カーブの丸の位置（グラフの座標）。押せない区間（幅や高さがほとんどない）は空
    std::optional<juce::Point<float>> curveHandle(int segment) const;

private:
    struct Geometry
    {
        juce::Rectangle<float> plot, inner;
        std::array<juce::Point<float>, 5> p;   // 始まり、ATTACK の頂点、DECAY の終わり、NOTE OFF、RELEASE の終わり
    };
    Geometry geometry() const;
    juce::Rectangle<float> plotBounds() const;
    void zoomBy(double factor);
    int curveAt(juce::Point<float> pos) const;

    envscale::Adsr env;
    bool locked = false;
    bool editing = false;
    double visibleMs = 1000.0;   // 固定の縮尺のときの表示の長さ
    double frozenMs = 1000.0;    // ドラッグ中に保つ表示の長さ
    double dragStartMs = 1000.0;
    int dragCurve = -1, hoverCurve = -1;
    int dragPoint = -1, hoverPoint = -1;
    envscale::Adsr dragStartEnv;
    double dragStartPower = 0.0;
};

// 中身を A/B で入れ替える部品（10 §3.9）。つまみなどの値とは別に、部品の中だけにある状態を出し入れする
class StateHolder
{
public:
    virtual ~StateHolder() = default;
    virtual juce::var saveState() const = 0;
    virtual void loadState(const juce::var& state) = 0;
};

// ENV：ENV 1〜4 とスライスの ENV のセット（D-027、D-057）。LFO を隣に置くため、幅を詰めてある（10 §3.5.1）
class EnvPanel : public Panel, public StateHolder
{
public:
    EnvPanel();
    void paint(juce::Graphics& g) override;
    void resized() override;
    void showSet(int setIndex, int sliceIndex);
    // セットの値の出し入れ（D-080。セット 0 を ENV 1 のパラメータとつなぐ）。表示中のセットなら、つまみとグラフも直す
    // 番号 0・1 は ENV 1 のセット A・B、2〜4 は ENV 2〜4（M5。モジュレーションのソース。スライスのセットとは別に 1 つずつ）
    envscale::Adsr getSet(int index) const { return sets[(size_t) juce::jlimit(0, (int) sets.size() - 1, index)]; }
    static constexpr int firstModEnv = 2;
    int getShownSet() const { return currentSet; }   // 選んでいるスライスのセット（段階 1 ではこのセットが鳴る）
    void setSet(int index, const envscale::Adsr& e);
    juce::var saveState() const override;
    void loadState(const juce::var& state) override;
    void selectEnv(int index);   // 0：ENV 1（スライスのセット）、1〜3：ENV 2〜4
    int getEnvTab() const { return envTab; }
    juce::Slider& getKnob(int adsr) { return std::array { a.get(), d.get(), s.get(), r.get() }[(size_t) juce::jlimit(0, 3, adsr)]->getSlider(); }

private:
    void loadKnobs();
    void storeKnobs();
    int shownIndex() const { return envTab == 0 ? currentSet : firstModEnv + envTab - 1; }   // つまみとグラフが出している sets の番号

    Segmented envIndex { { "1", "2", "3", "4" } };
    ModSourceHandle handle { "ENV 1" };
    IconButton lockButton { "lock", IconButton::Icon::lock };
    EnvGraph graph;
    std::unique_ptr<Knob> a, d, s, r;
    // セット B の初期値はセット A（ENV 1 のパラメータの初期値）と同じ（見本の値をやめた。M7）
    std::array<envscale::Adsr, 5> sets {{ { 12.0, 320.0, 0.72, 180.0 }, { 12.0, 320.0, 0.72, 180.0 },
                                          { 0.0, 500.0, 0.0, 200.0 }, { 0.0, 500.0, 0.0, 200.0 }, { 0.0, 500.0, 0.0, 200.0 } }};
    int currentSet = 0, currentSlice = 2, envTab = 0;
    bool loading = false;
};

// LFO の形の編集（Vital と同じ操作。10 §3.5.2、D-070）
//   点をドラッグ：動かす（格子に寄せる。Alt を押している間は寄せない）
//   点と点の間の小さな丸を上下にドラッグ：カーブを曲げる。Shift ＋ダブルクリックで直線に戻す
//   何もないところ・線をダブルクリック：点を足す。点をダブルクリック・右クリック：消す
class LfoEditor : public juce::Component
{
public:
    explicit LfoEditor(LfoShape& shape);
    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void setShape(LfoShape& newShape);
    int gridX = 4, gridY = 4;
    std::function<void()> onEdited;

private:
    juce::Rectangle<float> plot() const;
    juce::Point<float> toScreen(double x, double y) const;
    juce::Point<double> fromScreen(juce::Point<float> p) const;
    int pointAt(juce::Point<float> p) const;
    int handleAt(juce::Point<float> p) const;

    LfoShape* shape;
    int dragPoint = -1, dragHandle = -1, hoverPoint = -1, hoverHandle = -1;
    double dragStartPower = 0.0;
};

// LFO 1〜6（D-045、09 §3.3）。Vital の LFO と同じく、形を点で描く（D-070）。ENV の右に置く（D-065）
class LfoPanel : public Panel, public StateHolder
{
public:
    LfoPanel();
    void resized() override;
    juce::var saveState() const override;
    void loadState(const juce::var& state) override;

    // 拍に合わせるときの長さの一覧（RATE の値は、この一覧の番号）
    static juce::StringArray divisions() { return { "8 bar", "4 bar", "2 bar", "1 bar", "1/2", "1/4", "1/8", "1/16", "1/32" }; }

    // MOD ページの LFO の大きな表示（10 §3.5.1）から使う。LFO の中身を持つのはこの欄だけ
    static constexpr int count = 6;
    LfoShape& shapeOf(int index) { return lfos[(size_t) juce::jlimit(0, count - 1, index)].shape; }
    juce::Point<int> gridOf(int index) const;
    int presetOf(int index) const;               // 見本の形と同じならその番号、違えば -1（Custom）
    void loadPreset(int index, int kind);        // 見本の形で置き換える
    void shapeEdited(int index);                 // ほかの場所で形を変えたあと：描き直し、見本の名前を合わせる
    // 動き方と速さ（M5。エンジンへ送る）。mode：0 Trigger・1 Sync・2 Envelope、timing：0 Hz・1 Tempo・2 Dotted・3 Triplet
    struct Timing
    {
        int mode = 0, timing = 0;
        double hz = 2.0, division = 5.0, fade = 0.0, delay = 0.0;
    };
    Timing timingOf(int index) const
    {
        const auto& l = lfos[(size_t) juce::jlimit(0, count - 1, index)];
        return { l.mode, l.timing, l.hz, l.division, l.fade, l.delay };
    }
    std::function<void()> onStateLoaded;         // A/B で中身が入れ替わったあと

private:
    void updatePresetName();
    struct Lfo
    {
        LfoShape shape;
        int mode = 0, timing = 0, gridX = 4, gridY = 4;
        double hz = 2.0, division = 5.0, fade = 0.0, delay = 0.0;
    };
    void selectLfo(int index);
    void load();
    void store();

    Segmented lfoIndex { { "1", "2", "3", "4", "5", "6" } };
    ModSourceHandle handle { "LFO 1" };
    std::array<Lfo, 6> lfos;
    LfoEditor editor { lfos[0].shape };
    juce::ComboBox preset, mode, timing, gridX, gridY;
    juce::Label gridLabel;
    std::unique_ptr<Knob> rateHz, rateSync, fade, delay;
    int current = 0;
    bool loading = false;
};

// MODE：鳴らし方のモード（D-054）と、モードで変わる中身（順番ならステップ列）
// 順番のステップ列は SampleModel が持つ（スライスと一緒に保存・A/B）。M2
//   + STEP：選んでいるスライスを新しいステップとして末尾に足す。AUTO：ステップ N ＝ スライス N で作り直す
//   行をクリック：次に鳴らす位置にする。右クリック：選んでいるスライスをそのステップに重ねる・ステップを消す・上下へ動かす
enum class StepMenuChoice { addSelected = 1, remove, moveUp, moveDown };

class SequencePanel : public Panel
{
public:
    explicit SequencePanel(SampleModel& model);
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    int getHoveredRow() const { return hovered; }

    int getMode() const { return mode.getSelectedItemIndex(); }   // 0：Key Map、1：Sequence、2：Nearest Pitch（D-054）
    void setPosition(int step);                   // エンジンの位置を出す（次に鳴らすステップ）
    int getPosition() const { return current; }
    std::function<void(int)> onPositionChosen;    // 行をクリックしたとき
    void runStepMenu(int step, int choice);
    // レイヤー（M6c）：+ STEP・AUTO・重ねるは出しているレイヤーのスライスで作る。行にはレイヤーとスライスを出し、
    // そのレイヤーのスライスの数を超えた番号は ? で知らせる（sliceCount はレイヤーのスライスの数を返す）
    void setLayer(int index) { layer = index; repaint(); }
    std::function<int(int layer)> sliceCount;
    void setMode(int index) { mode.setSelectedItemIndex(index, juce::sendNotificationSync); }
    void refresh();                               // ステップ列が変わったあと

private:
    juce::Rectangle<int> listBounds() const;
    juce::Rectangle<int> stepRow(int index) const;
    int stepAt(juce::Point<int> p) const;   // 見えているステップの行の上なら番号、なければ -1
    juce::String stepText(int index) const;
    SampleModel& model;
    int layer = 0;
    int hovered = -1;
    juce::ComboBox mode;
    int current = 0;
    juce::TextButton addButton { "+ STEP" }, autoButton { "AUTO" };
    juce::TextButton toKeyButton { "TO KEY" };   // 順番の高さ（D-112）。オンで代表ピッチを押したキーに合わせる
};

// MACRO 1〜8（D-045）。下段に 4 個 × 2 段で置き、どのページでも触れる（10 §3.5.1）
class MacroStrip : public juce::Component
{
public:
    MacroStrip();
    void paint(juce::Graphics& g) override;
    void resized() override;
    Knob& knob(int index) { return *macros[(size_t) juce::jlimit(0, 7, index)]; }   // パラメータにつなぐ（M5）

private:
    std::array<std::unique_ptr<Knob>, 8> macros;
    std::array<std::unique_ptr<ModSourceHandle>, 8> handles;   // 名前の右の取っ手（Vital と同じ）
};
} // namespace madizer::gui
