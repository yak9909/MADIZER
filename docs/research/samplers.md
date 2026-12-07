# 既存のサンプラー・シンセの構成の調査

MADIZER の設計の参考にするため、既存のサンプラー・シンセがどう部品を分けて、どう階層にしているかを調べた。
「確認済み」は公式マニュアルやレビューで確かめたもの、「記憶」は調査時に一次資料までたどれていないもの。

---

## 1. 階層構造（音をどの単位でまとめるか）

| 製品 | 階層（上 → 下） | FX・モジュレーションを置ける場所 | 出典 |
|---|---|---|---|
| Kontakt | Instrument → Group → Zone | Group Insert FX（**ボイスごと**）、Bus、Instrument Insert FX（**合算後**）、Send FX、Main FX | 確認済み |
| UVI Falcon | Multi → Part → Program → Layer → Keygroup → Oscillator | Keygroup・Layer・Program にそれぞれ FX・モジュレーター・イベント処理（MIDI） | 確認済み（レビュー） |
| HALion | Program → Layer → Zone | Zone の種類が音源方式を決める（Sample / Synth / Grain / Wavetable / Organ / FM / Spectral） | 確認済み |
| SFZ（ファイル形式） | control → global → (master) → group → region | 上の階層の設定は下へ引き継がれ、region が最優先。上の階層はただの「まとめ書き」 | 確認済み |
| Phase Plant | Generators（並列） → Lanes（FX 3 列） | Generator どうしのオーディオレート変調、Lane は直列にも並列にもできる | 確認済み |
| Serum 2 | Oscillator ×3（各 5 モード） → Filter → FX | Warp を 2 つ同時、Spectral モードは別の Osc でマスク・ボコード | 確認済み |
| Pigments | Engine ×2 ＋ Utility Engine | 6 方式（VA / Wavetable / Sample / Granular / Harmonic / Modal） | 確認済み |
| Surge XT | Scene A/B → Osc ×3 → Filter → Scene FX → Global FX | FM の配線をプリセットで選ぶ | 記憶 |

### わかったこと
- **定番は「音源の最小単位（Zone / Region / Keygroup）」を「グループ（Group / Layer）」が束ね、その上に「楽器全体」がある 3 段構造**。
- **FX を置く場所は「ボイスごと」と「合算後」の 2 種類に分かれる**。Kontakt の Group Insert FX はボイスごとで、CPU は重いが、ボイスどうしの相互変調歪みは起きない。prototype.md の「ここにかければ相互変調歪みが起きない」は、この区別そのもの。
- 最近のシンセ（Serum 2、Pigments、HALion）は、**「発音のしかた（方式）」を音源スロットの「モード」として差し替える**形にしている。Wavetable・Sample・Granular・Spectral が同じ枠に入る。

---

## 2. 音を選ぶ仕組み（どのノートでどの素材を鳴らすか）

SFZ の region は「この条件のときに鳴る」という条件の組で選ばれる（記憶。主な opcode）:

| 条件 | opcode の例 | MADIZER での対応 |
|---|---|---|
| 鍵盤の範囲 | `lokey` `hikey` `pitch_keycenter` | 通常サンプラーのキーマップ |
| ベロシティ | `lovel` `hivel` | ベロシティレイヤー |
| キースイッチ | `sw_lokey` `sw_hikey` `sw_last` | 任意のスライスを鳴らす（キースイッチ） |
| MIDI CC | `locc` `hicc` | 任意のスライスを鳴らす（MIDI CC） |
| ラウンドロビン | `seq_length` `seq_position` | **シーケンシャルなスライスサンプラー**（鳴らすたびに次へ） |
| ランダム | `lorand` `hirand` | ランダムなバリエーション |
| 発音のきっかけ | `trigger=attack/release/first/legato` | レガート時だけ別素材、など |

### わかったこと
- **「シーケンシャル」「キースイッチ」「CC」「キーマップ」は、どれも「どの region を鳴らすか」を決める条件の違いにすぎない**。SFZ はこれらを 1 つの仕組みで扱っている。
- Ableton Simpler の Slice モードには、スライス分割の方法が 4 つある（Transient / Beat / Region＝等分 / Manual）。再生のしかたは Trigger（最後まで鳴らす）と Gate（押している間だけ鳴らす）、Mono と Poly を切り替えられる（確認済み）。

---

## 3. 再生方式（素材をどう鳴らすか）

| 製品 | 方式 |
|---|---|
| Kontakt Source Module | Sampler（ピッチとテンポが連動）、Tone Machine（**ピッチとフォルマントを再生速度と別に動かせる**）、Time Machine 1/2/Pro（タイムストレッチ）、Beat Machine（スライスをテンポに合わせる）など（確認済み） |
| Serum 2 | Wavetable / Sample / Multisample（SFZ 読み込み可） / Granular（最大 256 粒） / Spectral（リアルタイムの倍音再合成） |
| Phase Plant | Analog / Noise / Granular / Sampler / Wavetable |
| Pigments | VA / Wavetable / Sample / Granular / Harmonic（加算合成、最大 512 倍音） / Modal |
| HALion 7 | Sample / Synth / Grain / Wavetable / Organ / FM / Spectral（再合成） |
| Harmor | 加算合成（ボイスごとに最大 516 の部分音）。画像やサンプルを読み込んで再合成する IMG セクションがある。画像では、縦が部分音、横が時間、明るさが音量を表す（確認済み） |

### わかったこと
- 「声らしさを残したまま伸ばす」の候補（再合成、ピッチ同期ループ、グラニュラー、PSOLA）は、既存製品では**どれも同じ枠の「再生方式」として並んでいる**。MADIZER でも、素材ごと・グループごとに選べる「再生方式」として 1 か所にまとめられる。

---

## 4. 「鳴らす前の加工」（Precomputed / 事前処理）

- FL Studio の Sampler には Precomputed タブがある（確認済み）。読み込んだサンプルそのものを加工する。古い資料では、Reverse・ステレオ反転・DC 除去・フェード・フィルター・音量の増幅が並び、適用順も決まっている。クロスフェードループもここで作れる。
- 制約: 「Keep on disk（ディスクから読みながら再生）」にすると Precomputed は使えない。**サンプル全体がメモリに載っている必要がある**。
- タイムストレッチには zplane élastique を使っている。

### わかったこと
- 事前処理は「**オフラインで素材を作り直し、その結果をキャッシュする**」仕組みにすると素直に作れる。処理が重くても再生中の負荷にならない。
- 注意点: 事前処理でかけた EQ は、そのあとのピッチ変更と一緒に動く。たとえば 1 kHz を持ち上げてから 1 オクターブ上で鳴らすと、2 kHz が持ち上がって聞こえる。フォルマントをピッチと一緒に動かしたい場合はこれでよいが、固定したい場合は後段（ボイス FX）にかける必要がある。**同じ EQ でも、かける位置で意味が変わる**。

---

## 5. 倍音・スペクトルの操作

| 製品 | 内容 |
|---|---|
| MCharacter（MeldaProduction） | 最初の 32 倍音の音量を個別に操作する。「Harmonic モード」では、オシレーターの形ではなく倍音の構成を操作する（確認済み）。参照音から倍音構成を自動で写し取る機能は、2018 年の時点ではなかった（フォーラムの要望止まり） |
| Vital | Spectral Warp: Formant Scale、Harmonic Stretch、Inharmonic Stretch、Smear、Skew など。高い音でフォルマントがずれないようにするモードもある（確認済み）。FM・RM の変調元に、ほかのオシレーターやサンプルを選べる（記憶） |
| Serum 2 | Spectral モードで、ほかのオシレーターを使ったマスクやボコードができる（確認済み） |
| Harmor | 部分音ごとの音量・ピッチ（subfreq）を画像で操作する。prototype.md の「Image gain pixel scale」はこれ |

### わかったこと
- **「ほかの音源を参照して変調する」（FM・AM・マスク・ボコード・倍音モーフィング）は既存製品にもあり**、どれも「オシレーター（音源スロット）が、ほかのスロットを入力として参照する」という形になっている。

---

## 6. 歌声・セリフ系の先行例（音MAD との相性がよい）

| 仕組み | 内容 |
|---|---|
| UTAU の原音設定（oto.ini） | 素材ごとに、左ブランク（offset）、**子音部＝固定範囲（伸ばさない部分）**、右ブランク（cutoff）、先行発声、オーバーラップを決める。resampler が音素片をピッチと長さに合わせて加工し、wavtool がつなげる（記憶） |
| WORLD（音声分析合成系） | 音声を F0（ピッチ）、スペクトル包絡（≒フォルマント）、非周期性指標（≒息っぽさ・ノイズ成分）の 3 つに分けて、それぞれ別々に加工してから再合成できる。UTAU の resampler にも使われている（記憶） |
| Melodyne | ノートごとに、ピッチの中心、ピッチドリフト（ゆるやかなずれ）、ピッチモジュレーション（ビブラートなど）を分けて補正する（記憶） |
| Kontakt Tone Machine | ピッチとフォルマントを、再生速度と別に動かせる |
| Dreamtonics Vocoflex | 素材を短く区切り、区切りごとのフォルマントを分析して、別の声に移す（確認済み） |

### わかったこと
- prototype.md の「スライス単位で、ループできる位置を探す」は UTAU の「固定範囲＋伸ばす範囲」の考え方に近い。
- 「BREATH っぽいもの」「フォルマント」「ピッチの平滑化」「倍音モーフィング」は、WORLD のように**音声を「ピッチ」「倍音や包絡」「ノイズ成分」に分けておけば、それぞれの成分への操作として整理できる**。

---

## 7. フォルマント処理（2026-12-07 追加）

フォルマントを扱える既存のサンプラー・シンセを、「どの段で処理しているか」「何をパラメータにしているか」で比べた。

| 製品 | 方式 | 山の形（包絡）をいつ求めるか | 処理する段 | パラメータ | 出典 |
|---|---|---|---|---|---|
| Logic Alchemy | 加算合成・スペクトル合成（再合成） | **読み込み時に解析**して、時間で変わるフォルマントフィルターの形として持つ | **合成するとき**。倍音（またはスペクトルの各成分）の音量に、フォルマントフィルターの形をかける | Shift（半音）、KTrack（0〜100%。100% で山がノートと一緒に動く）、Smooth（山の形の変化のなめらかさ）、Size と Center（山の並びを伸縮する）。解析なしでも使える「合成フォルマント」もある | 確認済み（Apple のマニュアル） |
| Harmor | 加算合成（再合成） | 再合成のデータから | 合成するとき | FORM（フォルマントシフト）、Formant mix。**フォルマント保持が効くのは ±600 セントまで**と明記 | 確認済み（Image-Line のマニュアル） |
| HALion（サンプルゾーンの AudioWarp、Solo モード） | タイムストレッチ系（粒の大きさを持つ） | 発音中 | ピッチ変更の処理の中 | Formant Shift、Formant Shift Key Follow（プラスで早回しの声を抑え、マイナスで強める）。モジュレーションの対象にもなる | 確認済み（Steinberg のマニュアル） |
| Ableton Simpler・Sampler（Complex Pro） | タイムストレッチ（ワープ） | 発音中 | ピッチ変更の処理の中 | Formants（どれだけ補正するか）、Envelope（山の形をどれだけ細かく見るか。低い音の素材は大きい値がよい）。とても重く、1 トラックずつ使うよう公式が勧めている | 確認済み（Ableton のマニュアル・ヘルプ） |
| Kontakt（Tone Machine） | 粒（グラニュラー）系 | 発音中 | ピッチ変更の処理の中 | ピッチとフォルマントを、再生速度と別に動かせる | 確認済み（概要のみ。パラメータの詳細は未確認） |
| Bitwig Sampler（Cycles モード） | サンプルから 1 周期ずつ取り出して、弾いた高さで鳴らす（波形テーブルに近い） | ― | 鳴らすとき | 専用のフォルマントのつまみがある（中身は未確認）。ループは波形テーブルの一部をクロスフェードなしで繰り返す | レビューで確認（詳細は未確認） |
| Vital | 波形テーブル | フレームから | 鳴らすとき（スペクトルワープ） | Formant Scale、高い音でフォルマントがずれないようにするモード | 確認済み（§5） |

### わかったこと
- **パラメータの定番は 2 つ**：「山をピッチに追従させる量」（Alchemy の KTrack、HALion の Key Follow、Ableton の Formants、Harmor の保持）と「山をずらす量」（Shift、FORM、Formant Shift）。MADIZER の「保持」と「シフト」はこれと同じ。
- **追加の定番**：山の形のなめらかさ（Alchemy の Smooth、Ableton の Envelope）、山の並びの伸縮（Alchemy の Size・Center、Vital の Formant Scale）。
- **再合成系（Alchemy、Harmor）は、山の形を解析で先に求めておき、鳴らす高さが決まってから倍音の音量にかける**。立ち上がりもループ部分も同じ形でかけるので、声質が途中で変わらない。MADIZER の Q-510 の「後段」はこの考え方。
- タイムストレッチ系（HALion、Ableton、Kontakt）は、ピッチ変更の処理の中で山の形をその場で推定している。Ableton の Complex Pro はとても重い。
- Harmor でも保持が効くのは ±600 セント（半オクターブ）まで。大きくずらすと崩れるのは、どの方式でも避けにくい。

### 出典
- [Alchemy formant filter controls (Apple)](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgsi8353af0b.html)
- [Harmor manual (Image-Line)](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Harmor.htm)
- [HALion AudioWarp Section](https://steinberg.help/halion/v6/en/halion/topics/editing_zones/sound_editor_audiowarp_section_r.html)
- [HALion: Modulating AudioWarp Parameters](https://steinberg.help/halion/v7/en/halion/topics/editing_zones/audiowarp_parameters_modulating_in_modulation_matrix_t.html)
- [Warping in Simpler (Ableton)](https://help.ableton.com/hc/en-us/articles/209072629-Warping-in-Simpler)
- [Keep It Simple (Sound On Sound)](https://www.soundonsound.com/techniques/keep-it-simple)
- [Kontakt Source Module](https://native-instruments.com/ni-tech-manuals/kontakt-manual/en/the-source-module)
- [Bitwig Studio 3 review (Sound On Sound)](https://www.soundonsound.com/reviews/bitwig-studio-3?page=2)
- [Bitwig Sampler](https://bitwig.com/sampler)

---

## 8. 「順番に鳴らす」機能の位置の操作（2026-12-07 追加）

鳴らすたびに次へ進む仕組み（ラウンドロビン、歌詞の自動送り）で、位置をどう操作しているか。

| 製品 | 位置の操作 | 出典 |
|---|---|---|
| HALion（Layer Alternate） | Reset（先頭に戻すキー）、Auto Reset（一定時間で自動的に先頭に戻す）、Previous / Next（前へ・次へのキー）。並び方は順番・ランダム・ランダム（同じものを続けない）など | 確認済み（Steinberg のマニュアル、検索結果の要約） |
| EastWest WordBuilder（合唱音源で歌詞を歌わせる機能） | CC 20 で先頭に戻す（ユーザーの報告）。DAW の再生位置に合わせる機能がある。任意の音節へ飛ぶ方法は、フォーラムで質問が出ているが答えは確認できず | フォーラム、マニュアルの目次 |
| SFZ | `seq_length` と `seq_position` で順番を決めるだけ。位置を外から動かす仕組みはない | 確認済み（sfzformat.com） |

### わかったこと
- 定番は「先頭に戻す」「前へ・次へ」「一定時間で自動的に戻す」まで。**任意の位置へ直接飛べるものは見つからなかった**。WordBuilder の利用者からも、任意の位置へ飛びたいという要望が出ている。
- DAW の途中から再生すると位置がずれる問題は、どの製品にもある。WordBuilder は DAW の再生位置に合わせる機能で対処している。

### 出典
- [HALion Layer Alternate Parameters](https://steinberg.help/halion/v7/en/halion/topics/midi_modules/layer_alternate_parameters_r.html)
- [HALion Layer Alternate: Using Key Switches](https://steinberg.help/halion/v7/en/halion/topics/midi_modules/layer_alternate_using_key_switches_c.html)
- [Technical question regarding EW Hollywood Choirs (VI-Control)](https://vi-control.net/community/threads/technical-question-regarding-ew-hollywood-choirs.130406/)
- [Hollywood Choirs manual (PDF)](https://www.bhphotovideo.com/lit_files/1250771.pdf)
- [Eastwest Choirs/Wordbuilder (Steinberg forum)](https://forums.steinberg.net/t/eastwest-choirs-wordbuilder/148930)
- [sfzformat.com seq_position](https://sfzformat.com/opcodes/seq_position)

---

## 9. Soloist（2026-12-07 追加）

prototype.md の「フォルマント保持 - Soloist」は、zplane 社の **élastique SOLOIST**。REAPER のピッチ変更方式の一覧に「élastique SOLOIST」「élastique 2.1 SOLOIST」として入っている。

- zplane の élastique Tune の SDK の資料によると、SOLOIST は**モノフォニック（単音）の入力専用**の、時間の伸縮とピッチ変更のエンジン。合成には **PSOLA** を使っている。
- MADIZER の再生方式で PSOLA を選んだ（D-043）のと同じ系統。声のような単音の素材に向く。
- élastique は商用ライセンスのライブラリ（使うには zplane との契約が要る）。REAPER の SOLOIST モードでフォルマントを独立して動かせるかは、資料で確認できなかった。

### 出典
- [ReaVoice（CockosWiki。REAPER のピッチ変更方式の一覧）](https://www.cockos.com/wiki/index.php/ReaVoice)
- [élastique Tune SDK documentation（zplane）](https://licensing.zplane.de/uploads/SDK/ELASTIQUE-TUNE/V1/manual/elastique_tune_v1_sdk_documentation.pdf)

---

## 10. 調べきれなかったもの

- **Spinal**（FIND LOOP）: 該当する製品を見つけられなかった。開発元や正式な名前がわかれば調べ直す。
- **Soloist**: §9 で判明（zplane の élastique SOLOIST）。
- Surge XT と Vital の細かい仕様は、マニュアルで確かめ直していない（記憶）。

---

## 出典
- [Kontakt: The Big Picture](https://native-instruments.com/ni-tech-manuals/kontakt-manual/en/kontakt--the-big-picture) / [Signal Processors in Kontakt](https://native-instruments.com/ni-tech-manuals/kontakt-manual/en/signal-processors-in-kontakt) / [The Source Module](https://native-instruments.com/ni-tech-manuals/kontakt-manual/en/the-source-module)
- [UVI Falcon review (Sound On Sound)](https://www.soundonsound.com/reviews/uvi-falcon) / [UVI Falcon 3 review (MusicRadar)](https://www.musicradar.com/reviews/uvi-falcon-3-review)
- [HALion Program Tree Elements](https://steinberg.help/halion/v6/en/halion/topics/program_tree/program_tree_elements_c.html) / [HALion 7 New Features](https://steinberg.help/halion/v7/en/halion/topics/new_features/new_features.html)
- [sfzformat.com Headers](https://sfzformat.com/headers/) / [Intro to SFZ](https://sfzformat.com/tutorials/basics) / [Modular SFZ Instruments](https://sfzformat.com/tutorials/modular_instruments)
- [Phase Plant docs](https://kilohearts.com/docs/phase_plant) / [Phase Plant review (MusicRadar)](https://www.musicradar.com/reviews/kilohearts-phase-plant)
- [Serum 2 What's New (PDF)](https://static.xferrecords.com/Serum%202%20What's%20New.pdf) / [Serum 2 review (MusicRadar)](https://www.musicradar.com/music-tech/plugins/a-copy-of-serum-might-be-the-smartest-investment-any-budding-producer-makes-xfer-serum-2-review)
- [Pigments sound design (Arturia)](https://www.arturia.com/products/analog-classics/pigments/sounddesign) / [Pigments 3 review (Sound On Sound)](https://www.soundonsound.com/reviews/arturia-pigments-3?amp)
- [Harmor manual (Image-Line)](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Harmor.htm) / [Image Synthesis forum thread](https://forum.image-line.com/viewtopic.php?p=992824)
- [FL Studio Sampler Channel Settings](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/chansettings_sampler.htm)
- [MCharacter (KVR forum thread)](https://www.kvraudio.com/forum/viewtopic.php?p=7274146) / [MCharacter (Plugin Boutique)](https://www.pluginboutique.com/products/2263-MCharacter)
- [Vital spectral warp (MusicRadar)](https://www.musicradar.com/news/vital-is-an-eye-catching-spectral-warping-wavetable-synth-plugin-that-you-can-have-for-free) / [Vital (MusicTech)](https://www.musictech.net/news/matt-tytel-vital-free-synth/)
- [Ableton Simpler Slice mode (MusicRadar)](https://musicradar.com/tuition/tech/how-to-chop-beats-with-ableton-simplers-new-slice-mode-632939) / [Keep It Simple (Sound On Sound)](https://www.soundonsound.com/techniques/keep-it-simple)
- [Vocoflex review (Sound On Sound)](https://www.soundonsound.com/reviews/dreamtonics-vocoflex?amp)
