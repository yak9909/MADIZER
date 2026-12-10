# ENV のカーブと MOD ページ（2026-12-10）

ユーザーの要望：「ENV の点と点の間に LFO のようにカーブをいじれるように」「次のタブの作成にも取り掛かって」。
ページは MAIN / PRE / MOD / FX の順なので、「次のタブ」は MOD とした（私が決めたこと）。
参考：`docs/design/gui-references/reference-7.png`・`reference-8.png`（どちらも曲がった ENV と、MOD MATRIX の行を描いている）。配置は画像に寄せず、Serum・Vital の Matrix のページの考え方と、使う頻度で決めた。

## 1. ENV のカーブ（D-077）

- 曲げられるのは ATTACK・DECAY・RELEASE の 3 区間。サステインの平らな区間は曲げない。
- 式は LFO の区間と同じ `LfoShape::curve`（-10〜+10、0 で直線）。別の式は作らない。
- 操作も LFO と同じ：区間の真ん中の丸を上下にドラッグ（12 px で 1。丸が上へ動く向きに曲がる）、Shift ＋ダブルクリックで直線。ホバーで丸を明るくし、カーソルは上下の矢印。
- 幅 16 px 未満・高さ 4 px 未満の区間と、表示の外の区間には丸を出さない（押せない・曲げても見えない）。
- カーブは ENV のセットごとに持ち、つまみを回しても残る。A/B に入る（古い状態は 4 つの値だけなので、カーブはあるときだけ読む）。
- 初期値は直線（既存の見た目を変えない）。

コード：`src/gui/EnvScale.h`（`Adsr` の `attackCurve`・`decayCurve`・`releaseCurve`、`segmentValue`）、`EnvGraph`（`curveHandle`・`curveAt`）、`EnvPanel`。

## 2. MOD ページ（D-078）

```
┌ SOURCES ─┐┌ MATRIX ───────────────────────────────── [+ ADD] ┐
│ MACRO    ││ #  SOURCE  >  DESTINATION   AMOUNT     MODE  ⏻ × │
│ ENV      ││ 1 [ENV 2 ▾] > [LAYER 1 SHIFT▾] ──+40%──  UNI|BI ⏻ × │
│ LFO      │└───────────────────────────────────────────────────┘
│ NOTE     │┌ LFO 1-6 ✥ ───────────────── GRID 4 x 4  [Sine ▾] ┐
│ ANALYSIS ││   大きな LFO の形（MAIN と同じ形）                  │
└──────────┘└───────────────────────────────────────────────────┘
```

| 欄 | 中身 | 私が決めたこと |
|---|---|---|
| SOURCES（左、幅 240） | ソースの札を 2 列。押すと選ぶ、ドラッグでつなぐ、つないだ数を青で | NOTE に RANDOM を入れて 5 つのグループにした（縦に収めるため） |
| MATRIX（右上） | 接続の一覧と編集 | 落とし先：MOD ページではつまみが見えないので、MATRIX に落とすとつなぐ先のメニューを出す |
| LFO（右下、高さ 296） | MAIN の LFO と同じ形の大きな編集 | 10 の元の予定は右上だったが、MAIN と同じ下段にした。RATE などは MAIN にだけ置く（中身を 2 か所で持たない） |

- 接続の本体は `ModulationHub`、LFO の本体は `LfoPanel`。MOD ページは表示と編集の入口だけで、A/B の値の集め方には入れない（A/B のあとは `ModPage::refresh`）。
- つなぐ先の一覧は `src/gui/ModTargets.h`。各欄の `setModTarget` と一致するかはテストで確かめる。
- MOD ページの取っ手は、MAIN・下段の取っ手と別の ID（`mod-chip-handle-…`、`mod-page-handle-…`）。
- あとから作る MATRIX の行にも `disableKeyboardFocus` を通す（D-016）。

## 3. ほかの案（報告で並べるもの）

- ENV の初期値を Serum のように DECAY・RELEASE を曲げておく：見た目と音が自然に近いが、今の見本の形と PNG が変わる。`EnvPanel::sets` の初期値を変えるだけ。
- MOD の LFO を右上に置き、MATRIX を左下から右下まで広く取る：行が多いときに見やすいが、LFO の幅が狭くなる。`ModPage::resized` を入れ替えるだけ。
- ソースを MATRIX に落としたとき、メニューではなく、つなぐ先が空の行を作る：手数は同じで、行のドロップダウンで先を選ぶ。`ModMatrix` に先が空の接続を許す変更が要る。
- MATRIX にカーブ・補助ソースの列を足す（09 §3.4）：本番の音の処理と一緒に決める。
