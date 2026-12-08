# ほかのスライスへの適用と、SAMPLE の範囲の伸び縮み Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** SLICE の処理を 1 手でほかのスライスへ広げる操作と、SAMPLE で選んだ範囲に伸び縮みの区間を付ける操作を入れる。

**Architecture:** 1 は PrePage に `applyToOtherSlices` を足し、右クリックのメニュー（`stepMenu`）に 2 項目を足す。2 は SampleModel の Region に区間（`StretchSegment`）の一覧を持たせ、WaveformView に範囲の選択・右クリックのメニュー・区間の描画と取っ手のドラッグを足す。

**Tech Stack:** C++20、JUCE 8、Catch2。ビルドとテストは `.superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`。

**Spec:** `docs/superpowers/specs/2026-12-09-slice-apply-stretch-design.md`

## Global Constraints
- メニューの文字：`Apply Linked to Other Slices`、`Apply to Other Slices`、`Stretch x2`、`Stretch x1.5`、`Shrink x0.75`、`Shrink x0.5`、`Add Stretch Markers`、`Remove Stretch`、`Clear Selection`、`Reset to x1`。
- 倍率は 0.25〜4。範囲の選択は横に `layout::dragStart`（4 px）以上動いてから。
- メニューは `menuAtMouse`（Widgets.h）で出す。
- コメントは日本語、テスト名は英語。各作業の終わりに全テストを通し、警告 0 件。

## Review Focus
1. Apply Linked を 2 回押す → 2 回目は何も足さない（同じ組の処理があるスライスには足さない）。作業 1 にテスト。
2. 分けていない（REGION）とき → Apply の 2 項目は灰色で、呼んでも何も変わらない。作業 1 にテスト。
3. 区間を重ねて作る → 古い区間は消え、新しい区間だけが残る。作業 2 にテスト。
4. 分け直す・A/B → 区間は分け直しで消え、A/B で出し入れされる。作業 2 にテスト。
5. 範囲の選択がスライスの外へはみ出すドラッグ → 選んでいるスライスの中に収まる。作業 3 にテスト。

---

### Task 1: ほかのスライスへの適用
**Files:** `src/gui/Chrome.h`・`Chrome.cpp`、`tests/GuiTests.cpp`
**Interfaces:**
- `void PrePage::applyToOtherSlices(int index, bool linked)`：今のスライスのチェーンの index の処理を、ほかのスライス 0〜`model.size()-1`（今のスライスを除く）の末尾へ。linked なら元に組がなければ `newLink` を付け、写しも同じ組。同じ組の処理を持つスライスは飛ばす。最後に `linksChanged()`。
- `bool PrePage::canApplyToOtherSlices(int index)`：SLICE の処理が index にあり、`model.size() > 1`。
- `StepMenuItem` に `applyLinkedToOtherSlices`、`applyToOtherSlices` を末尾に足す（既存の番号を変えない）。`stepMenu` では SLICE のときだけ、先頭に 2 項目と区切り。
- [ ] テスト：「apply linked to other slices adds one linked copy to every other slice」（元のスライスの数は変わらない、ほかの全スライスの末尾が同じ組、2 回目で数が増えない）、「apply to other slices adds independent copies」、「apply is greyed out and does nothing without slices」（`reslice(SampleModel::none)` のあと）、「the source menu has no apply items」。
- [ ] 失敗を確かめ、作り、通し、コミット。

### Task 2: 区間（ストレッチ）のモデル
**Files:** `src/gui/SampleModel.h`、`tests/SampleModelTests.cpp`
**Interfaces:**
- `struct StretchSegment { float from = 0, to = 0, factor = 1; };`、`Region::stretches`（from の順）
- `static constexpr float minStretch = 0.25f, maxStretch = 4.0f;`
- `void addStretch(int i, float a, float b, float factor)`：リージョンに収め、重なる区間を消して入れる。幅 0 なら何もしない。
- `void setStretchFactor(int i, int segment, float factor)`（押さえる）、`void removeStretches(int i, float a, float b)`（重なる区間を消す）、`int stretchAt(int i, float t) const`（なければ -1）、`float stretchedLength(int i) const`（伸び縮みのあとの長さ ÷ 元の長さ）。
- toVar・fromVar：リージョンの配列の 15 番目に `[from, to, factor, ...]` の平らな配列（なければ空）。
- [ ] テスト：「a stretch replaces the stretches it overlaps」、「stretch factors stay between x0.25 and x4」、「the stretched length adds each segment's extra time」、「stretches survive A/B and are cleared by re-slicing」。
- [ ] 失敗を確かめ、作り、通し、コミット。

### Task 3: SAMPLE の範囲の選択・メニュー・区間の描画と取っ手
**Files:** `src/gui/MainPanels.h`・`MainPanels.cpp`、`tests/GuiTests.cpp`
**Interfaces（WaveformView の public）：**
- `bool hasSelection() const`、`float getSelectionStart() const`、`float getSelectionEnd() const`、`void setSelection(float a, float b)`（選んでいるスライスに収める）、`void clearSelection()`
- `enum class StretchMenuItem { stretch2 = 1, stretch15, shrink075, shrink05, addMarkers, remove, clearSelection, resetSegment, removeSegment };`（MainPanels.h）
- `juce::PopupMenu stretchMenu(float t)`：範囲があり t が範囲の中なら範囲のメニュー、そうでなく t が区間の上なら区間のメニュー、どちらでもなければ空。`void runStretchMenu(float t, int result)`
- `Drag` に `select`、`stretchHandle` を足す。取っ手は区間の右端の下（波形の欄の下端から `layout::row / 2` の高さ、幅 8）。ドラッグで倍率 = 押したときの倍率 + 横の動き ÷ 区間の画面上の幅（Shift で 1/5）。
- 見出しの右の情報に `length xN.NN`（区間があるときだけ）。
- [ ] テスト：「dragging across the waveform selects a range inside the selected slice」（はみ出すドラッグでもスライスの中）、「a click without moving clears the selection」、「the stretch menu stretches the selection and greys nothing needed」（`runStretchMenu(t, stretch2)` で区間ができ倍率 2、範囲は消える）、「dragging a stretch handle changes the factor」、「right-clicking a stretch resets or removes it」。
- [ ] 失敗を確かめ、作り、通し、PNG（`page-0-stretch.png` を道具に足す）で見て、コミット。

### Task 4: 設計書と引き継ぎメモ
- マスター §7 に D-075・D-076、10 §3.5.1（PRE の表と MAIN の SAMPLE）、04 に区間の一言、引き継ぎメモ。
