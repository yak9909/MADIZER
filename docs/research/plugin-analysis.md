# Harmor・Serum 2・Spinal の解析（2026-12-12 夜）

ユーザーがリポジトリのルートに置いた 3 つのプラグイン（`IL Harmor x64.dll`、`Serum2.vst3` 2.1.2、`Spinal.vst3` 1.2.0。git には入れない：`.git/info/exclude`）を調べた。

**やり方の決まり**：見たのは、バイナリに入っている文字列（画面の説明文・パラメータ名・ライブラリの名前）、公開されているマニュアル、プラグインを読み込んで鳴らした音の測定（黒箱）だけ。逆アセンブルしたコードは見ない・写さない（MADIZER は AGPLv3 で公開するため。他社のコードを写すと著作権の問題になる）。抜き出した文字列の全文は `~/research/plugin-analysis/sources/`（リポジトリの外）にある。

## 1. Spinal（rojico works、1.2.0）

Q-008 の「prototype.md の Spinal」はこれ。JUCE 8 のプラグインで、ライセンスの確認はない（"This build does not use licences"）。第三者の部品の一覧（画面の About）に次がある：

| 部品 | 用途の説明 | ライセンス |
|---|---|---|
| JUCE 8 | Audio platform and plug-in interface | AGPLv3 / commercial |
| **Signalsmith Stretch** | **Time-independent pitch** | MIT |
| Signalsmith Linear | Time-stretch and spectral utilities | MIT |
| LiteRT・TIGER-DnR | 声と BGM の分離（AI） | Apache-2.0 |

### 1-1 タイムストレッチ（TIME LOCK）
- **MADIZER と同じ Signalsmith Stretch を使っている。** 質の差はライブラリではなく、使い方の差。
- 説明文から読める使い方：
  - Warp（伸び縮みの印）は、鳴らす前に裏で作る（"ONE SHOT: wait for Warp to finish"、"Preview isn't ready. Wait for UPDATE/Warp to finish"、"Warp failed: shorten the source or reduce stretch amount"、内部の名前 `stretchRendered`）。MADIZER は印を、鳴らしながら入力の読む速さを変えて詰めている。
  - ピッチの方式は VARISPEED（リサンプル）・TIME LOCK（Signalsmith）・SOLOIST（独自。準備ができるまでは TIME LOCK で鳴らす："SOLOIST is not ready: playing with TIME LOCK"）の 3 つ。LOOP と ONE SHOT でそれぞれ覚える。
  - FORMANT："How much of the voice character VARISPEED / TIME LOCK keep against the key's pitch: 0 % moves it with the pitch, 100 % keeps it"。MADIZER の KEEP と同じ考え方。
  - ユニゾン："VARISPEED plays every copy; TIME LOCK / SOLOIST make them from the note's own sound"。タイムストレッチのときは、ユニゾンの写しを**ノートの 1 つの出力から作る**（ボイスごとにストレッチを回さない）。
  - 声の高さの平らにする処理（FLATTEN A・B）も鳴らす前に作る（"Made before MIDI and remade when Warp or FLATTEN changes"）。
- 素材の長さの上限は 15 秒（読み込みのとき切り取る。"This sound is longer than 15 seconds"）。

### 1-2 SPECT（倍音と残り。MADIZER の Resynth にあたる）
画面の説明文：
- 倍音の数："How many harmonics sound: fewer is rounder and cleaner, all is the voice as recorded."
- 倍音でない成分："What is not harmonic (breath, consonants): 0 % the harmonics alone, 100 % as recorded."
- 追従の遅さ："How slowly the harmonics follow the sound: 0 % as recorded, more melts the voice's movement into a held tone."

つまり「倍音＋倍音でない残り」に分け、全部を 100% にすると**録音どおり**に戻る作り。MADIZER の Resynth（倍音だけ、包絡から大きさ、位相 0）とはここが違う。

### 1-3 LOOP
- LOOP は Loop IN と Loop OUT の間を、キーを押している間くり返す（PLAY の位置から鳴らし始める）。
- SEAM MATCH："Match LOOP OUT height and slope to LOOP IN, each channel on its own."（ループの終わりの値と傾きを頭に合わせる。チャンネルごと）
- LOOP FADE（IN・OUT）。
- FIND LOOP："Loop IN / OUT onto one pitch period of the voice inside them."（範囲の中の 1 周期にそろえる）
- AUTO LOOP："Loop IN / OUT onto the first steady part of the voice after PLAY."（PLAY のあとの最初の安定した所）。SPECT の解析を使う。
- 注意：FIND LOOP の「範囲を決めて機械が 1 つ選ぶ」形は、2026-12-07 にユーザーが「何度も範囲を設定し直す必要がある」と不満を言った形そのもの。D-067（範囲は人が決め、機械は候補を並べる）と食い違うので写さない。写す候補は SEAM MATCH と LOOP FADE。

### 1-4 GRAIN
MADIZER の GRAIN（ms 単位の粒を SIZE・DENSITY で撒く）とは別物で、**1 周期の粒**を並べて声を保ったまま鳴らし続ける：
- "GRAIN lays one-period grains from the region for as long as a key is held."
- SEAM："On: periods laid end to end, each end bent to meet the next start (LOOP's SEAM MATCH). Off: grains overlapped under a window."
- MELT："0: every period a new grain, joined as it is (a jump). Above: each new grain melts into the last waveform over this long (up to 500 ms)."
- RANDOM："How far each new grain may land from the last: 100 % anywhere in the region, low values wander nearby, 0 % one grain."
- WIDTH："Streams of different grains on the same pitch, averaged (1-4)."
- HUMAN："Centre: each grain as recorded. Left: flat (pitch and level evened out). Right: a singer's drift, tremor and jitter added."
- BREATH："0 %: the voice alone, its breath taken out. 100 %: the breath as recorded. The breath is never melted."（倍音でない成分は粒にしない）
- 領域の自動選択："The longest stretch of voice without a break, as the region."
- これは後回しにしている「PSOLA の GRAIN」（D-095）の形として使える。

### 1-5 そのほか
- ユニゾン：COPIES 1〜16、DETUNE（初期 25 セント、一番外の写しの幅）、BLEND（0% 中央だけ・50% 全部同じ・100% 脇だけ）、WIDTH（初期 100%）。
- PHASE 1（素材そのものの声の性質＝フォルマントを動かす。鳴らす高さと時間は変えない）。

## 2. Serum 2（Xfer Records、2.1.2）

### 2-1 UNISON
パラメータ名（文字列）とマニュアル（`~/research/sampler-display-by-playback/sources/serum2-manual-root.txt` 1837-1994）：
- デチューンの形（MODE）：`kDetuneLinear`・`kDetuneSuper`・`kDetuneExp`・`kDetuneInv`・`kDetuneRandom`（Linear・Super・Exp・Inv・Random）。
- STACK：`kNoUnisonStack`・`kOctave1〜3`・`kOctaveFifth1〜3`・`kCenter12`・`kCenter24`（重ねる音程。Center-12 は中央のボイスを 1 オクターブ下に）。
- そのほか：`kParamUnisonRange`（デチューンの幅）、`kParamDetuneWid`、`kParamUnisonStereo`（WIDTH）、`kParamUnisonSpan`・`kParamUnisonSpanBipolar`、`kParamUnisonRotate`、`kParamRandomStart`、`kParamUnisonWarp`・`kParamUnisonWarp2`・`kParamUnisonWTPos`（ボイスごとに WARP・WT POS を散らす）、発音の時間のずらし方 `kTogether`・`kEven`・`kExponential`・`kRandom`（グラニュラー）。
- BLEND：「既定の 75% で全部のボイスが同じ大きさ」（マニュアル 1992-1994）。
- 式（各ボイスの周波数・大きさ）は文字列にもマニュアルにもない。§4 の測定で求める。

### 2-2 CRS
- `kParamCoarsePit`（Coarse Pitch）。オシレーターのパラメータの並び：`kParamOctave`・`kParamPitch`（SEM）・`kParamFine`・`kParamCoarsePit`・`kParamPitchRatio`・`kParamHzOffset`・`kParamPitchTrack`。
- 範囲は §4 の測定で確かめる。

## 3. Harmor（Image-Line、2017 年版の FL Studio 用 DLL）

FL Studio の中でしか動かない形式なので、鳴らして測ることはできない。マニュアル（`~/research/sinusoidal-resynthesis/sources/harmor-manual.md`）と文字列から：
- 最大 516 本の部分音（ボイスごと・ユニゾンの声ごと）。
- 再合成モードは、部分音の**大きさの面と周波数の面**を持ち、**部分音の位相を元の音に合わせて動かす**（819-829 行："Resynthesis mode modulates the phases of partials depending on the source audio"）。だから "sampler-quality" の再現になる。画像モードは位相を固定するので質が落ちる。
- 再合成の設定（文字列）："Resynthesis method"、"Highest partial count"、"Partials safety ceiling"、"Transient detection factor"、"Transient declicking time"、"Filter unharmonics (based on middle note)"、"Denoising / thinning after resynthesis"。アタック（過渡音）を特別に扱っている。
- sharp："transients only" と "transients + phasiness"（マニュアル 909 行：アタックを鋭くする）。
- 伸び縮みは zplane の élastique（"elastique version 2/3"、"ElastiqueSoloist"）。商用のライブラリなので MADIZER では使えない（D-050）。

## 4. 黒箱の測定（Serum 2）

JUCE で VST3 を読み込む小さなホスト（作業用。リポジトリには入れていない）で Serum 2 を 48 kHz で鳴らし、後ろの 2^18 点をブラックマン・ハリスの窓で FFT して、各ボイスの周波数・大きさ・左右を測った。初期のパッチ（OSC A のみ）、ノート 69（440 Hz）、`A Rand Phase` 0。

### 4-1 パラメータの範囲（`getText` で読んだ値）
| パラメータ | 範囲・形 |
|---|---|
| A Coarse Pitch（CRS） | **−64〜+64 半音**、刻みなしの直線（真ん中は "--"） |
| A Octave / Semi / Fine | ±4 / ±12（整数）/ ±100 セント |
| A Uni Detune | 表示 0.00〜1.00 は**位置の 2 乗**（位置 0.5 で 0.25 が初期値） |
| A Uni Blend | 0〜100、初期 75 |
| A Uni Width | −100〜100、初期 100 |
| A Uni Span・Uni Rand Start・Uni WT Pos・Uni Warp | Span −100〜100、Rand Start 0〜100 |
| A Rand Phase | 0〜100、初期 100（ボイスごとの位相の乱数） |
デチューンの形（MODE）と RANGE は自動化できない内部のパラメータで、ホストからは変えられない。以下は初期値（Linear・RANGE 2 半音と思われる）での測定。

### 4-2 デチューン（UNI 7、WIDTH 0）
| Detune の位置 | 一番外のずれ | 内側 |
|---|---|---|
| 1.0 | ±200.0 セント | ±133.3・±66.7（等間隔） |
| 0.5（初期） | ±35.4 セント | ±23.6・±11.8 |
| 0.25 | ±6.25 セント | 等間隔 |
→ **一番外 = RANGE（2 半音）× 位置^2.5、内側はセントで等間隔**。UNI 4 は −200・−66.7・+66.7・+200、UNI 8 は 400/7 セントおき（偶数でも端から端を等分）。

### 4-3 BLEND（UNI 7、Detune 1.0、WIDTH 0。UNI 1 の振幅を 0 dB とした各ボイスの大きさ）
| BLEND | 中央 | 脇（6 つとも同じ） | 脇 ÷ 中央 |
|---|---|---|---|
| 0 | −7.4 dB | −34.5 dB | 0.044 |
| 25 | −7.7 dB | −25.7 dB | 0.125 |
| 50 | −8.7 dB | −17.3 dB | 0.371 |
| 75（初期） | −10.6 dB | −12.9 dB | 0.766 |
| 100 | −14.4 dB | −12.0 dB | 1.31 |
→ 中央はおよそ 1 − 0.555·B²、脇はおよそ 0.585 × (0.076 + 0.924·sin²(πB/2))（中央の BLEND 0 の値を 1 とした比）。マニュアルの「75% で全部が同じ」とは少し違い、75% でも中央が約 2.3 dB 大きい。偶数のときは真ん中の 2 つが「中央」の大きさ。

### 4-4 WIDTH（左右）
- WIDTH 100：中央以外のボイスは片側に振り切る。周波数の低い方から **右・左・右・（中央）・左・右・左**（UNI 7）。上半分は下半分の鏡（高さが ±同じボイスは反対の側）。UNI 4 は 右・左・右・左、UNI 8 は 右・左…と交互（偶数では真ん中の 2 つも分かれる）。
- WIDTH 50 では脇のボイスの (R−L)/(R+L) が 0.592。

### 4-5 MADIZER に入れたこと（2026-12-12 夜）
- CRS の範囲を ±48 → ±64 にし、パラメータの刻み（1 半音）を外した（画面は小数 2 桁なのに、パラメータが整数に丸めていた）。
- DET：一番外 = 2 半音 × DET^2.5（前は 1 半音 × DET の直線）。初期値 20% → 50%（35 セント。Serum 2 の初期と同じ）。
- BLEND：4-3 の曲線（前は Vital の式）。全体の大きさは 2 乗和の平方根でそろえる（UNI 1 と同じ大きさ。Serum はボイスが増えると全体が少し下がる）。
- WIDTH：4-4 の順（前は Vital の sharp / flat の交互）。初期値 50% → 100%。
- まだのもの：デチューンの形の Super・Exp・Inv・Random、STACK、SPAN、RANGE を変えること（ホストから測れないので、マニュアルの説明だけで作るかは要望を待つ）。
