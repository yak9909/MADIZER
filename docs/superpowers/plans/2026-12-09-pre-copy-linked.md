# PRE のコピー・貼り付けと Linked、ほか 2026-12-09 未明の要望 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** PRE の処理のコピー・貼り付け・複製・全スライスへの貼り付けと Linked（値が同期した処理）、並べ替えの見出しドラッグ、MAIN のつまみの中央寄せ、モジュレーションの量の操作、光の調整を入れる。

**Architecture:** `PreStep` に uid と組の番号（link）を足し、組の操作は新しい `src/gui/PreLinks.h`（音を扱わない純粋な関数）に置く。PrePage がクリップボードと操作（コピー・貼り付け・メニュー・キー）を持ち、ChainPanel・ProcessStack はメニューとドラッグの入口だけを PrePage へ渡す。

**Tech Stack:** C++20、JUCE 8、Catch2。ビルドとテストは `.superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`。

**Spec:** `docs/superpowers/specs/2026-12-09-pre-copy-linked-design.md`

## Global Constraints

- 画面の文字は英語（D-059）。メニューの文字は設計書 §4.2 の表のとおり：`Copy`、`Paste`、`Paste Linked`、`Duplicate`、`Duplicate Linked`、`Paste to All Slices`、`Paste Linked to All Slices`、`Make Unique`（既存の `Remove`・`Move up`・`Move down` は残す）。
- キー：Ctrl+C・Ctrl+V・Ctrl+Shift+V・Ctrl+D・Esc だけを受け取り、ほかは `keyPressed` で false を返す（D-072）。ふだんはどの部品も `getWantsKeyboardFocus()` が false（既存のテスト「no component takes keyboard focus outside text entry (D-016)」を壊さない）。
- Linked で同期するのは params だけ。オン・オフと位置は別。組の残りが 1 つなら link を 0 に戻す。
- 余白・大きさは 8 の倍数（D-063）。新しい数字は `Layout.h` に名前を付けて置く。
- コメントは日本語。テスト名は英語（既存と同じ）。
- 各作業の終わりにテスト全部を通し（`build.ps1` の既定）、警告 0 件を保ってコミットする。

## Review Focus

1. 組の処理を含むスライスを分け直す（`slices.clear()`）と、SOURCE に残った組の相手が 1 つになる → SOURCE の処理の印が消える（link が 0）。作業 2 にテストを置く。
2. A/B を切り替えたあとに Paste Linked すると、クリップボードの元の uid が今のチェーンにない → 貼った処理だけで組を作る（1 つなら組にしない）。作業 2 にテストを置く。
3. SOURCE の DC Remove をコピーして SLICE へ貼る・全スライスへ貼る → 何も起きず、メニューの項目は灰色。作業 2・3 にテストを置く。
4. 組の処理が SOURCE と今のスライスの両方に見えているとき、片方の帯のつまみを回すと、もう片方の帯のつまみも同じ値を出す（帯を作り直さずに値だけ読み直す。回している最中のつまみを消さない）。作業 2 にテストを置く。
5. PRE で処理を選んだあと、MAIN のページへ切り替える・欄の外を押す → キーを返す（`isTakingKeys()` が false、`getWantsKeyboardFocus()` も false）。作業 4 にテストを置く。

---

### Task 1: 処理の uid・組の番号と、組の操作（PreLinks.h）

**Files:**
- Modify: `src/gui/PreChain.h`（`PreStep`、`PreChain::insert`、`toVar`・`fromVar`）
- Create: `src/gui/PreLinks.h`
- Create: `tests/PreLinksTests.cpp`（`CMakeLists.txt` の 75 行目付近のテストの一覧に足す）
- Test: `tests/PreChainTests.cpp`

**Interfaces:**
- Produces:
  - `struct PreStep { PreOp op; bool enabled; juce::var params; int uid = 0; int link = 0; }`
  - `void PreChain::insert(int index, PreStep step)`（index は 0〜size に押さえる。置けるかの確かめはしない。呼ぶ側が `isAllowed` で確かめる）
  - `bool isAllowed(PreOp op, PreStage stage)`（`PreChain.h`、`allowedOps` を使う）
  - `PreLinks.h`（namespace `madizer::gui::prelinks`、引数の `chains` は `const std::vector<PreChain*>&`）：
    - `void assignUids(chains)`：uid が 0 の処理に、全チェーンの最大の uid ＋ 1 から順に振る
    - `int newUid(chains)`、`int newLink(chains)`：最大＋1（1 から）
    - `PreStep* findUid(chains, int uid)`（0 なら nullptr）
    - `int linkCount(chains, int link)`（link が 0 なら 0）
    - `void syncFrom(chains, const PreStep& edited)`：edited.link が 0 でなければ、同じ link の、uid の違う全処理の params を edited.params にする
    - `void dropLonely(chains)`：数が 1 の link を 0 にする
  - `struct PreClipboard { bool has = false; PreStep step; int sourceUid = 0; int orphanLink = 0; }`
  - `int prelinks::linkForPaste(chains, PreClipboard& clip)`：元（sourceUid）が見つかれば、元の link（0 なら `newLink` を作って元に付ける）を返す。見つからなければ `clip.orphanLink`（0 なら `newLink` を作ってそこに覚える）を返す

- [ ] **Step 1: 失敗するテストを書く**

`PreChainTests.cpp` の "a chain survives a round trip through var" に uid・link を足す（`c.step(0).uid = 7; c.step(0).link = 3;` → 戻したあと同じ値）。`insert(1, …)` が間に入ること、`insert(99, …)` が末尾に入ることのテストを足す。

`PreLinksTests.cpp`：
```cpp
TEST_CASE("uids are unique across chains and new ones come after the largest")
// a: 2 つ、b: 1 つ（b の 1 つは uid 5 を先に持つ）→ assignUids 後、全部の uid が違い、0 がなく、newUid == 最大+1
TEST_CASE("editing a linked step copies its params to the other members only")
// a[0] と b[0] が link 1、a[1] が link 0。a[0].params を変えて syncFrom → b[0].params が同じ、a[1].params は変わらない
TEST_CASE("a link with one member left is dropped")
// link 2 が 1 つだけ → dropLonely 後 link == 0。link 1 が 2 つ → 残る
TEST_CASE("pasting linked joins the source, or a shared orphan link when the source is gone")
// 元（uid 4、link 0）がある：linkForPaste が新しい link を返し、元の link もそれになる。
// 元がない：1 回目と 2 回目の linkForPaste が同じ値を返し、clip.orphanLink に入っている
```

- [ ] **Step 2: テストを走らせて失敗を確かめる**

Run: `powershell.exe -NoProfile -Command "& .superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1"`
Expected: コンパイルが失敗する（`uid`・`insert`・`PreLinks.h` がない）

- [ ] **Step 3: `PreChain.h` と `PreLinks.h` を作る**

`fromVar` は "uid"・"link" がなければ 0 にする（前の保存データを読める）。

- [ ] **Step 4: テストを走らせて通るのを確かめる**

Run: 同上。Expected: 全テスト通過、警告 0。

- [ ] **Step 5: コミット**（`feat(pre): 処理の uid と組の番号、組の操作`）

---

### Task 2: PrePage の操作（コピー・貼り付け・複製・全スライス・Make Unique・同期）と印

**Files:**
- Modify: `src/gui/Chrome.h`・`src/gui/Chrome.cpp`（PrePage）
- Modify: `src/gui/ProcessStack.h`・`src/gui/ProcessStack.cpp`（`onEdited` の引数、`refreshValues`、見出しの印）
- Modify: `src/gui/PrePanels.h`・`src/gui/PrePanels.cpp`（行の印）
- Modify: `src/gui/Widgets.h`・`Widgets.cpp`（`IconButton` と同じ描き方の鎖のアイコンを描く関数 `void drawLinkIcon(juce::Graphics&, juce::Rectangle<float>, juce::Colour)`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Consumes: 作業 1 のすべて
- Produces（PrePage の public）：
  - `std::vector<PreChain*> allChains()`：SOURCE と `slices` のすべて（今あるものだけ）
  - `void copyStep(PreStage stage, int index)`
  - `bool canPaste(PreStage stage) const`：クリップボードがあり、その段に置ける
  - `bool canPasteToAllSlices() const`：クリップボードがあり、SLICE に置ける
  - `void pasteStep(PreStage stage, int afterIndex, bool linked)`：afterIndex の下（-1 なら末尾）に入れ、その段の一覧で選ぶ
  - `void duplicateStep(PreStage stage, int index, bool linked)`：クリップボードは変えない
  - `void pasteToAllSlices(bool linked)`：スライス 0〜`model.size()-1` のチェーン（なければ作る）の末尾へ。link は 1 回の操作で 1 つ
  - `void makeUnique(PreStage stage, int index)`
  - `const PreClipboard& getClipboard() const`
  - 操作のあとは必ず `prelinks::assignUids`・`dropLonely`・`updateProcess()` と、両方の ChainPanel の `setChain`（同じチェーン、行の描き直し）
- `ProcessStack::onEdited` は `std::function<void(PreStage, int)>` に変える。PrePage はそれで `prelinks::syncFrom` を呼び、`process.refreshValues()` と `updateAnalysis()`
- `void ProcessStack::refreshValues()`：帯を作り直さず、各帯が params を読み直してつまみ・棒を直す（`loading` を立てて onChange を止める）
- 印：ChainPanel・ProcessStack に `std::function<int(const PreStep&)> linkCountOf`。2 以上なら名前の右に鎖のアイコン（12 × 12）と数（文字は `palette::textDim()`）

- [ ] **Step 1: 失敗するテストを書く**

`GuiTests.cpp` に（見本の初期状態：SOURCE に Normalize・DC Remove、スライス 3（index 2）に Pitch Flatten、選んでいるスライスは index 2 のはず。違えば `prePageOf(editor).selectSlice(2)` で合わせる）：
```cpp
TEST_CASE("copy and paste puts an independent copy below the selection")
// copyStep(source, 0); pasteStep(source, 0, false) → source の並び Normalize, Normalize, DC Remove。
// 2 つの uid が違い、link はどちらも 0。source-chain の選択は 1
TEST_CASE("duplicate linked shares params with the original and shows the link count")
// duplicateStep(slice, 0, true) → slice の 2 つの link が同じで 0 でない。帯 0 の params を変えて onEdited(slice, 0)
// → 2 つ目の params も同じ。linkCountOf(step) == 2
TEST_CASE("a linked step visible twice refreshes the other strip without rebuilding")
// slice の Pitch Flatten をコピーして pasteToAllSlices(true)。今のスライスの帯 Pitch Flatten の CENTER を
// 0.3 にして（Strip のつまみ getSlider().setValue(30)）→ 同じスライスのもう 1 つの帯の CENTER も 30。stripComponent のポインタは変わらない
TEST_CASE("paste to all slices appends to every slice, linked as one group")
// copyStep(slice, 0); pasteToAllSlices(true) → model.size() 個のスライス全部の末尾が Pitch Flatten、全部同じ link、元とも同じ
TEST_CASE("a source-only process cannot be pasted into slices")
// copyStep(source, 1)（DC Remove）→ canPaste(slice) false、canPasteToAllSlices() false、pasteStep(slice, …) で何も増えない
TEST_CASE("make unique keeps the values and drops the link mark when one is left")
// duplicateStep(slice, 0, true); makeUnique(slice, 1) → 両方 link 0、params は同じ値のまま
TEST_CASE("re-slicing drops links whose partners were in the cleared slices")
// source に Normalize を Paste Linked で…ではなく：source の Normalize をコピー → pasteToAllSlices は SLICE に置けるので
// pasteToAllSlices(true) → source の Normalize の link != 0。分け直し（既存のテスト "re-slicing clears the slice chains" と同じ操作）
// → source の Normalize の link == 0
TEST_CASE("paste linked after A/B links only the pasted step when the source is gone")
// slice の Pitch Flatten をコピー → A/B を B に切り替え（既存テストと同じ操作で、B は元の処理を持たない状態にする。
// B に元の uid があれば、先に slice の処理を消す）→ pasteStep(slice, -1, true) → 貼った処理の link == 0（1 つだけ）
```

- [ ] **Step 2: テストを走らせて失敗を確かめる**（コンパイルエラー）

- [ ] **Step 3: 実装する**

`Strip` に `void reload()` を足し、`flatten`・`gains` を `step.params` から読み直してつまみ・棒を直す。`edited()` は `onEdited(stage, index)` を呼ぶ。`HarmonicEqEditor` の `onEdited` からも同じ。

- [ ] **Step 4: テストを走らせて通るのを確かめる**

- [ ] **Step 5: コミット**（`feat(pre): 処理のコピー・貼り付け・複製と Linked`）

---

### Task 3: 右クリックのメニュー（CHAIN の行と PROCESS の帯の見出し）

**Files:**
- Modify: `src/gui/Chrome.h`・`Chrome.cpp`、`src/gui/PrePanels.h`・`PrePanels.cpp`、`src/gui/ProcessStack.h`・`ProcessStack.cpp`
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Consumes: 作業 2 の PrePage の操作
- Produces：
  - `enum class StepMenuItem { copy = 1, paste, pasteLinked, duplicate, duplicateLinked, pasteToAllSlices, pasteLinkedToAllSlices, makeUnique, remove, moveUp, moveDown };`（`Chrome.h`）
  - `juce::PopupMenu PrePage::stepMenu(PreStage stage, int index)`：上の順に、区切り線は「Copy〜Duplicate Linked」「全スライスの 2 つ」「Make Unique」（Linked のときだけ）「Remove・Move up・Move down」の間
  - `void PrePage::runStepMenu(PreStage stage, int index, int result)`
  - `ChainPanel::onRowMenu`：`std::function<bool(int index)>`。設定されていれば右クリックで呼び、true なら既存の `showRowMenu` を出さない
  - `ProcessStack::onHeaderMenu`：`std::function<void(PreStage, int)>`。帯の見出しの行を右クリックしたら（選んでから）呼ぶ
  - メニューは `showMenuAsync(juce::PopupMenu::Options().withTargetComponent(…))` で出す（前のレビューの指摘「withTargetComponent がない」もここで直す）

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("the step menu greys out what cannot be done")
// クリップボードが空：stepMenu(source, 0) で Paste・Paste Linked・全スライスの 2 つが無効、Copy・Duplicate は有効、
// Make Unique は項目がない。copyStep(source, 1)（DC Remove）のあと stepMenu(slice, 0)：Paste 無効、stepMenu(source, 0)：Paste 有効
// （PopupMenu::MenuItemIterator で itemID と isEnabled を集める小さな関数をテストの無名名前空間に置く）
TEST_CASE("running the step menu performs the operation")
// runStepMenu(source, 0, (int) StepMenuItem::duplicate) → source の数が 3。moveDown → 並びが変わる。remove → 数が戻る
```

- [ ] **Step 2: 失敗を確かめる** → **Step 3: 実装する** → **Step 4: 通るのを確かめる**

- [ ] **Step 5: コミット**（`feat(pre): 処理の右クリックのメニューにコピー・貼り付け・Linked`）

---

### Task 4: キーの受け取り（D-072）

**Files:**
- Modify: `src/gui/Chrome.h`・`Chrome.cpp`（PrePage）、`src/gui/ProcessStack.h`・`.cpp`（`isOnHeader`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Consumes: 作業 2 の操作
- Produces（PrePage の public）：
  - `void takeKeys()`：`setWantsKeyboardFocus(true)`、見えていれば `grabKeyboardFocus()`、`juce::Desktop::getInstance().addGlobalMouseListener(&keyRelease)`、`takingKeys = true`
  - `void releaseKeys()`：上の逆。`giveAwayKeyboardFocus()`、`setWantsKeyboardFocus(false)`
  - `bool isTakingKeys() const`
  - `bool keyPressed(const juce::KeyPress&) override`：選んでいる処理（`sourcePanel`・`slicePanel` の選択）に対して Ctrl+C → copyStep、Ctrl+V → pasteStep(…, false)、Ctrl+Shift+V → pasteStep(…, true)、Ctrl+D → duplicateStep(…, false)、Esc → releaseKeys。どれも true を返す。ほかは false
  - `bool ProcessStack::isOnHeader(const juce::MouseEvent& e) const`：e の部品が帯（かその子の電源・取っ手）で、位置が見出しの行の中
  - `keyRelease`：`juce::MouseListener` の小さな内側のクラス。`mouseDown` で、押した部品が `sourcePanel`・`slicePanel`（かその子）でなく、`process.isOnHeader(e)` でもなければ `releaseKeys()`
  - 取る：一覧の `onSelect(index >= 0)` と帯の `onSelect`。返す：選択が -1 になったとき、`visibilityChanged` で隠れたとき、Esc、`keyRelease`、デストラクタ（全体のマウスの通知を外す）

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("selecting a process takes the PRE keys, and other keys are left for the host")
// source-chain の select(0); onSelect(0) → isTakingKeys()。keyPressed(KeyPress('d', ctrl, 0)) が true で source の数が 3。
// keyPressed(KeyPress(KeyPress::spaceKey)) が false。KeyPress('c', ctrl) のあと KeyPress('v', ctrl|shift) → 貼った処理の link != 0
TEST_CASE("the PRE keys are given back on Escape, on leaving the page and on a click elsewhere")
// takeKeys → Esc で false、getWantsKeyboardFocus() false。
// takeKeys → editor.showPage(0) で false。
// takeKeys → ANALYSIS の部品の mouseDown を keyRelease に渡す（テストからは PrePage の public `void releaseKeysIfOutside(const juce::MouseEvent&)` を呼ぶ。keyRelease はこれを呼ぶだけにする）→ false。
// CHAIN の行の位置の mouseDown では true のまま
```
既存の "no component takes keyboard focus outside text entry (D-016)" はそのまま通ること。

- [ ] **Step 2〜4: 失敗を確かめる・実装する・通るのを確かめる**

- [ ] **Step 5: コミット**（`feat(pre): 処理を選んでいる間だけ Ctrl+C/V/D を受け取る`）

---

### Task 5: 行・見出しのドラッグで並べ替え（要望 2）

**Files:**
- Modify: `src/gui/PrePanels.cpp`（`ChainPanel::mouseDown`・`mouseDrag`・`mouseUp`）、`src/gui/ProcessStack.cpp`（`Strip::mouseDown`・`mouseDrag`）、`src/gui/Layout.h`（`constexpr int dragStart = 4;`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- 行（電源を除く）・帯の見出しの行を押したら、選ぶのは今までどおり。縦に `layout::dragStart` 以上動いたら、≡ を押したときと同じ並べ替えを始める（写しの位置は押した点に合わせる）。≡ のときは今までどおりすぐに始める

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("dragging a chain row by its name reorders it after a small move")
// 行 0 の中央（≡ の右）で mouseDown → 3 px の mouseDrag では写しが出ない → 行の高さ＋余白＋20 px で写しが出る →
// mouseUp で source の 0 番が DC Remove
TEST_CASE("dragging a strip by its header title reorders it")
// 帯 0 の見出しの中央（≡ の右）で Strip に mouseDown・mouseDrag（帯の部品を stripComponent で取る）→ getDropIndex() == 2
```

- [ ] **Step 2〜4**

- [ ] **Step 5: コミット**（`feat(pre): 行と帯の見出しのドラッグでも並べ替え`）

---

### Task 6: MAIN のつまみの中央寄せと光（要望 3・1・1b）

**Files:**
- Modify: `src/gui/MainPanels.cpp`（`placeInColumns` に中央寄せの版、`SlicePanel::resized`・`EnvPanel::resized`、`WaveformView` の波形の光 646 行目付近）
- Modify: `src/gui/Skin.cpp`（`glowOnly`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- `void placeInColumnsCentred(juce::Rectangle<int> rowArea, std::initializer_list<Knob*> knobs)`（`MainPanels.cpp` の無名名前空間。列の幅は `placeInColumns` と同じ。まとまりの幅を欄の中央に）
- `glowOnly`：`r = radius * 2.7f`（今 1.8 の 1.5 倍）、各層の濃さを今の 0.6 倍（0.022→0.013、0.03→0.018、0.04→0.024、0.055→0.033）。PNG を見て必要なら調整し、決めた値をコメントに書く

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("ENV and SLICE knobs are centred in their panels")
// ENV の A の左端と R の右端の、欄の中身の左右からの距離の差が 1 px 以内。SLICE の START と PAN も同じ。
// つまみは modTarget で探す（findKnob）か、欄の子の Knob を左から並べて取る
```

- [ ] **Step 2〜4**（テスト）

- [ ] **Step 5: 波形の光をやめ、glowOnly を変える。PNG（`build/Debug/madizer_tests.exe "[snapshot]"`）で MAIN と PRE を見て、光が広く薄くなったこと、波形が光らないことを確かめる**

- [ ] **Step 6: Release の計測（`bench`）で `whole window paint (software, MAIN)`・`(PRE)` が前（MAIN 42.9 ms、PRE 32.1 ms）から大きく増えていないことを確かめ、値を 10 §3.12 に書く**

- [ ] **Step 7: コミット**（`fix(gui): ENV・SLICE のつまみを中央に、波形の光をやめ、光を広く薄く`）

---

### Task 7: モジュレーションの量の操作（要望 4、D-074）

**Files:**
- Modify: `src/gui/Widgets.h`・`Widgets.cpp`（`Knob`、`Knob::ModRing::hitTest`）
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- `Knob` の `slider` を、Alt を押しているときに自分の値を動かさない小さな派生クラス（`Widgets.cpp` の中）に替える。Alt を押しながらの本体の `mouseDown`・`mouseDrag` は Knob が受け、輪のドラッグと同じ式（`perPixel` 1/120、Shift で 1/600）で `ringSource()` の量を変える。値の行の出し方も同じ
- `ModRing::hitTest`：輪のソースがあるとき、`d >= geo.trackRadius - geo.thickness * 0.5f` なら部品の中のどこでも true（外の上限をなくす）
- 2 つの操作で同じ式を使うので、`ModRing::mouseDrag` の量の計算を `Knob` の private 関数 `void dragAmount(const juce::String& source, double startAmount, const juce::MouseEvent& e)` にまとめる

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("Alt-dragging a modulated knob changes the amount, not the value")
// 既存の "dropping a source on a knob connects them" と同じ用意で、つまみに ENV 2 をつなぐ。
// slider に Alt ＋ mouseDown、上へ 60 px の mouseDrag → 量が +0.5 増え、slider の値は変わらない
TEST_CASE("the modulation ring can be grabbed anywhere outside the dial")
// つないだつまみの ModRing（Knob の子）で、部品の角に近い点（輪の半径＋6 px の距離）の hitTest が true。
// つないでいなければ false
```

- [ ] **Step 2〜4**

- [ ] **Step 5: コミット**（`feat(gui): Alt ＋ドラッグでモジュレーションの量、輪のつかめる範囲を広く`）

---

### Task 8: 設計書と引き継ぎメモ

**Files:**
- Modify: `docs/design/00-master.md`（§7 に D-072〜D-074、R-6 に「例外：D-072」の 1 行）
- Modify: `docs/design/10-gui.md`（§2 に D-072〜074、§3.1 に例外、§3.5.1 の PRE の表に操作、§3.7 の光の対象から波形を外す、§3.10 の操作の表に Alt ＋ドラッグと輪の範囲、§3.12 の計測）
- Modify: `docs/handoff/2026-12-08-pre-page.md`（したことと、見てほしいこと）

- [ ] **Step 1: 書く**
  - D-072：PRE で処理を選んでいる間だけ Ctrl+C・Ctrl+V・Ctrl+Shift+V・Ctrl+D・Esc を受け取る。欄の外のクリック・ページの切り替え・Esc で DAW に返す。理由：2026-12-09 のユーザーの要望と選択
  - D-073：値が同期した処理を Linked、独立させる操作を Make Unique と呼ぶ。同期するのは設定だけ。理由：ユーザーの選択、FL Studio・Bitwig・Blender と同じ言葉
  - D-074：モジュレーションの量は、輪のドラッグに加え、Alt ＋つまみのドラッグで変える。輪のつかめる範囲はつまみのまわりのすき間全部。理由：2026-12-09 の指摘「量を動かす操作がしづらい」、Serum と同じ
- [ ] **Step 2: コミット**（`docs: D-072〜D-074 と PRE のコピー・Linked を設計書に`）
