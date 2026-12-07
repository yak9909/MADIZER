# 既存の VST の画面の分け方の調査

MADIZER の画面の配置（10 §3.5、Q-1003）を決め直すため、既存のシンセ・サンプラー 9 製品の画面の分け方を調べた（2026-12-07）。
観点は、ユーザーの指摘（docs/handoff/2026-12-07-gui-review.md の 4・5）にある「何をよく使うか」「何と何を一緒に操作するか」の 2 つ。
「確認済み」は公式マニュアル・公式ドキュメント・レビューで確かめたもの、「記憶」は一次資料までたどれていないもの。

**まとめ**：画面の分け方は 4 つの型に分かれる。MADIZER はレイヤーが最大 4 つと少なく、波形とスライスを常に見ながら操作するので、「常に見える部分＋タブで差し替える部分」の型を土台にし、スライスを選ぶとそのスライスの設定の欄が切り替わる型（Slicex の形）を組み合わせるのが合うと考える。

1. 9 製品のうち 5 製品（Serum、Vital、Pigments、Simpler、Slicex）は、**いつも見えている部分**と、タブや選択で**差し替わる部分**に画面を分けている。いつも見えている部分に置かれるのは、プリセット名、マクロ、鍵盤、モジュレーションのソースが多い。
2. 波形を中心にするサンプラーでは、Simpler がスライスの分け方のつまみを**波形のすぐ横**に置き、Slicex がリージョン（スライス）を選ぶとそのリージョンの設定の欄に切り替わる。
3. モジュレーションのソース（ENV・LFO）を、つなぐ先のつまみと**同じ画面に並べる**製品が多い。Pigments は画面の下半分をモジュレーションのソース専用にしている。
4. 部品の数が多い製品（Falcon、HALion、Kontakt）は、ツリーや一覧で対象を選び、選んだもののパラメータを出す。MADIZER のレイヤー数（最大 4）では、ツリーまでは要らない。
5. ENV の表示は、Serum 2 が「表示に合わせて縮尺を変える」と「縮尺を固定して手で拡大縮小する」を Lock ボタンで切り替え、どちらでも**時間の目盛り**を下に出している。

---

## 1. 製品ごとの画面の分け方

| 製品 | いつも見えている部分 | 差し替わる部分（切り替え方） | モジュレーションのソースの場所 | 出典 |
|---|---|---|---|---|
| Serum 2 | 上部の見出し（プリセット名と `< >`、元に戻す・やり直し）、下部の鍵盤 | 本体を 5 つのビュー（Osc / Mix / FX / Matrix / Global）で切り替える | ENV 1〜4 は 1 つの欄にまとめ、タブで切り替える。オシレーターの下の帯に ENV・LFO・マクロが並ぶ（帯がどのビューで見えるかは記憶） | 確認済み（マニュアル、edmprod）。帯の位置は記憶 |
| Vital | 上部のツールバー（プリセット、出力の波形、タブ）、下部の鍵盤 | 本体を 4 つのタブ（Voice / Effects / Matrix / Advanced）で切り替える | マクロは左、ENV・LFO・ランダムは右（タブを替えても見えるかは未確認） | 確認済み（musicradar、edmprod） |
| Pigments | 下半分（モジュレーションのソース） | 上半分を Synth / Effects / Sequencer で切り替える | 中央にソースの列（スロット）、下半分にソースの編集面。Pigments 4 では FX と Sequencer をボタン 1 つで切れる | 確認済み（Sound On Sound、musicradar） |
| Phase Plant | すべて（タブなし） | なし。モジュールを足して並べる | 画面の下の横一列。マクロ 8 個はプリセット名のすぐ下 | 確認済み（公式ドキュメント） |
| Simpler | 2 つのタブ（Sample / Controls） | Sample タブ（波形と再生の設定）と Controls タブ（フィルター・ENV・LFO）を切り替える。拡大表示では波形を Live のメインの画面に出し、Controls がデバイスの欄（Device View）全体に広がる | Controls タブの中。ENV は Amp / Filter / Pitch をボタンで切り替える | 確認済み（Live 12 マニュアル） |
| Slicex | Master パネル（上）。Compact 表示ではこれだけになる | 中段の Articulation パネルが、選んだリージョンの設定に切り替わる。下段は波形の編集（Edison と同じ部品）と鍵盤 | Articulation パネルの中。ENV は「何を動かすか」（上の列のタブ）と「どのソースか」（下の列のタブ）で切り替える | 確認済み（FL Studio マニュアル） |
| Falcon | 左のサイドバー（Parts / Tree / List）、右のサイドバー（ブラウザー） | 中央を Edit などのタブで切り替える。Edit タブは Program / Layer / Keygroup / Oscillator / Mapping / Modulation の欄を縦に並べ、欄ごとに表示・折りたたみができる | 各階層の欄に、FX・イベント・モジュレーションの「レーン」を縮めて出せる | 確認済み（マニュアル） |
| HALion | スロットのラック、プログラムのツリー | ツリーで選んだもの（レイヤー、ゾーン、FX）のパラメータを Sound Editor に出す。Sound Editor は欄ごとに表示を切り替えられる | Sound Editor の中 | 確認済み（公式ヘルプ）。既定の画面の並びは見つからなかった |
| Kontakt | 楽器の見出し（グループの管理、元に戻す、保存） | Edit モードで、Mapping Editor・Wave Editor などをボタンで出し入れする | 各モジュール（Source、Amplifier など）の下に、そのモジュールにつないだモジュレーターが並ぶ | 見出しとエディターの出し入れは確認済み（公式マニュアル）。モジュールの並びは記憶 |

---

## 2. 画面の分け方は 4 つの型に分かれる

| 型 | 製品 | 向いているもの | 弱いところ |
|---|---|---|---|
| A. 常に見える部分＋タブで差し替える部分 | Serum 2、Vital、Pigments、Simpler | 部品の種類が決まっていて、数が少ないもの | タブの先にあるものは、ほかのタブと同時には見えない |
| B. 1 画面にすべて並べる | Phase Plant | モジュールを自由に足す構成 | 部品が増えると 1 つ 1 つが小さくなる |
| C. ツリー・一覧で選び、選んだものを編集する | Falcon、HALion、Kontakt | 階層が深く、部品が多いもの | 操作のたびに選び直す手間がかかる |
| D. 選んだものに合わせて、中段の設定の欄が切り替わる | Slicex（リージョン） | 同じ種類のものが多数あり、1 つずつ設定を持つもの（スライス） | 2 つのスライスの設定を見比べにくい |

A の型でも、「何を常に見せるか」は製品によって違う。Pigments は下半分をモジュレーションのソースにあて、Synth・Effects・Sequencer のどれを開いていてもソースが見える。Serum 2 と Vital は、見出しと鍵盤だけを常に見せる。

---

## 3. 一緒に操作するものは、隣に置かれている

各製品で隣どうしに置かれているものを、MADIZER の操作に関係するものに絞って挙げる。

**波形とスライスの分け方**：Simpler は、Slicing モードのとき、波形のすぐ横に Slice By・Sensitivity・Division・Regions・Playback を並べ、モードによって横のつまみが入れ替わる。モードの切り替えも Sample タブの左端にある。分け方を変えると波形の上の区切り（自動の区切りは青、手で足した区切りは白）がすぐに変わるので、つまみと波形を同時に見られる位置に置いている（確認済み、Live 12 マニュアル）。

**スライスの選択と、そのスライスの設定**：Slicex は、中段の Region selector でリージョンを選ぶと、Articulation パネルがそのリージョンの設定に切り替わる。8 つのアーティキュレーター（ENV・フィルター・速さなどの設定の組）をリージョンにつなぐ（確認済み、FL Studio マニュアル）。MADIZER の「ENV のセットをスライスごとに選ぶ」（D-027）は、この形をもとにしている。

**モジュレーションのソースと、つなぐ先**：Pigments は、ソースの列をつまみの画面と同時に見せ、使っているソースには動いている様子を小さく表示する。Sound On Sound の評者はこれを「見た中で一番わかりやすいモジュレーションの扱い」と書いている（確認済み）。Phase Plant も、モジュレーションの欄を画面の下に常に出している。

**ENV の表示と ENV のつまみ**：Serum 2 は、ENV のグラフの横に ATK・HOLD・DEC・SUS・REL のつまみを置き、グラフを直接ドラッグしても、つまみを回しても形を変えられる。Simpler は、ENV の欄で Amp / Filter / Pitch をボタンで切り替え、同じグラフを使い回す。

**マクロ**：Phase Plant はプリセット名のすぐ下に大きなつまみ 8 個を置き、Vital は左端に置く。どちらも、どのページを開いていても触れる場所にある（Vital はタブを替えたときの表示を未確認）。

**鍵盤**：Serum 2 と Vital は下部に常に出している。Phase Plant は状態表示の欄の鍵盤のアイコンを押したときだけ出す。

---

## 4. ENV の表示：Serum 2 は縮尺の決め方を Lock で切り替え、時間の目盛りを常に出す

ユーザーの指摘 1（「エンベロープの大きさに合わせて縮尺が変わるので、長さがわかりにくい。Serum のようにしてほしい」）にかかわる。

Serum 2 マニュアル（p.184〜185）に書かれている ENV の表示の仕組み：

| 項目 | 内容 |
|---|---|
| Lock ボタン（ロックしたとき） | ENV が常に表示の幅いっぱいに収まるよう、自動で拡大縮小する。時間を変えると、**グラフの下の目盛り**が表す時間の長さが変わる |
| Lock ボタン（外したとき） | Lock ボタンのすぐ下のズームの欄を上下にドラッグして、手で拡大縮小する。縮尺は固定され、時間を変えるとグラフの形の長さが変わる |
| 背景の縦線 | 右クリックの Grid で、時間（ms）の間隔か、拍の間隔かを選ぶ |
| つまみの単位 | MS と BPM を切り替える。BPM にすると、ms の値に一番近い音符の長さに直す |
| ほかの ENV との比較 | ENV 2〜4 を選んでいるとき、ENV 1 の形を背景に灰色で薄く出す |
| 4 つの ENV | ENV 1〜4 は 1 つの欄でタブで切り替える。ENV 1 は音量につながっている（MADIZER の D-010 と同じ） |

ほかの製品では、Omnisphere・Trilian（Spectrasonics）が、拡大縮小のつまみとマウスホイール、全体を収める自動ズームのボタンを持つ。HALion の ENV のエディターは、横軸を時間にし、スクロールバーの横の＋−ボタンか、時間の欄のドラッグで拡大縮小する（確認済み、各社の公式マニュアル）。

今の MADIZER の見本は、Serum 2 の「ロックしたとき」に近いが、時間の目盛りがないので、長さが読み取れない。Serum 2 の形にそろえるなら、少なくとも次の 3 つが要る。

1. グラフの下の時間の目盛り（ms / s の数字つき）
2. 縮尺を固定するか、表示に合わせるかの切り替え（Lock）と、手での拡大縮小
3. 背景の縦線（時間の間隔か拍の間隔）

---

## 5. MADIZER の配置への提案

以下は、§1〜4 の調査から筆者が導いた提案で、決定ではない。配置の案は次の作業（引き継ぎメモの「次の 1 手」2）で 2〜3 つ作り、ユーザーに選んでもらう。

- **土台は A の型（常に見える部分＋タブ）にする。** MADIZER の部品は種類が決まっていて（素材、スライス、再生、事前処理、モジュレーション、FX）、レイヤーも最大 4 つと少ないので、C の型のツリーは要らない。
- **波形とスライスの分け方のつまみは、同じ欄に置く**（Simpler と同じ）。今の見本もそうしているので、この点は変えない。
- **スライスを選ぶと、そのスライスの設定（ENV のセット、ループ、終わり方）に切り替わる欄を、波形のそばに置く**（Slicex と同じ。D-027）。
- **常に見える部分に何を入れるかを、案ごとに変えて比べる。** 候補は、マクロ 8 個、鍵盤（キースイッチの色分けが要る）、ENV・LFO の欄（Pigments の形）。全部を常に見せると波形の欄が狭くなるので、ここが案の違いになる。
- **ENV の表示は §4 の 3 つを入れる。**

---

## 6. データの限界

- 画面の並びの一部は、レビューや記憶にもとづく。Serum 2 の「ENV・LFO の帯がどのビューで見えるか」、Vital の「タブを替えたときにマクロとモジュレーションの欄が見えるか」、Kontakt の Edit モードのモジュールの並びは、一次資料で確かめていない。製品を実際に開けば確かめられる。
- 「何をよく使うか」は、各製品の作りから推し量ったもので、利用者を調べた数字ではない。
- HALion は画面の並びを利用者が変えられるので、既定の並びを見つけられなかった。

## 7. 方法

- 各製品の公式マニュアル・公式ドキュメント（Serum 2 User Guide、Ableton Live 12 マニュアルの Simpler の章、FL Studio マニュアルの Slicex の章、UVI Falcon マニュアル、Steinberg HALion 7 のヘルプ、Native Instruments の Kontakt マニュアル、Kilohearts の Phase Plant ドキュメント）を読んだ。Serum 2 と Falcon のマニュアルは PDF を取り出して該当ページを読んだ。
- 公式資料で足りないところは、Sound On Sound、MusicRadar、EDMProd、LANDR のレビュー・解説で補った。

## 出典

- [Serum 2 User Guide（Xfer Records）](https://xferrecords.com/manual/serum-2)：p.18（プリセット名と `< >`）、p.183〜185（ENV の表示、Lock、Grid、MS / BPM）
- [Serum 2 Tutorial（EDMProd）](https://www.edmprod.com/serum-2-guide/)：Serum 2 の 5 つのビュー
- [Fantastic (free) plugins and how to use them: Vital（MusicRadar）](https://www.musicradar.com/music-tech/plugins/fantastic-free-plugins-and-how-to-use-them-vital)
- [Vital Synth Guide（EDMProd）](https://www.edmprod.com/vital-synth/)
- [Vital Synth: How to Use It（LANDR）](https://blog.landr.com/vital-synth)
- [Arturia Pigments review（Sound On Sound）](https://www.soundonsound.com/reviews/arturia-pigments)
- [The ultimate guide to Arturia Pigments 4（MusicRadar）](https://musicradar.com/news/guide-arturia-pigments-4)
- [Phase Plant（Kilohearts ドキュメント）](https://kilohearts.com/docs/phase_plant)、[Modulation](https://kilohearts.com/docs/modulation)
- [Live Instrument Reference（Ableton Live 12 マニュアル）](https://www.ableton.com/en/live-manual/12/live-instrument-reference/)：31.11 Simpler
- [Slicex（FL Studio マニュアル）](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Slicex.htm)、[Slicex Articulator](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Slicex%20Articulator.htm)、[Slicex Master](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Slicex%20Master.htm)
- [UVI Falcon マニュアル](https://www.barryrudolph.com/recall/manuals/falcon_manual.pdf)：p.25〜28（Main ビュー、Edit タブ）
- [HALion 7：Available Editors](https://steinberg.help/halion/v7/en/halion/topics/control_panel/editors_available_overview_r.html)、[Zone Editor Toolbar](https://steinberg.help/halion/v7/en/halion/topics/editing_zones/zone_editor_toolbar_r.html)、[Envelope editors zooming](https://steinberg.help/halion/v7/en/halion/topics/_shared/envelope_editors_zooming_t.html)
- [Kontakt：Classic view / Instrument Edit mode（Native Instruments）](https://www.native-instruments.com/ni-tech-manuals/kontakt-manual/en/classic-view)
- [Omnisphere：Envelopes Zoom（Spectrasonics）](https://support.spectrasonics.net/manual/Omnisphere/edit_page/envelopes/page18.html)
