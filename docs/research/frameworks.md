# プラグイン形式・フレームワーク・ライブラリの調査（Q-007 の相談用）

2026-12-07 に調べた。「確認済み」は公式やそれに近い資料で確かめたもの、「記憶」は一次資料までたどれていないもの。

---

## 1. プラグイン形式

| 形式 | 状況 | MADIZER との関係 | 出典 |
|---|---|---|---|
| VST2 | Steinberg が新しい開発者への SDK のライセンス提供をやめている（2018 年ごろから） | 新しく作るのは難しい。候補から外す | 記憶 |
| VST3 | **2025 年 10 月の 3.8.0 から MIT ライセンス**。商用でも自由に使える。以前の GPLv3 と独自ライセンスの 2 択は終わった | ノートごとの外部制御として Note Expression がある | 確認済み |
| CLAP | オープンな形式（MIT） | ポリフォニックモジュレーション（DAW からノートごとにパラメータを動かす）がある。**REAPER と FL Studio（2024 から。最初は「暫定的な対応」と書かれていた）が対応** | 確認済み（FL Studio） |
| AU | macOS 専用 | Mac でも出すなら必要 | ― |

---

## 2. フレームワーク

| フレームワーク | 言語 | 出せる形式 | ライセンス | 特徴 | 出典 |
|---|---|---|---|---|---|
| JUCE 8 | C++ | VST3、AU、ほか。CLAP は非公式の clap-juce-extensions で対応（JUCE 6〜8 向け）。公式の CLAP 対応は JUCE 9 で予定（2024 年のロードマップ。出たかは未確認） | **AGPLv3 と商用ライセンスの 2 本立て**。無料で使うなら AGPLv3（プラグインも AGPLv3 で公開する）か、無料の Starter（年間の収入 2 万ドルまで。収入には寄付や広告も含む）。Indie は 30 万ドルまで、Pro は上限なし | いちばん使われている。資料・例が多い。GUI も含む。キーボード入力の問題（10）はフォーラムに報告が多い | 確認済み |
| iPlug2 | C++ | VST3、AU、ほか | 緩いライセンス（記憶） | JUCE より小さい | 記憶 |
| DPF | C++ | VST2（自前の実装）、VST3、CLAP、LV2 | ISC（記憶） | 軽い。Linux 系で多く使われる | 記憶 |
| nih-plug / nice-plug | Rust | VST3、CLAP。AU は出せない（clap-wrapper という別の道具で CLAP から作る方法はある） | ISC（記憶） | **CLAP のポリフォニックモジュレーションに対応**。元の nih-plug はメンテナンスだけの状態になり、コミュニティの nice-plug が後を継いでいる。**macOS での確認は少ない**と資料にある。GUI は egui・iced（公式の対応）、Vizia（他者の対応） | 確認済み |
| truce | Rust | CLAP、VST3、LV2、AU v2・v3、AAX | 未確認 | Rust で AU まで出せる。新しい | 確認済み（README） |

---

## 3. 音声処理のライブラリ（再生方式・解析に関係）

| ライブラリ | 用途 | ライセンス | 出典 |
|---|---|---|---|
| zplane élastique（SOLOIST など） | タイムストレッチ・ピッチ変更。SOLOIST は単音向けで PSOLA を使う | 商用（契約が要る） | 確認済み（research/samplers.md §9） |
| Rubber Band | タイムストレッチ・ピッチ変更 | GPL か商用ライセンス。GPL で使うとプラグインも GPL で公開する必要がある | 確認済み |
| Signalsmith Stretch | タイムストレッチ・ピッチ変更 | MIT | 確認済み |
| WORLD | 声の分析合成（ピッチ、スペクトル包絡、非周期性）。C++ | 修正 BSD。特許なしと作者が明記 | 確認済み |

**オープンソースで無料配布する場合（D-050）**：
- élastique は商用のクローズドなライブラリなので使えない。
- Rubber Band は GPL なので、プラグインを GPL 系（GPLv3 や AGPLv3）で公開すれば使える。
- Signalsmith Stretch（MIT）と WORLD（修正 BSD）は、どのライセンスで公開しても使える。

---

## 4. 出典
- [VST 3 License（Steinberg 開発者ポータル）](https://steinbergmedia.github.io/vst3_dev_portal/pages/VST+3+Licensing/VST3+License)
- [VST 3.8.0（Steinberg 開発者ポータル）](https://steinbergmedia.github.io/vst3_dev_portal/pages/Versions/Version+3.8.0.html)
- [VST 3 Now Available Under MIT License（Sonicstate）](https://sonicstate.com/amped/2025/10/30/vst-3-now-available-under-mit-license/)
- [FL Studio Plugin Standards](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins_supported.htm)
- [FL Studio 2024 What's New](https://www.image-line.com/fl-studio-news/fl-studio-2024-whats-new/)
- [FL Studio 2024.1](https://www.image-line.com/fl-studio-news/history/fl-studio-2024-1)
- [JUCE 8 EULA の変更（JUCE フォーラム）](https://forum.juce.com/t/amendments-to-the-juce-end-user-licence-agreement-for-juce-8/61265)
- [nih-plug（GitHub）](https://github.com/robbert-vdh/nih-plug)
- [nice-plug（docs.rs）](https://docs.rs/crate/nice-plug/0.3.0)
- [Rubber Band License](https://breakfastquay.com/rubberband/license.html)
- [Signalsmith Stretch（Qt の帰属表示）](https://doc.qt.io/qt-6.9/qtmultimedia-attribution-signalsmith-stretch.html)
- [JUCE README（AGPLv3 と商用の 2 本立て）](https://raw.githubusercontent.com/juce-framework/JUCE/d60b7a78030661574a615b586d9325ba7a7fa7dd/README.md)
- [JUCE Roadmap Update Q3 2024（JUCE 9 で CLAP 対応予定）](https://juce.com/?p=1627)
- [clap-juce-extensions](https://git.tdem.in/free-audio/clap-juce-extensions)
- [WORLD（GitHub）](https://github.com/mmorise/World)
- [WORLD FAQ](https://www.isc.meiji.ac.jp/~mmorise/world/english/faq.html)
- [rust-clap-first-example（clap-wrapper で VST3・AU を作る例）](https://github.com/CrushedPixel/rust-clap-first-example)
- [truce](https://github.com/Boscop/truce)
