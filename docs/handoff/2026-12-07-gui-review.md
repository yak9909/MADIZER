# 引き継ぎメモ（2026-12-07 更新）

## 再開したら最初に読むもの
1. このメモ
2. `docs/design/00-master.md`（毎回読む）と `docs/design/10-gui.md`（§3.5〜3.8 が今回の見直し）
3. `docs/research/gui-layouts.md`（既存の VST の画面の分け方の調査）
4. 作業記録：`.superpowers/sdd/2026-12-07-phase1-minimal-sampler/progress.md`（git の管理外）

## 今の状態
- ブランチ `phase1-gui-mock`（GitHub にプッシュ済み）。
- 計画：`docs/superpowers/plans/2026-12-07-phase1-minimal-sampler.md`。作業 2〜7 は未着手。**ユーザーが新しい見本を確かめるまで進めない**。
- ビルドとテスト：`.superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`（`-Config Release -Targets MADIZER_Standalone -NoTest` で exe だけ）。テスト 13 件、警告 0 件。
- exe：`build/MADIZER_artefacts/Release/Standalone/MADIZER.exe`
- 画面の PNG 書き出し：`build/Debug/madizer_tests.exe "[snapshot]"`（環境変数 `MADIZER_SNAPSHOT_DIR` に書く）。見た目を変えたら、これで自分の目でも確かめる。

## ユーザーからの GUI の指摘（2026-12-07）と対応
| 指摘 | 対応 |
|---|---|
| 1. ENV の縮尺が変わって長さがわからない。Serum のように | Serum 2 のマニュアルで仕組みを確かめ、時間の目盛り・Lock（自動の縮尺）・固定の縮尺での拡大縮小を入れた（D-062、10 §3.8）。初期状態は固定の縮尺 |
| 2. 安っぽい。タブ・MODE の配置。余白が不統一 | タブは見出しの中へ、MODE は右下の欄の見出しへ移した。余白を 8 の倍数に統一（D-063、`src/gui/Layout.h`） |
| 3. ニューモーフィズム。ドロップダウンとボタンをリッチに | LookAndFeel と `src/gui/Neumorph.*` で、浮いた形・へこんだ形を描くようにした（D-061、10 §3.7） |
| 4・5. 参考画像に寄せすぎ。VST を調べ、頻度と連動で配置 | 9 製品を調べ（research/gui-layouts.md）、配置の案を 3 つ作って 10 §3.5 に残した。案 1 で作り直した |

ユーザーは「全部進めて」と指示したので、配置の案はユーザーに選んでもらわず、私のおすすめの案 1 で作った。**Q-1003 はまだ開いている**。

## 2026-12-07 夜の追加
- ユーザーの質問「特定の位置から再生したい（Harmor のようにカーソル・ループ位置）」に対応した：SLICE BY に「None (whole)」、波形の上の開始位置の帯（▼）、Ctrl ＋ドラッグのループ、ループの両端の印、SLICE の START・FWD/PING。Q-419・Q-420（04）は案のまま開いている。
- ユーザーの提案で、MACRO を 4 個 × 2 段にし、鍵盤を C0〜B4 に伸ばした。
- 「全機能を足して」と言われて始めたが、途中で「やっぱりまだ全部は作らないで。必要な機能だけでよい」と指示された。PRE・MOD・FX の中身、切り取り窓、設定の窓は作っていない。置き場所の予定だけを 10 §3.5.1 に書いた。
- テスト 19 件、警告 0 件。

## 次の 1 手
1. ユーザーに新しい exe を確かめてもらう。特に、案 1 の配置でよいか（案 2・3 にするか）、ENV の初期状態を固定の縮尺にしたのでよいか、ニューモーフィズムの強さ。
2. 決まったら Q-1003 を閉じて D に移し、作業 2 に進む。
