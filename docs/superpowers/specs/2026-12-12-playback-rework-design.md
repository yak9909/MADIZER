# 再生方式の作り直し（2026-12-12 のユーザーの指摘を受けて）

日付：2026-12-12
元：M1〜M7 を見たユーザーの指摘（引き継ぎメモの 2026-12-12 早朝の節）。記憶 `research-before-dsp`：DSP は自作で済ませず、論文・OSS を調べてから作る。
調査（imozuru、原文は `~/research/<話題>/sources/`）：unison-supersaw、formant-shift、formant-preservation、psola、sinusoidal-resynthesis、sampler-display-by-playback、granular-synthesis、time-stretch-oss。
進め方：訊かずに推奨案で作る（記憶 `no-routine-approval-stops`）。下の順に 1 つずつ作ってコミットする。

## 1. 私が決めたこと（出典つき）

### 1-1 ユニゾン：Vital の作りを写す（指摘「UNISON の質が悪い。Serum のようなもの」）
- 出典：`unison-supersaw/sources/vital-synth_oscillator.cpp.md` 610-635（デチューン）、716-734（中央と脇の音量）、866-889（ステレオ）、578-586（ランダム位相）。Serum のマニュアル `serum-manual-pdf.txt` 552-561（Detune・Blend、Blend の既定 75%）、1857-1864（Range の既定 2 半音、Width）。
- デチューン：ボイス i（中央から外へ）の位置 t = (2i + bump) / (n − 1)（偶数なら bump = 1）、セント = t × DETUNE × RANGE。上下を交互に（sharp / flat）。RANGE は 2 半音（Serum の既定）。
- BLEND：n > 2 のとき、中央の大きさ = lerp(1, 0.4, BLEND)、脇の大きさ = lerp(0.6, 0, (1 − BLEND)²)。2 乗和の平方根で割って全体の大きさをそろえる（Vital の kCenterLowAmplitude・kDetunedHighAmplitude）。初期値 75%（Serum）。
- WIDTH（今の SPREAD）：脇のボイスを交互に左右へ振る。0 で全部中央、100% で左右いっぱい（Serum の Width）。
- 開始位置・位相：ノートごと・ボイスごとに乱数（RAND。Szabo `szabo-2010-supersaw.txt` 639-640 はランダム位相を勧める）。
- 残り：Serum の Detune の曲線の式は原文が見つからない（Vital の直線＋powerScale を使い、曲がりは 0）。

### 1-2 CRS：Serum と同じ「刻みのない連続の半音」の数字の欄（指摘「CRS を Serum と完全に同じに」）
- 出典：`sampler-display-by-playback/sources/serum2-manual-root.txt` 1238-1262（OCT・SEM・FIN・CRS。CRS は連続の半音で、モジュレーションの先として使う）。
- 今のつまみをやめ、OCT・SEM・FIN と同じ数字の欄（上下ドラッグ、小数 2 桁）にする。モジュレーションの量は半音で見せる。
- 範囲は ±48 半音のまま（Serum の範囲は原文に無い。確かめられたら直す）。

### 1-3 タイムストレッチ：Signalsmith Stretch（MIT）を Resample に足す（指摘「Resample に TIME STRETCH がない」）
- 出典：`time-stretch-oss/sources/signalsmith-stretch-readme.md`（API・遅延・splitComputation・フォルマント補正 125-139・MIT 156）、`hise-signalsmith-87979.md` 282-286（サンプラーのボイスでの遅延と CPU の山）、`rubberband-readme.md` 28-32（GPL）、`bungee-readme.md` 226（MPL）。
- MIT なので AGPLv3 にそのまま入れられる。Rubber Band R3 は質は高いが GPL・重い。Bungee は候補として残す。
- Resample に STRETCH（オン・オフ）を置く。オンのとき、高さはキーで変え、長さは SPEED で決める（伸び縮みの印も効く）。フォルマントは `setFormantFactor`・`compensatePitch` で KEEP・SHIFT を効かせる（指摘「フォルマントが機能しない」：今は Resample でフォルマントのつまみが効かない）。
- ボイスごとに 1 つ持ち、鳴らし始めに `seek` で先読みする。重さは測って 09・05 に書く（ボイス数の上限を決める）。

### 1-4 PSOLA：Praat の TD-PSOLA の形に作り直す（指摘「ピッチを変えるとガラガラ」）
- 出典：`psola/sources/praat-sound-to-pitch-ppd.md` 215-489（Praat の TD-PSOLA。窓はハンで幅は元の周期を超えない、目標のパルスごとに一番近い元のパルスを選ぶ、無声は乱数の周期）、`longster-2003-thesis.txt` 2338-2425（マークの揺れ 0.5〜1% で粗さが出る、窓が長すぎると残響）、`kortekaas-1997-eurospeech.txt` 203-205、`charpentier-1989-eurospeech.txt` 348-351（マークは声門閉鎖の位置）。
- 直すこと：①周期の位置（マーク）を一定にそろえる（波形の山に合わせ、隣との間隔の揺れを抑える）。②粒の窓を「左右それぞれ元の周期の幅」のハンにする（今は 2 周期の窓を伸縮）。③目標のパルスごとに一番近い元のパルスを選ぶ。④無声は 8〜12 ms の乱数の間隔。
- フォルマント：粒を伸縮して動かす（Praat の Change gender と同じ考え方。`formant-shift/sources/praat-change-gender.md` 43）。

### 1-5 グラニュラー：Wavetable 以外の全方式で使える GRAIN（指摘「グラニュラーが実装されていない」。prototype.md）
- 出典：`granular-synthesis/sources/bencina-2006-implementing-realtime-granular.txt` 97-106・154・527-531・543-554（粒のプール、間隔 `-log(random)/D`、同時の粒の上限）、`beads-granular_player.h.md` 121-139（√粒数で割る、新しい粒のとき古い粒を素早く終える）、`raw-clouds-granular-sample-player.md` 75-105、`henke-granulator3.md` 142-170（長さを変えるとき今の粒を終えてから）、`bencina` 349-360（10〜15 ms より短い粒は窓の形が歪みになる）。
- LAYER に GRAIN（オン・オフ）と SIZE（ms）・DENSITY（粒/秒）・SPRAY（位置のばらつき ms）・JITTER（高さのばらつき セント）・PAN（左右のばらつき）・SYNC（同期・非同期）。
- 粒は素材の「今の再生位置（＋SPRAY）」から始まり、方式ごとに読む：Resample は高さの倍率で読む、PSOLA は周期の位置に合わせた粒（ピッチ同期）、Resynth は粒の位置の解析から 1 周期の波形を作って鳴らす。ボイスごとに最大 32 粒。

### 1-6 Wavetable：位置は START で決める（指摘「なぜ START ではなく FRAME か」）
- 出典：`sampler-display-by-playback/sources/serum2-manual-root.txt` 1816-1823（Serum は WT POS をフレーム番号で）、10595-10606（波形テーブルはサンプラーのようには振る舞わない）、`vital-graintable-forum.md` 16-32（Vital の利用者は LFO で位置を動かして擬似的にサンプラーにしている）。
- 素材から作った波形テーブル（WAVE が Sample）は、フレームが素材の時間の順に並んでいる。そこで、位置はスライスの START（開始位置のカーソル）で決める。FRAME のつまみはやめる（パラメータはモジュレーションで位置を動かす先として残す：WT POS）。
- 内蔵波形は 1 フレームなので位置はない。

### 1-7 SAMPLE の見せ方を再生方式で変える（指摘「PLAYBACK 方式で SAMPLE の見え方は変わるはず」）
- 出典：`sampler-display-by-playback/sources/serum2-manual-root.txt` 2854・3566-3570（サンプルの開始・終了、グラニュラーの X|Y の点）、`kilohearts-phase-plant-docs.md` 106（鳴っている粒を全部描く）、`henke-granulator3.md` 26（粒の開始位置・再生位置・大きさを波形の上に）、`harmor-manual.md` 971・1138（縦が周波数、1 行が 1 パーシャル）、`camci-2018-graintrain.txt` 87-135（グラニュラーの UI の分類）。
- Resample：今の波形・スライス・ループ。STRETCH がオンなら伸び縮みの印を前に出す。
- PSOLA：波形に周期の位置（マーク）の細い線と、ピッチの線を重ねる。
- Resynth：倍音の表示（縦が周波数、横が時間、倍音の線の明るさが大きさ。Harmor と同じ向き）。
- Wavetable：フレームの区切りを波形に重ね、START のフレームの 1 周期を右上に小さく出す。
- GRAIN がオン：鳴っている粒を波形の上に描き（位置と大きさ）、SPRAY の範囲を帯で出す。
- 作ったもの（2026-12-12、`WaveformView::PlaybackOverlay`、エディタの `updatePlaybackOverlay` が 50 ms ごとに決める）：PSOLA の周期の位置（間が 3 px より狭いところは描かない）とピッチの線（50〜1000 Hz を対数で）、Wavetable（素材から）のフレームの区切りの点線と数、GRAIN の START のまわりの SPRAY の帯。右上に方式の名前。
- まだのもの（報告の案）：Resynth の倍音の表示、鳴っている粒を毎回描く表示（プロセッサから粒の位置を送る仕組みが要る）、STRETCH のときに伸び縮みの印を前に出す、Wavetable の START のフレームの 1 周期を右上に小さく出す。

## 2. 作る順
1. ユニゾン（1-1）。2. CRS（1-2）。3. Wavetable の START（1-6）。4. タイムストレッチとフォルマント（1-3）。5. PSOLA（1-4）。6. グラニュラー（1-5）。7. SAMPLE の見せ方（1-7）。
それぞれテストを足し、Release で全部通してコミットし、引き継ぎメモを直す。CPU は `measure playback methods` で測って 09 §3.6.1 の表に足す。

## 3. ほかの案（報告で並べる）
- タイムストレッチを Rubber Band R3（GPL、質が高い・重い）や Bungee（MPL）にする。
- フォルマントを全方式で、包絡（ケプストラム）を掛け直す周波数領域の形にそろえる（Rubber Band・`formant-shift/sources/rubberband-r2-formant-cpp.md` 1463-1545）。
- PSOLA をやめ、WORLD の合成（`psola/sources/morise-world-ieice-2016.txt` 154-157）にする。
- 再合成に残差（ノイズ）を足す（SMS・HNM。`sinusoidal-resynthesis/sources/serra-1997-sinusoids-plus-noise.txt` 28-32）。
