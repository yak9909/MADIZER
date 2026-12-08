# PRE の配置の変更、ホバーの印、ホイールでの拡大縮小、ドラッグの写し 作業計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 2026-12-09 の要望 6 つ（ホイールで拡大縮小、ホバーの印、ANALYSIS でスライスを選ぶ、PROCESS の並べ替えと半透明の写し、選んだ行の印、PRE の配置）を入れる。

**Architecture:** ホバーは部品ごとに「カーソルの下の番号」を持ち、`skin` の 1 つの値で明るくする。写しは `Widgets` の小さな部品 `DragGhost`（画像を半透明で描くだけ）を CHAIN と PROCESS で共有する。PROCESS の並べ替えは `PrePage` を通して一覧の `ChainPanel::moveStep` を呼ぶ。

**Tech Stack:** C++17、JUCE 8、Catch2（既存のまま）。

**Spec:** `docs/superpowers/specs/2026-12-09-pre-layout-hover-design.md`

## Global Constraints
- 画面の文字は英語（D-059）。コードのコメントは日本語。
- 余白と大きさは `src/gui/Layout.h` の値だけ（D-063、D-069）。足す値は `Layout.h` に足す。
- 影は使わない（D-068）。光は `skin::strokeGlow`・`fillGlow`（D-071）。
- キーボード入力を受け取らない（D-016）。新しい部品は `setWantsKeyboardFocus(false)`・`setMouseClickGrabsKeyboardFocus(false)`。
- 事前処理のつまみに `setModTarget` を付けない（マスター R-1）。
- ビルドとテスト：`powershell.exe -NoProfile -File .superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`。合格の印は `100% tests passed` と `build.log` の `warning C` が 0 件。
- 画面の PNG：`$env:MADIZER_SNAPSHOT_DIR="<スクラッチパッド>\snap"; build/Debug/madizer_tests.exe "[snapshot]"`。計測：Release を作って `build/Release/madizer_tests.exe "[bench]"`。

## Review Focus
1. 帯をドラッグしている間に帯が作り直された（A/B、スライスの切り替え、電源）：ドラッグは取りやめ、写しは消え、離しても何も動かさない。→ 作業 3 のテスト
2. カーソルが部品の外に出た：ホバーの印が消える（`mouseExit`）。→ 作業 1 のテスト
3. 一番拡大した状態でさらにホイール、端で Shift ＋ホイール：範囲の中に止まる。→ 作業 2 のテスト
4. REGION（分けない）のときやミドルクリックで ANALYSIS をクリック：スライスの選択は変わらない。→ 作業 2 のテスト
5. 帯をもう片方の段の上で離す：自分の段の端に入る（段をまたがない）。→ 作業 3 のテスト

## テストの助け（作業 1 で `tests/GuiTests.cpp` の無名名前空間に足す。以後の作業で使う）
```cpp
// c の座標 p にマウスがある MouseEvent（mouseMove・mouseDown・mouseWheelMove を直接呼ぶため）
juce::MouseEvent mouseAt(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = {}, juce::Point<int> downAt = { -1, -1 });
juce::MouseWheelDetails wheel(float deltaY, float deltaX = 0.0f);
```
`juce::Desktop::getInstance().getMainMouseSource()` を使って作る。`downAt` が負なら `p` と同じ。

---

### Task 1: 選んだ行の印とホバーの印

**Files:**
- Modify: `src/gui/Skin.h`・`Skin.cpp`（`drawListRow`、`hoverLift`）、`src/gui/MainPanels.*`（`LayerList`、`SequencePanel`）、`src/gui/PrePanels.*`（`ChainPanel`）、`src/gui/Widgets.*`（`Segmented`、`IconButton`）、`src/gui/MadizerLookAndFeel.cpp`（ボタン・ドロップダウンを `hoverLift` に）、`src/gui/ProcessStack.cpp`（帯の見出しの行のホバー）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Produces:
  - `void skin::drawListRow(juce::Graphics&, juce::Rectangle<int> row, bool selected, bool hovered = false);`
  - `juce::Colour skin::hoverLift(juce::Colour surface);`（`surface.brighter(0.1f)`。明るくする量はここだけ）
  - `int LayerList::getHoveredRow() const`、`int ChainPanel::getHoveredRow() const`、`int SequencePanel::getHoveredRow() const`、`int Segmented::getHovered() const`（どれもカーソルの下になければ -1）
  - `bool ProcessStack::isStripHeaderHovered(int strip) const`

- [ ] **Step 1：失敗するテストを書く**
```cpp
TEST_CASE("list rows and segments know which item is under the mouse, and forget it on exit")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& layers = *dynamic_cast<LayerList*>(findById(editor, "layers"));
    // 2 行目の真ん中
    const auto p = layers.getContentBounds().getTopLeft() + juce::Point<int>(80, layout::layerRow + layout::space + layout::layerRow / 2);
    layers.mouseMove(mouseAt(layers, p));
    REQUIRE(layers.getHoveredRow() == 1);
    layers.mouseExit(mouseAt(layers, { -5, -5 }));
    REQUIRE(layers.getHoveredRow() == -1);

    Segmented seg { { "GATE", "TRIGGER" } };
    seg.setBounds(0, 0, 160, 24);
    seg.mouseMove(mouseAt(seg, { 120, 12 }));
    REQUIRE(seg.getHovered() == 1);
    seg.mouseExit(mouseAt(seg, { -5, -5 }));
    REQUIRE(seg.getHovered() == -1);
}

TEST_CASE("chain rows and strip headers light up under the mouse")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& chain = chainPanel(editor, "source-chain");
    chain.mouseMove(mouseAt(chain, chain.rowBounds(1).getCentre()));
    REQUIRE(chain.getHoveredRow() == 1);
    chain.mouseExit(mouseAt(chain, { -5, -5 }));
    REQUIRE(chain.getHoveredRow() == -1);

    auto& stack = prePageOf(editor).getProcessStack();
    auto& strip = *stack.stripComponent(2);   // Pitch Flatten（中身あり）
    strip.mouseMove(mouseAt(strip, { strip.getWidth() / 2, layout::pad + layout::row / 2 }));
    REQUIRE(stack.isStripHeaderHovered(2));
    strip.mouseMove(mouseAt(strip, { strip.getWidth() / 2, strip.getHeight() - layout::pad - 2 }));   // 中身の上：見出しではない
    REQUIRE_FALSE(stack.isStripHeaderHovered(2));
}
```
（`LayerList::getContentBounds` が見えないときは、`rowBounds` を公開して使ってよい。）

- [ ] **Step 2：ビルドが失敗するのを確かめる**（`getHoveredRow` などがない）
- [ ] **Step 3：作る**
  - `drawListRow`：選んだ行は左の帯をやめ、行の形の縁全体を `skin::strokeGlow(g, shape, palette::line.withAlpha(0.85f), 1.0f, 4.0f)` で描く。面は今の選んだ面と左から薄れる光のまま。`hovered && !selected` は面を `hoverLift(palette::raised)` にし、縁を `palette::edge().brighter(0.3f)`。
  - 各部品は `mouseMove` でカーソルの下の番号を求め、変わったときだけ `repaint()`。`mouseExit` で -1 にして `repaint()`。
  - `Segmented`：選んでいない項目のホバーは面を `hoverLift(palette::raised)`、文字を `palette::text`。
  - `IconButton::paintButton`：`highlighted` のときアイコンの色を明るく（`palette::line`）。
  - LookAndFeel：ボタンとドロップダウンのホバーの面を `skin::hoverLift(palette::raised)` に。ドロップダウンがホバーで描き直されるよう、作る所（`setupCombo` など）で `setRepaintsOnMouseActivity(true)`。
  - PROCESS の帯：見出しの行の上にいる間だけ `drawListRow(..., hovered = true)`。
- [ ] **Step 4：テストが通るのを確かめる**（`100% tests passed`、`warning C` 0 件）
- [ ] **Step 5：コミット** `feat(gui): 選んだ行は縁を光らせ、クリックできるものにホバーの印`

---

### Task 2: ホイールで拡大縮小、波形のスライスのホバー、ANALYSIS でスライスを選ぶ

**Files:**
- Modify: `src/gui/MainPanels.*`（`WaveformView`）、`src/gui/PrePanels.*`（`AnalysisView`）、`src/gui/Chrome.*`（`PrePage::selectSlice`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Consumes: 作業 1 の `skin::hoverLift`、テストの助け `mouseAt`・`wheel`。
- Produces:
  - `int WaveformView::getHoveredSlice() const`、`int AnalysisView::getHoveredSlice() const`（-1 はなし。REGION のときは常に -1）
  - `std::function<void(int)> AnalysisView::onSliceClicked;`
  - `void PrePage::selectSlice(int index);`（`stepSlice` はこれを使う形に。選択が変わったら `syncSlice()` と `sliceChanged()`）

- [ ] **Step 1：失敗するテストを書く**
```cpp
TEST_CASE("the mouse wheel zooms the waveform without Ctrl, and Shift + wheel scrolls it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& waveform = *dynamic_cast<WaveformView*>(findById(editor, "waveform"));
    const auto centre = waveform.getContentBounds().getCentre().withY(waveform.getContentBounds().getY() + 60);
    waveform.mouseWheelMove(mouseAt(waveform, centre), wheel(0.5f));
    REQUIRE(waveform.getViewLength() < 1.0f);
    const float length = waveform.getViewLength(), start = waveform.getViewStart();
    waveform.mouseWheelMove(mouseAt(waveform, centre, juce::ModifierKeys::shiftModifier), wheel(-0.2f));
    REQUIRE(waveform.getViewLength() == length);
    REQUIRE(waveform.getViewStart() != start);
    for (int i = 0; i < 40; ++i)   // 拡大しきってもさらに回す
        waveform.mouseWheelMove(mouseAt(waveform, centre), wheel(0.5f));
    REQUIRE(waveform.getViewLength() == WaveformView::minViewLength);
}

TEST_CASE("the analysis view zooms with the wheel, lights the slice under the mouse and selects it on click")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& analysis = *dynamic_cast<AnalysisView*>(findById(editor, "pre-analysis"));
    auto& model = mainPageOf(editor).getModel();
    const auto plot = analysis.getContentBounds();
    // スライス 5（番号 4）の真ん中の x
    const auto& r = model.region(4);
    const int x = plot.getX() + layout::space + juce::roundToInt((r.start + r.end) * 0.5f * (float) (plot.getWidth() - 2 * layout::space));
    const juce::Point<int> p { x, plot.getCentreY() };

    analysis.mouseMove(mouseAt(analysis, p));
    REQUIRE(analysis.getHoveredSlice() == 4);
    analysis.mouseExit(mouseAt(analysis, { -5, -5 }));
    REQUIRE(analysis.getHoveredSlice() == -1);

    analysis.mouseDown(mouseAt(analysis, p, juce::ModifierKeys::middleButtonModifier));   // ミドルクリックは選ばない
    analysis.mouseUp(mouseAt(analysis, p));
    REQUIRE(model.getSelected() == 2);
    analysis.mouseDown(mouseAt(analysis, p, juce::ModifierKeys::leftButtonModifier));
    REQUIRE(model.getSelected() == 4);
    REQUIRE(chainSize(editor, "slice-chain") == 0);   // スライス 5 のチェーン（空）に変わった

    analysis.mouseWheelMove(mouseAt(analysis, p), wheel(0.5f));
    REQUIRE(analysis.getViewLength() < 1.0f);
}
```
（REGION のときに選ばない・ホバーしないこと：`model.reslice(SampleModel::none)` に当たる分け方がなければ、`isWhole()` のときの分岐を読んで確かめ、台帳に書く。）

- [ ] **Step 2：ビルドが失敗するのを確かめる**
- [ ] **Step 3：作る**
  - ホイール（両方）：`deltaX != 0` か Shift なら、`viewStart -= (deltaX != 0 ? deltaX : deltaY) * viewLength` で左右に（`setView` が端で止める）。それ以外は今の拡大縮小の式を Ctrl なしで。波形の欄（`waveBounds` / `plotBounds`）の外は今どおり親に渡す。
  - ホバー（両方）：`mouseMove` で波形の欄の中のスライスの番号（`model.regionAt(t)`）、変わったときだけ `repaint()`。選んでいないスライスなら、その範囲を `palette::accent.withAlpha(0.06f)` で塗る。SAMPLE は番号の札の面を `skin::hoverLift(palette::raised)`。
  - `AnalysisView::mouseDown`：左クリックで、REGION でなければ `onSliceClicked(model.regionAt(t))`。`PrePage` は `analysis.onSliceClicked = [this](int i) { selectSlice(i); }`。
  - 10 §3.5.1 の SAMPLE の「波形の拡大縮小とスクロール」の行を、ホイール・Shift ＋ホイールに直す。
- [ ] **Step 4：テストが通るのを確かめる**
- [ ] **Step 5：コミット** `feat(gui): ホイールで拡大縮小、波形のスライスのホバー、ANALYSIS でスライスを選ぶ`

---

### Task 3: ドラッグの半透明の写しと PROCESS の並べ替え

**Files:**
- Modify: `src/gui/Widgets.*`（`DragGhost`）、`src/gui/PrePanels.*`（`ChainPanel` の写し）、`src/gui/ProcessStack.*`（取っ手・ドラッグ・写し）、`src/gui/Chrome.cpp`（`process.onMove`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Consumes: 作業 1 の `drawListRow`。`ChainPanel::moveStep(int from, int insertIndex)`（既存）。
- Produces:
  - `class DragGhost : public juce::Component`（`Widgets.h`）：`void start(juce::Component& parent, juce::Image image, juce::Rectangle<int> from, int grabY)`、`void follow(int mouseY)`、`void stop()`。`paint` は画像を不透明度 0.6 で描く。マウスを取らず、キーボード入力も取らない。
  - `const DragGhost& ChainPanel::getGhost() const`、`const DragGhost& ProcessStack::getGhost() const`
  - `ProcessStack`：`void beginStripDrag(int strip, int contentY)`、`void dragStripTo(int contentY)`、`void endStripDrag()`（すぐに `onMove` を呼ぶ。帯の `mouseUp` からは自分を消さないよう `callAsync` で後に回して呼ぶ）、`int getDropIndex() const`（段の中の差し込む位置。ドラッグしていなければ -1）、`std::function<void(PreStage, int from, int insertIndex)> onMove;`
  - 帯の取っ手の範囲：見出しの行の左 `layout::layerRow`。

- [ ] **Step 1：失敗するテストを書く**
```cpp
TEST_CASE("dragging a chain row shows a see-through copy that follows the mouse")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& chain = chainPanel(editor, "source-chain");
    const auto grip = chain.rowBounds(0).withWidth(layout::layerRow).getCentre();
    chain.mouseDown(mouseAt(chain, grip, juce::ModifierKeys::leftButtonModifier));
    const auto to = grip.translated(0, layout::layerRow + layout::space + 20);
    chain.mouseDrag(mouseAt(chain, to, juce::ModifierKeys::leftButtonModifier, grip));
    REQUIRE(chain.getGhost().isVisible());
    REQUIRE(chain.getGhost().getY() == chain.rowBounds(0).getY() + (to.y - grip.y));
    chain.mouseUp(mouseAt(chain, to, {}, grip));
    REQUIRE_FALSE(chain.getGhost().isVisible());
    REQUIRE(chain.getChain()->step(0).op == PreOp::dcRemove);   // Normalize が下へ
}

TEST_CASE("dragging a strip by its grip reorders its own chain only")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    // 帯 0（Normalize）を帯 1（DC Remove）の下へ
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    REQUIRE(stack.getGhost().isVisible());
    stack.dragStripTo(stack.stripBounds(1).getBottom() - 2);
    REQUIRE(stack.getDropIndex() == 2);
    stack.endStripDrag();
    REQUIRE_FALSE(stack.getGhost().isVisible());
    REQUIRE(chainPanel(editor, "source-chain").getChain()->step(0).op == PreOp::dcRemove);
    REQUIRE(stack.stripStage(1) == PreStage::source);

    // スライスの段の上で離しても、SOURCE の端に入る
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    stack.dragStripTo(stack.stripBounds(2).getBottom() - 2);
    REQUIRE(stack.getDropIndex() == 2);
    stack.endStripDrag();
    REQUIRE(chainPanel(editor, "slice-chain").getChain()->size() == 1);
}

TEST_CASE("a strip drag is dropped when the strips are rebuilt mid-drag")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    bool moved = false;
    stack.onMove = [&](PreStage, int, int) { moved = true; };
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    stack.dragStripTo(stack.stripBounds(1).getBottom() - 2);
    stack.rebuild();
    REQUIRE_FALSE(stack.getGhost().isVisible());
    REQUIRE(stack.getDropIndex() == -1);
    stack.endStripDrag();
    REQUIRE_FALSE(moved);
}
```
- [ ] **Step 2：ビルドが失敗するのを確かめる**
- [ ] **Step 3：作る**
  - `ChainPanel`：取っ手でドラッグを始めたら、その行を画像に描いて（`juce::Image` に `drawListRow` と行の文字を描く。行の描き方を `paintRow(g, index, area)` に分けて、`paint` と共用）`ghost.start(*this, image, rowBounds(i), e.y)`。ドラッグ中は `ghost.follow(e.y)`、元の行は不透明度 0.3 で描く。`mouseUp` で `ghost.stop()`。
  - `ProcessStack`：帯の見出しの行の左に ≡（CHAIN と同じ描き方）。取っ手の `mouseDown`／`mouseDrag`／`mouseUp` を、帯の座標を中身の座標に直して `beginStripDrag`／`dragStripTo`／（`callAsync` で）`endStripDrag` に渡す。写しは `content` の子にし、画像は `strip->createComponentSnapshot(strip->getLocalBounds())`。元の帯は `setAlpha(0.3f)`。差し込む位置の横線は `Content::paint` で描く。差し込む位置は、ドラッグしている帯と同じ段の帯の真ん中の高さで決め、段の外は段の端に寄せる。`rebuild` はドラッグを取りやめる（写しを消し、位置を -1 に）。カーソルが欄の上下の端に近いときは `viewport.autoScroll`。
  - `PrePage`：`process.onMove = [this](PreStage s, int from, int to) { (s == PreStage::source ? sourcePanel : slicePanel).moveStep(from, to); };`
- [ ] **Step 4：テストが通るのを確かめる**
- [ ] **Step 5：コミット** `feat(gui): 並べ替えのドラッグに半透明の写し、PROCESS の帯も並べ替え`

---

### Task 4: PRE の配置

**Files:**
- Modify: `src/gui/Layout.h`（`preProcessColumn = 384`）、`src/gui/Chrome.cpp`（`PrePage::resized`）、`src/gui/ProcessStack.cpp`（Pitch Flatten の説明をつまみの下に、`stripHeight`）
- Test: `tests/GuiTests.cpp`（`"PRE page panels use MAIN's columns and multiples of 8"` を新しい配置に、`"process strips are as tall as their contents"` の Pitch Flatten を 168 に）
- Docs: `docs/design/10-gui.md` §3.5.1（PRE の説明と表）、`docs/handoff/2026-12-08-pre-page.md`

- [ ] **Step 1：テストを直す（失敗させる）**
```cpp
// "PRE page panels ..." の最後の 3 行を置き換える
const auto process = boundsInEditor(editor, *findById(editor, "pre-process"));
const auto source = boundsInEditor(editor, *findById(editor, "source-chain"));
const auto slice = boundsInEditor(editor, *findById(editor, "slice-chain"));
const auto analysis = boundsInEditor(editor, *findById(editor, "pre-analysis"));
REQUIRE(process.getWidth() == madizer::gui::layout::preProcessColumn);
REQUIRE(process.getHeight() == source.getHeight() + madizer::gui::layout::gap + analysis.getHeight());   // 左の列の上から下まで
REQUIRE(source.getWidth() == slice.getWidth());
REQUIRE(source.getRight() + madizer::gui::layout::gap == slice.getX());
REQUIRE(analysis.getX() == source.getX());
REQUIRE(analysis.getRight() == slice.getRight());
REQUIRE(analysis.getHeight() == madizer::gui::layout::lowerRow);
```
`stripHeight` の Pitch Flatten：`== 168`（余白 8 ＋見出し 24 ＋ 8 ＋つまみ 64 ＋ 8 ＋説明 3 行 48 ＋ 8）。テストの題を `"PRE page panels follow the 2026-12-09 layout and multiples of 8"` に。
- [ ] **Step 2：失敗するのを確かめる**
- [ ] **Step 3：作る**（`resized`：左に `preProcessColumn` の PROCESS、右の残りの下に `lowerRow` の ANALYSIS、上を半分ずつ SOURCE と SLICE。2 で割れないときは SLICE を広く。説明文は `bodyBounds` のつまみの段の下 `3 * layout::label`）
- [ ] **Step 4：テストが通るのを確かめる**
- [ ] **Step 5：画面と速さを確かめる**：`page-1-flatten.png`・`page-1-eq.png` が新しい配置で、帯・行・文字がはみ出していない。`page-0.png` の LAYERS の選んだ行が縁全体で光っている。Release の `[bench]` で `whole window paint (software, PRE)` < `whole window paint (software)`。
- [ ] **Step 6：文書を直す**：10 §3.5.1 の PRE の説明（配置の図、列の幅）と表（並べ替え・ホバー・ANALYSIS のクリック・写し）、§3.12 にホバーの描き直しの範囲を 1 行。引き継ぎメモを更新。
- [ ] **Step 7：コミット** `feat(gui): PRE の配置を、PROCESS を左の列、CHAIN を右上に並べる形に`
