# グラニュラー（⑥。2026-12-12）

元：設計書 `2026-12-12-playback-rework-design.md` §1-5（ユーザーの指摘「グラニュラーが実装されていない」。prototype.md）。
調査：`~/research/granular-synthesis/sources/`（Bencina 2006、Beads・Clouds のソース、Ableton Granulator III、Serum 2 のマニュアル）。
進め方：訊かずに推奨案で作る（メモリ `no-routine-approval-stops`）。

## 1. 私が決めたこと

### 1-1 範囲：Resample の GRAIN（D-095）
- GRAIN は PLAYBACK が Resample のときに使う。粒は再生位置（＋SPRAY）から、キーの高さの倍率（＋PITCH のばらつき）で素材を読む。フォルマントは高さと一緒に動く（Serum 2・Granulator III と同じ）。
- 設計書 §1-5 は「Wavetable 以外の全方式で、方式ごとに読む」としていたが、PSOLA・Resynth は今回は作らない。理由：PSOLA はもともと周期ごとの粒を並べる方式で、粒の雲を重ねると役目が重なる。粒ごとに PSOLA を回すと状態（1 つ 128 KB）が 32 粒 × 64 ボイスで約 270 MB になる。Resynth も粒ごとに 1 周期の波形を作る必要があり重い。→ §3 のほかの案。
- GRAIN がオンなら STRETCH は効かせず、ボタンを灰色にする（両方とも「長さを高さと別にする」仕組みのため）。

### 1-2 動き
- 再生位置は SPEED で進む（長さは高さと別。Serum 2 の SCAN と同じ）。伸び縮みの印も効く。ループ・GATE / TRIGGER・STAY / EXIT は今と同じ（`advanceLoop`）。範囲の終わりを過ぎたら新しい粒を作らず、鳴っている粒が終わったらボイスを止める。リリースの間も粒を作り続ける（ENV が下げる）。
- 粒の間隔：SYNC がオンなら 1 ÷ DENSITY の一定。オフなら平均がその長さの指数分布（Bencina 2006：`-log(random) / D`）。鳴らし始めにすぐ 1 粒作る。
- 窓はハン（Bencina：10〜15 ms より短い粒では窓の形が歪みになるので、なめらかな窓）。
- 音量：粒どうしは位相がそろわないので、√(重なりの平均＝DENSITY × SIZE) で割る（Beads は √(鳴っている粒の数)）。重なりが 1 より少ないときは割らない（まばらな粒は素の大きさ）。DENSITY・SIZE を変えたときの差はテストの 4 つの組で 3.8 dB 以内。
- 粒の上限：ノート 1 つで 32 粒（ユニゾンでは数で割る。UNI 16 なら 1 ボイス 2 粒）。上限なら新しい粒を作らず、鳴っている粒は止めない（Bencina の Limiting Grain Polyphony：途中で切ると音が汚れるが、粒を 1 つ抜いても気づきにくい）。
- 乱数はボイスごとに種を決める（鳴らし始めの順番とノート番号）。粒はボイスの中の固定の配列に持ち、オーディオスレッドで確保しない。

### 1-3 パラメータ（レイヤーごと。今の ID の後ろに足した）
| ID | 名前 | 範囲 | 初期 | 種類 |
|---|---|---|---|---|
| grain | GRAIN | オン・オフ | オフ | ボイス |
| grainsize | SIZE | 5〜1000 ms（真ん中 80） | 80 ms | ボイス（変調できる） |
| graindensity | DENSITY | 1〜200 粒/秒（真ん中 25） | 25 | ボイス（変調できる） |
| grainspray | SPRAY | 0〜500 ms（指数、真ん中 50） | 10 ms | ボイス（変調できる） |
| grainpitch | PITCH | 0〜1200 セント（指数、真ん中 100） | 0 | ボイス（変調できる） |
| grainpan | PAN | 0〜100 % | 0 | ボイス（変調できる） |
| grainsync | SYNC | オン・オフ | オフ | ボイス |
パラメータは全部で 127 個。範囲は `core/Ranges.h` にまとめ、パラメータ・画面・モジュレーションで同じものを使う。

### 1-4 画面
- LAYER の欄は 4 列すべて埋まっているので、見出しの右に **SOUND / GRAIN** の切り替えを置き、GRAIN を選ぶとピッチ〜ユニゾンの段の代わりにグラニュラーの段を出す（ENV の 1〜4、LFO の 1〜6 の切り替えと同じ形）。PLAYBACK の段はどちらでも出す（GRAIN がオンなら SPEED が出る）。
- 並びは Serum 2 の Granular と同じ考え方：上の段に粒の作り方（GRAIN のオン・オフ、SIZE、DENSITY、SYNC）、下の段（RANDOM）に粒ごとのばらつき（SPRAY、PITCH、PAN）。
- Resample 以外では GRAIN の部品を灰色にし、「GRAIN works with Resample」と出す。
- タブの名前を VOICE にしなかったのは、見出しに素材の名前（例 VOICE）が出て紛らわしいため。

## 2. 計測（2026-12-12、Release、44.1 kHz、ブロック 512。80 ms・50 粒/秒・SPRAY 10 ms）
- 8 音 × UNI 1：実時間の 6.3%（一番重いブロック 1.1 ms）。1 音 × UNI 16：8.0%。8 音 × UNI 16：30.3%（6.9 ms）。

## 3. ほかの案（報告で並べる）
- PSOLA・Resynth でも GRAIN を使う。安い形として、GRAIN の SPRAY・PAN を PSOLA の粒（周期ごとの粒）に効かせる案がある。
- 粒の窓の形を選べるようにする（Serum 2 の Tukey・Gaussian など）、粒の向き（逆再生）のばらつき、長さのばらつき。
- DENSITY を拍に合わせる、Serum 2 の「Grains」（重なりの数で決める）モード。
- まばらな粒も同じ大きさに上げる（√(重なり) で常に割る）。
- 粒の上限を全体で持つ（今はノートごと）。
