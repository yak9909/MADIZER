# 引き継ぎメモ（2026-12-07 20:05 時点）

## 再開したら最初に読むもの
1. このメモ
2. `docs/design/00-master.md`（毎回読む）と `docs/design/10-gui.md`
3. 作業記録：`.superpowers/sdd/2026-12-07-phase1-minimal-sampler/progress.md`（git の管理外。Task 1 と GUI mock が complete）

## 今の状態
- ブランチ `phase1-gui-mock`（GitHub にプッシュ済み）。コミット：`4115f33`（作業 1：土台）、`09b6079`（GUI の見本）。
- 計画：`docs/superpowers/plans/2026-12-07-phase1-minimal-sampler.md`。作業 2〜7 は未着手。**GUI の見直しが終わるまで進めない**。
- ビルドとテスト：`.superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`（`-Config Release -Targets MADIZER_Standalone -NoTest` で exe だけ）。
- exe：`build/MADIZER_artefacts/Release/Standalone/MADIZER.exe`
- 画面の PNG 書き出し：`build/Debug/madizer_tests.exe "[snapshot]"`（環境変数 `MADIZER_SNAPSHOT_DIR` に書く）。見た目を変えたら、これで自分の目でも確かめる。

## ユーザーからの GUI の指摘（2026-12-07。すべて未対応）
1. **ENV の表示**：エンベロープの大きさに合わせて縮尺が変わるので、長さがわかりにくい。**Serum のようにしてほしい**。→ Serum のエンベロープ表示（時間の目盛り、縮尺の決まり方、ズーム）を調べてから作る。
2. **見た目が安っぽい**：左上のタブ、右上の MODE などの配置がおかしい。**余白が統一されていない**。
3. **ニューモーフィズム**の見た目にしたい。ドロップダウンとボタンを、もっとリッチな見た目にしたい。（黒基調・紫のアクセント D-059・D-060 は維持）
4. **参考画像にレイアウトを寄せすぎ**。今の分け方が本当に使いやすいかを検討すること。**さまざまな VST を調べる**こと（Serum、Vital、Kontakt、Slicex、Simpler、Phase Plant、Pigments、HALion、Falcon など）。
5. **使う頻度**と、**どこと一緒に操作できると嬉しいか**を考えて配置する。事情があれば、あきらめて別の場所に置く判断もする。

## 次の 1 手（提案）
1. （2026-12-07 済み。`docs/research/gui-layouts.md`）4・5 の調査：各 VST の画面の分け方を、「何をよく使うか」「何と何を一緒に操作するか」の観点で比べ、`docs/research/` に書く。
2. MADIZER の操作を頻度と組み合わせで整理し、配置の案を 2〜3 つ作って、ユーザーに選んでもらう（brainstorming の進め方）。決まったら `10-gui.md` の §3.5 と Q-1003 を更新する。
3. 余白の決まり（たとえば 8 の倍数）を決めて `10-gui.md` に書く。
4. ニューモーフィズムの LookAndFeel（暗い背景で、左上に明るい縁・右下に影）、Serum 風の ENV 表示を作り、exe を作り直してユーザーに確かめてもらう。
