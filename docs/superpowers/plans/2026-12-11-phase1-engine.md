# 段階 1：エンジンを画面の見本につなぐ 実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 音声ファイルを読み込み、見本の画面のつまみ（LAYER のピッチ・VOL・PAN、ENV、見出しの VOL、VOICES、PITCH ホイール）で鳴らし方を変えられる VST3・CLAP・Standalone を作る。

**Architecture:** 音を作る部分は `src/core/`（JUCE の `juce_audio_basics`・`juce_audio_formats` だけを使う）。プロセッサは APVTS にパラメータを持ち、毎ブロックの先頭でエンジンに渡す。画面は見本の部品のまま、音に効く部品だけを APVTS につなぐ（D-080）。

**Tech Stack:** C++20、JUCE 8、clap-juce-extensions、Catch2 v3、MSVC。ビルドは `.superpowers/sdd/2026-12-07-phase1-minimal-sampler/build.ps1`。

**Spec:** `docs/superpowers/specs/2026-12-11-phase1-engine-design.md`。音の部分の細部は `docs/superpowers/plans/2026-12-07-phase1-minimal-sampler.md` の Task 2〜6（インターフェースとテストをそのまま使う）。

## Global Constraints

- 段階 1 の計画の Global Constraints のとおり（C++20、MSVC、VST3 ＋ CLAP、D-016 のキーボード、パラメータの ID は英小文字）。
- オーディオスレッドではメモリの確保・解放をしない。ロックは設計書 §3-6 の例外だけ。
- パラメータの範囲・刻み・skew は画面のつまみと同じ（設計書 §3-2・§3-7）。
- テストで `MadizerAudioProcessor` を作るテストケースの先頭に `juce::ScopedJuceInitialiser_GUI juceInit;`（既存のテストのやり方に合わせる）。
- 既存のテスト 145 件は通ったままにする。PNG の見た目（`[snapshot]`）が変わらないこと。
- ビルドは Release で確かめる（Debug でプラグインを 3 つ並べてリンクすると PDB が壊れる）。テストだけなら Debug の `madizer_tests` でよい。

## Review Focus

1. **画面を閉じていた間に変わったパラメータ**（自動化・`setStateInformation`）：画面を開いても、古い写しで上書きされない。→ Task 6 のテスト。
2. **44.1 kHz の素材を 48 kHz で鳴らす**：同じ高さに聞こえる。→ Task 4 のテスト（段階 1 の計画 Task 6 のまま）。
3. **鳴っている途中で別の素材を読み込む**：落ちない。オーディオスレッドで素材が解放されない。→ Task 1・Task 4 のテスト。
4. **A/B の選んでいない組**：画面を閉じて開いても、保存して開き直しても残る。→ Task 6 のテスト。
5. **素材のファイルがなくなったプロジェクト**：開いても落ちず、無音で、画面は見本の波形のまま。→ Task 5 のテスト。

---

## ファイル構成

```
src/core/Material.h, MaterialPool.h/.cpp, AudioFileLoader.h/.cpp   素材（段階 1 の計画 Task 2）
src/core/Pitch.h/.cpp                                              ピッチ（Task 3）
src/core/Adsr.h/.cpp                                               ENV 1。区間のカーブつき
src/core/SamplerVoice.h/.cpp                                       ボイス。音量と PAN
src/core/Engine.h/.cpp                                             MIDI とボイス、マスター
src/plugin/Parameters.h/.cpp                                       パラメータの ID・範囲
src/plugin/PluginProcessor.h/.cpp                                  APVTS、素材、状態の保存、画面の写し
src/plugin/ParamBridge.h/.cpp                                      画面の部品と APVTS のつなぎ
src/plugin/PluginEditor.h/.cpp                                     つなぎを作る順番、写しの出し入れ
tests/MaterialPoolTests.cpp, PitchTests.cpp, AdsrTests.cpp, SamplerVoiceTests.cpp, EngineTests.cpp, ProcessorTests.cpp, TestHelpers.h
```

---

### Task 1: 素材・読み込み・ピッチ

段階 1 の計画の Task 2・Task 3 をそのまま作る（インターフェース、テスト、`collectGarbage` の決まり）。

- [ ] Step 1：`tests/MaterialPoolTests.cpp`・`tests/PitchTests.cpp` に段階 1 の計画のテスト 9 件を書く。CMake に `src/core/*.cpp` と新しいテストを足す。
- [ ] Step 2：ビルドが失敗することを確かめる。
- [ ] Step 3：`MaterialPool`・`loadAudioFile`・`computeSemitoneOffset`・`playbackRatio`・`normalizePitchWheel` を実装する。
- [ ] Step 4：9 件が通る。
- [ ] Step 5：Commit（`feat(core): 素材プール・読み込み・ピッチの計算`）

### Task 2: ENV 1（カーブつき）

段階 1 の計画の Task 4 に、区間のカーブを足す。

**Interfaces（Produces）:**
```cpp
struct AdsrSettings {
    float attackSec = 0.012f, decaySec = 0.32f, sustainLevel = 0.72f, releaseSec = 0.18f;
    float attackCurve = 0.0f, decayCurve = 0.0f, releaseCurve = 0.0f;   // D-077。-10〜10
};
float adsrCurve(float t, float power);   // (e^(p t) - 1) / (e^p - 1)、|p| < 1e-4 なら t。LfoShape::curve と同じ
```
各区間は「区間の始まりの値 + (終わりの値 − 始まりの値) × adsrCurve(進み具合, カーブ)」。Release は noteOff のときの値から 0 へ。Attack は今の値から 1 へ。

- [ ] Step 1：段階 1 の計画の 3 件（カーブ 0 で直線）に、次を足す。
```cpp
TEST_CASE("attack curve bends the segment like the GUI") {
    // sr 1000、attack 0.01 s、attackCurve 4 → 5 サンプル目の値 == adsrCurve(0.5f, 4.0f)（直線の 0.5 より小さい）
}
TEST_CASE("adsrCurve matches LfoShape::curve") {
    // t = 0.3, p = -6 → madizer::adsrCurve と madizer::gui::LfoShape::curve が 1e-5 まで等しい
}
```
- [ ] Step 2〜4：失敗を確かめる → 実装 → 5 件が通る。
- [ ] Step 5：Commit（`feat(core): ENV 1 の ADSR（区間のカーブつき）`）

### Task 3: ボイス

段階 1 の計画の Task 5 に、音量と PAN を足す。

**Interfaces（Produces）:** 段階 1 の計画の `SamplerVoice` に次を足す。
```cpp
void setGain(float linearLeft, float linearRight);   // レイヤーの VOL と PAN から決めた左右の倍率。ブロックの中でなめらかに変える
```
左右の倍率は Engine が決める：`g = dB→倍率(vol)`、`p = pan / 100`、左 `g × cos((p + 1) π / 4)`、右 `g × sin((p + 1) π / 4)` を √2 倍（中央で 1）。

- [ ] Step 1：段階 1 の計画の 7 件に「左右の倍率で出力が変わる」（setGain(1, 0) で右が 0）を足す。
- [ ] Step 2〜4：失敗を確かめる → 実装 → 8 件が通る。
- [ ] Step 5：Commit（`feat(core): リサンプル再生のボイス`）

### Task 4: エンジン

段階 1 の計画の Task 6 に、レイヤーの音量・PAN とマスターを足す。

**Interfaces（Produces）:** 段階 1 の計画の `Engine` に次を足す。
```cpp
struct LayerMix { float volumeDb = 0.0f, pan = 0.0f; };   // pan -100〜100
void setLayerMix(const LayerMix& mix);    // オーディオスレッドから。鳴っているボイスにも効く
void setMasterGainDb(float db);           // 同上。ブロックの中でなめらかに（juce::SmoothedValue、20 ms）
```
- [ ] Step 1：段階 1 の計画の 8 件に次を足す。
```cpp
TEST_CASE("master gain of -6 dB halves the output") { /* 最大値の比が 0.501 ± 0.01 */ }
TEST_CASE("pan fully left silences the right channel") { /* pan -100 → 右の最大値 < 1e-6 */ }
```
- [ ] Step 2〜4：失敗を確かめる → 実装 → 10 件が通る。
- [ ] Step 5：Commit（`feat(core): MIDI とボイスの割り当て、レイヤーの音量・PAN、マスター`）

### Task 5: パラメータとプロセッサ

**Files:** Create `src/plugin/Parameters.h/.cpp`。Modify `src/plugin/PluginProcessor.h/.cpp`。Test `tests/ProcessorTests.cpp`。

**Interfaces（Produces）:**
```cpp
namespace madizer::params {
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
inline constexpr std::array<int, 7> voiceChoices { 1, 2, 4, 8, 16, 32, 64 };
}
class MadizerAudioProcessor {
public:
    juce::AudioProcessorValueTreeState& getState();
    bool loadMaterialFile(const juce::File& file);   // メッセージスレッド
    juce::File getMaterialFile() const;
    std::vector<float> getMaterialPeaks(int bins) const;   // 各区間の絶対値の最大（0〜1）。素材がなければ空
    juce::MidiKeyboardState& getKeyboardState();
    void postGuiMidi(const juce::MidiMessage& m);   // 画面の PITCH ホイール。MidiMessageCollector に入れる
    // 画面の見本の中身の写し（D-080）。メッセージスレッドから
    juce::var getEditorSnapshot() const;
    void setEditorSnapshot(const juce::var& snapshot);
    std::function<void()> onSnapshotRestored;   // setStateInformation で写しが変わったら、メッセージスレッドで呼ぶ（開いている画面が戻す）
};
```
パラメータの ID・範囲・初期値は設計書 §3-2 の表。`attack`・`decay`・`release` は ms で skew は中点 500。`oct`・`sem` は刻み 1、`fin`・`crs` は刻み 1（つまみの小数 0 桁に合わせる）、`vol`・`master` は刻み 0.1、`sustain` は 0.01、カーブは連続。`voices` は `AudioParameterChoice`（"1 V"〜"64 V"、初期値 "16 V"）、`bendup`・`benddown` は整数 0〜48。
状態：APVTS の ValueTree に属性 `materialPath` と `editorState`（写しの JSON の文字列）を足して XML で保存。
processBlock：GUI の MIDI（collector と keyboardState）を混ぜ、パラメータをエンジンに渡して `engine.process`。

- [ ] Step 1：テストを書く。段階 1 の計画の Task 7 の 4 件（パラメータの数は 18 個にする）に次を足す。
```cpp
TEST_CASE("editor snapshot survives a state round trip") { /* setEditorSnapshot({x:1}) → 保存 → 新しいプロセッサで戻す → x == 1 */ }
TEST_CASE("material peaks follow the loaded file") { /* 前半 0、後半 0.5 の WAV → getMaterialPeaks(4) == {0, 0, 0.5, 0.5}（誤差 1e-3） */ }
TEST_CASE("gui pitch wheel bends sounding notes") { /* ノートオン → postGuiMidi(pitchWheel 16383) → 周波数が上がる */ }
```
- [ ] Step 2〜4：失敗を確かめる → 実装 → 通る。
- [ ] Step 5：Commit（`feat(plugin): パラメータ、素材の読み込み、状態の保存`）

### Task 6: 画面のつなぎ

**Files:** Create `src/plugin/ParamBridge.h/.cpp`。Modify `PluginEditor.h/.cpp`、`gui/MainPanels.h/.cpp`（ENV のセットの出し入れ、波形の素材、ファイルの読み込み）、`gui/Chrome.h/.cpp`（BottomBar の部品を外から触れるように）、`gui/SampleModel.h`（`peaks` と `sourceName` を持つ。A/B には入れない）、`gui/PrePanels.*`（ANALYSIS が `model.peaks` を描く）。Test `tests/GuiTests.cpp`。

**Interfaces（Produces）:**
```cpp
// MainPanels.h
class EnvPanel { public:
    envscale::Adsr getSet(int index) const;
    void setSet(int index, const envscale::Adsr& e);   // 表示中ならつまみとグラフも直す
};
class WaveformView : public Panel, public juce::FileDragAndDropTarget {
    std::function<void(const juce::File&)> onFileChosen;   // 落とした・選んだファイル
};
class LayerPanel { public: Knob& knob(const juce::String& id); };   // "oct" "sem" "fin" "crs" "vol" "pan"
// MainPage：getEnvPanel()、getWaveform()、getLayerPanel()。BottomBar：getVoices()、getPitchWheel()
// ParamBridge.h
class ParamBridge : private juce::Timer {   // 30 Hz で ENV の画面に出ているセット と APVTS を見比べ、変わった側からもう一方へ写す
public:
    ParamBridge(juce::AudioProcessorValueTreeState&, EnvPanel&);
    void pullFromParameters();   // 画面を開いたとき：APVTS の値で画面に出ているセット を直す
};
```
エディタのコンストラクタの順番：部品を作る → `applyState(写しの今の組)`・A/B の組を戻す → つまみと VOICES のつなぎ（`SliderParameterAttachment`・`ComboBoxParameterAttachment`）を作る → `bridge.pullFromParameters()` → 素材があれば波形を出す。つまみの値の文字は `Knob` の書式のまま（`textFromValue` をつなぎのあとで付け直す）。
写しの更新：エディタの Timer（1 秒）で `captureState()` と A/B の組を集め、前と違えば `setEditorSnapshot`。デストラクタでも。`onSnapshotRestored` で写しを画面に戻し、もう一度 `pullFromParameters()`。

- [ ] Step 1：テストを書く。
```cpp
TEST_CASE("knobs drive parameters") { /* LAYER の OCT を 2 に → apvts の oct == 2。見出しの VOL を -6 に → master == -6 */ }
TEST_CASE("parameter changes while the editor is closed are kept when it opens") {
    /* 画面を開いて閉じ（写しができる）→ oct = 3 を APVTS で設定 → 画面を開く → OCT のつまみ == 3、APVTS の oct == 3 */ }
TEST_CASE("env set 0 follows parameters both ways") { /* attack を 100 ms に → タイマーを 1 回進める（bridge の timerCallback を呼ぶ）→ ENV のつまみ == 100。逆も */ }
TEST_CASE("inactive A/B slot survives closing the editor") { /* A で OCT 1、B に切り替えて OCT 2、閉じて開く → A に切り替えると OCT 1 */ }
TEST_CASE("knob text keeps the knob format") { /* VOL のつまみの値の文字が "0.0 dB" のまま */ }
```
- [ ] Step 2〜4：失敗を確かめる → 実装 → 新しい 5 件と既存の 145 件が通る。`[snapshot]` の PNG を見て、見た目が変わっていないこと。
- [ ] Step 5：Commit（`feat(plugin): 見本の画面のつまみをパラメータにつなぐ`）

### Task 7: ビルドと文書

- [ ] Step 1：Release で `MADIZER_VST3, MADIZER_CLAP, MADIZER_Standalone, madizer_tests` をビルドし、全テストを走らせる。
- [ ] Step 2：10 の §3.3 の下に「段階 1 の DAW での確かめ（ユーザーが行う）」の表の枠を作る。ロードマップの段階 1 の行に、この計画を足す。
- [ ] Step 3：Commit（`docs: 段階 1 のエンジンの計画と確かめの表`）
