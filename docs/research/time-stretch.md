# 選んだ範囲を伸び縮みさせる操作の調査（2026-12-09）

> 設計書ではない。2026-12-09 朝のユーザーの要望「MAIN の SAMPLE で、選択した範囲を伸縮させたい。選択範囲を決めた状態でコンテキストメニューからあれこれする感じ。REAPER のストレッチマーカーのように」の判断材料。
> 出典は各節の末尾。公式の資料で確かめられなかったものは「（解説・記憶）」と書く。

## 1. まとめ

| ソフト | 伸ばす単位 | 置き方 | 伸ばす操作 | 特徴 |
|---|---|---|---|---|
| REAPER | アイテムの中の区間（ストレッチマーカーの間） | 編集カーソルの位置に Shift+W、Ctrl+Alt+クリック、メニュー「Add stretch marker」 | マーカーを左右にドラッグ：片側が伸び、反対側が縮む（全体の長さは変わらない）。Ctrl+ドラッグで中身だけ滑らせる。Shift+Alt で周りのマーカーも動かす。Alt+クリックで消す | 範囲（タイムセレクション）の中のマーカーをまとめて消すアクションがある。区間ごとの速さ（rate）を直接いじるモードもある |
| Ableton Live | クリップの中の区間（Warp マーカーの間） | 読み込み時に音の立ち上がり（トランジェント）を探して候補の印を出す。候補をドラッグすると Warp マーカーになる。ダブルクリックで足す | マーカーをドラッグ：両側の区間が伸び縮みする | 伸ばし方（Warp モード）をクリップごとに選ぶ：Beats・Tones（声・単音の楽器向け）・Texture・Re-Pitch（再生速度を変える＝リサンプル）・Complex・Complex Pro |
| Cubase（AudioWarp） | イベントの中の区間（Warp マーカー） | ヒットポイント（立ち上がり）から一括で作る、Free Warp でクリックして足す | マーカーをドラッグ。言葉の頭と終わりにマーカーを置くと、言葉の長さを変えられる | 声の言葉の長さの調整によく使われる（解説） |
| Logic Pro（Flex Time） | リージョンの中の区間（Flex マーカー） | 波形の上をクリックして足す。立ち上がりの候補（トランジェント）も出る | マーカーをドラッグ：前後のマーカー（なければリージョンの端）までの音が伸び縮みする。Option ＋ドラッグでマーカーだけ動かす | 伸ばし方を選ぶ（Flex モード）。Monophonic は単音の声・楽器向け、Slicing は切って並べ直すだけ（伸ばさない） |
| FL Studio（Edison） | 選んだ範囲 | 波形をドラッグして範囲を選ぶ | 範囲を選んで Time stretch / Pitch shift の窓（Alt+T）を開き、長さ・ピッチ・フォルマントを別々に決めて「Accept」で置き換える | **選んでからメニューで処理する形**（ユーザーの言う「選択範囲を決めた状態でコンテキストメニューから」に一番近い）。結果は元の範囲を置き換える（壊す編集） |
| FL Studio（NewTime） | Warp マーカーの間 | Shift+クリックかダブルクリックで足す | マーカーをドラッグ：両側の音が伸び縮みする | Edison・Slicex の区切りの印と同じ見た目 |
| Melodyne | 音符（1 つの音のかたまり） | 自動で音符に分ける | 音符の右端・左端をドラッグして長さを変える。隣の音符の長さを自動で合わせる | 立ち上がり（アタック）を音の始まりとして扱う。アタックの速さを別に変える道具がある |
| UTAU 系の歌声合成（記憶） | 1 つの音（原音設定の区間） | 原音設定で「固定範囲（子音）」と「伸ばしてよい範囲（母音）」を決めておく | 音符の長さに合わせ、固定範囲はそのまま、母音の範囲だけを伸ばす（またはループする）。子音速度で固定範囲の長さも変えられる | **声らしさを保つ工夫**：子音を伸ばさない。音MAD の「セリフを歌わせる」と同じ悩み |

## 2. わかったこと（MADIZER に効くこと）
- 伸ばす操作の主流は「マーカー（印）を置き、印の間の区間をドラッグで伸び縮みさせる」（REAPER・Ableton・Cubase・Logic・NewTime）。「範囲を選んでメニューで倍率を決める」は Edison の形。
- 両方を合わせると、ユーザーの言う形になる：**範囲を選ぶ → 右クリック → 倍率を選ぶ（範囲の両端にマーカーができる）→ あとからマーカーをドラッグして細かく直す**。
- 伸ばし方（方式）は、どのソフトも選べるようにしている。声には「単音向け」（Ableton の Tones、Logic の Monophonic）、昔のサンプラーの音なら「再生速度を変える」（Re-Pitch）。MADIZER では再生方式（05。D-043 でタイムストレッチは後回し）とつながる。
- 声では、子音（立ち上がり）を伸ばさず母音だけ伸ばすと自然になる（UTAU の固定範囲、Melodyne のアタック、Ableton の Complex Pro のトランジェントの扱い）。

## 3. 出典
- REAPER：[Sound On Sound「Stretch Time」](https://www.soundonsound.com/techniques/stretch-time)、[Stretch markers in Reaper（個人のノート）](https://publish.obsidian.md/arendleejessurun/Atlas/Music+production/Reaper/Stretch+markers+in+Reaper)、[How to stretch audio in REAPER（Envato Tuts+）](https://music.tutsplus.com/how-to-stretch-audio-in-reaper--cms-107670t)
- Ableton Live：[Live 12 マニュアル 9 章 Audio Clips, Tempo, and Warping](https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping)、[Sound On Sound「Warping 101」](https://www.soundonsound.com/techniques/warping-101-ableton-live?amp)
- Cubase：[Steinberg「Creating Warp Markers」](https://steinberg.help/nuendo/v12/en/cubase_nuendo/topics/sample_editor_hitpoints/sample_editor_hitpoints_warp_markers_creating_t.html)、[Sound On Sound「Cubase vocal timing correction」](https://www.soundonsound.com/techniques/cubase-vocal-timing-correction)
- Logic Pro：[Apple「Time stretch using flex markers」](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcpdca9f4c5.html)、[Apple「Flex Time and Pitch overview」](https://help.apple.com/logicpro/mac/10.4/en.lproj/lgcp15968647.html)
- FL Studio：[Edison の Time stretch / Pitch shift](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/editortool_stretch.htm)、[NewTime](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Newtime.htm)
- Melodyne：[Celemony「Timing Tool」](https://helpcenter.celemony.com/M5/doc/melodyneStudio5/en/M5tour_ToolTiming_2?env=logic)
- UTAU：公式の資料は見ていない（私の記憶）。
