# 段階 2：解析と切り取り窓 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 読み込み時の切り取り窓（D-009・D-048）と、素材の解析（ピッチ・有声無声・音量・発音の頭・周期の位置・スペクトル包絡、リージョンの代表ピッチとループ候補）を作り、見本の画面のループ候補と ANALYSIS のピッチに出す。

**Architecture:** 解析は `src/core/` の同期の純粋な関数（止める印を受け取る）。プロセッサが裏のスレッド 1 本（`AnalysisWorker`）で走らせ、結果を `callAsync` でメッセージスレッドに渡して入れ替える。切り取り窓はエディタの上に重ねる部品。

**Tech Stack:** C++20、JUCE 8、WORLD（Harvest・CheapTrick。サブモジュール）、Catch2、MSBuild（`C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe --build build --config Release`）。

**Spec:** `docs/superpowers/specs/2026-12-11-phase2-analysis-design.md`

## Global Constraints
- 画面の文字は英語（D-059）。コメントと文書は日本語。
- 新しい画面の部品はキーを受け取らない（D-016）。あとから作る部品は作ったときに `disableKeyboardFocus`。
- オーディオスレッドで確保・ロック・解析をしない。`currentAnalysis` を書き換えるのはメッセージスレッドだけ。
- 裏のスレッドは強制終了しない（`stopThread(-1)`）。
- 解析の刻み 5 ms、F0 の範囲 50〜1100 Hz、ループ候補の長さ {1,2,3,4,6,8,12,16,24,32,48,64} 周期、最大 16 個、点数 `0.4 相関 + 0.2 ピッチ + 0.2 音量 + 0.2 包絡`。
- 作業ごとにテストを全部通してコミットする（どこで止まっても main が壊れない）。

## Review Focus
- 無音だけ・ごく短い（1 刻みより短い）素材：解析が落ちず、F0 は全部 0、候補は空 → Task 2 のテスト `analysis survives silence and tiny input`。
- モノラル・ステレオ・サンプルレート 48 kHz の素材：どれでも同じに動く → Task 2 のテストで 48 kHz とステレオを使う。
- 切り取りの範囲が逆向き・素材の外・長さ 0：収めて少なくとも 1 刻みぶん残す → Task 3 のテスト `recrop clamps the range`。
- 解析中に別の素材を読み込む・プロセッサを消す：古い結果を使わず、落ちない → Task 4 のテスト。
- 保存したファイルが短くなっていた：範囲を収めて読み込む → Task 3 のテスト。

---

### Task 1: WORLD を組み込み、ピッチの解析（Harvest・YIN）を作って速さを測る

**Files:**
- Create: `external/World`（サブモジュール、コミット `c794856`）、`THIRD_PARTY_NOTICES.md`、`src/core/PitchTracking.h/.cpp`、`tests/AnalysisTests.cpp`
- Modify: `CMakeLists.txt`、`tests/BenchTool.cpp`

**Interfaces:**
- Produces（`namespace madizer`）:
  - `enum class PitchMethod { harvest, yin };`
  - `std::vector<float> trackPitch(PitchMethod, const float* x, int n, double fs, double framePeriodSec, double f0Floor, double f0Ceil);` 刻みごとの F0（Hz、無声は 0）。刻みの数は `n / (fs × framePeriodSec) + 1`。
  - テスト用の音：`tests/TestSignals.h` に `std::vector<float> sawtooth(double hz, double seconds, double fs, double vibratoCents = 0, double vibratoHz = 5)`、`std::vector<float> noise(double seconds, double fs, float level)`。

- [ ] Step 1: サブモジュールを足す（`git submodule add https://github.com/mmorise/World.git external/World` → `c794856` に合わせる）。CMake：`set(WORLD_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)`、`add_subdirectory(external/World EXCLUDE_FROM_ALL)`、`MADIZER` に `world` を PRIVATE でつなぐ。`THIRD_PARTY_NOTICES.md` に WORLD の LICENSE.txt の全文。
- [ ] Step 2: 落ちるテスト：`pitch trackers follow a 220 Hz sawtooth`（両方式で、有声の刻みの中央値が 220 Hz ±1%、刻みの 90% 以上が有声）、`pitch trackers mark noise as unvoiced`（ノイズ 1 秒で有声の刻みが 20% 未満）、`pitch trackers follow vibrato`（±50 cent・5 Hz のビブラートで、各刻みの誤差が 1 半音未満の刻みが 90% 以上）。48 kHz でも 1 つ回す。
- [ ] Step 3: `trackPitch` を書く。Harvest は `HarvestOption` の `f0_floor`・`f0_ceil`・`frame_period`（ms）を渡し、`double` との変換だけ。YIN は差分関数 → 累積平均で正規化 → しきい値 0.15 の最初の谷 → 放物線で補間。窓は `2 × fs / f0Floor`。谷の値がしきい値を超える刻みは無声。
- [ ] Step 4: テストを通す。
- [ ] Step 5: `BenchTool` に Harvest と YIN の時間（10 秒・60 秒のビブラートつきのこぎり波、44.1 kHz）を足して走らせ、数字を設計書 §5 に書く。Harvest が 10 秒で 5 秒を超えたら初期値を見直す（設計書 §3-6）。
- [ ] Step 6: コミット。

### Task 2: 解析の本体（音量・発音の頭・周期の位置・包絡・代表ピッチ・ループ候補）

**Files:**
- Create: `src/core/Analysis.h/.cpp`、`src/core/LoopCandidates.h/.cpp`
- Test: `tests/AnalysisTests.cpp`

**Interfaces:**
- Consumes: `trackPitch`（Task 1）
- Produces（`namespace madizer`）:
  ```cpp
  struct AnalysisSettings { PitchMethod pitch = PitchMethod::harvest; double framePeriodSec = 0.005, f0Floor = 50.0, f0Ceil = 1100.0; };
  struct Onset { int sample = 0; float strength = 0.0f; };   // strength は 0〜1（最大で割る）
  struct Analysis {
      double sampleRate = 44100.0, framePeriodSec = 0.005;
      int numSamples = 0;
      std::vector<float> mono, f0, loudnessDb;   // f0・loudnessDb は刻みごと
      std::vector<Onset> onsets;                 // 位置の順
      std::vector<int> pitchMarks;               // サンプル位置の順
      int envelopeBins = 0;
      std::vector<float> envelopeDb;             // 刻み × envelopeBins
      int frameCount() const;
      int frameAt(int sample) const;             // 範囲に収める
      float f0At(int sample) const;
      const float* envelopeFrame(int frame) const;
  };
  using AnalysisPtr = std::shared_ptr<const Analysis>;
  AnalysisPtr analyse(const juce::AudioBuffer<float>& audio, double sampleRate, const AnalysisSettings& settings,
                      const std::function<bool()>& shouldStop = {});   // 止めたら nullptr
  float representativePitch(const Analysis& a, int from, int to);       // Hz。有声がなければ 0
  struct LoopCandidateSamples { int start = 0, end = 0, cycles = 1; float score = 0.0f; };
  std::vector<LoopCandidateSamples> findLoopCandidates(const Analysis& a, int from, int to, int maxCount = 16);
  ```

- [ ] Step 1: 落ちるテスト：
  - `analysis of a sawtooth`：220 Hz・1 秒 → 周期の位置の間隔の中央値が `fs/220` ±2%、包絡の bins > 0、`frameCount() == f0.size() == loudnessDb.size()`。
  - `onsets are found at note starts`：無音 0.3 秒 → のこぎり 0.3 秒 → 無音 → のこぎり（大きめ）の並びで、2 つの頭が ±10 ms にあり、強さ上位 2 つがそれ。
  - `representative pitch is the median of voiced frames`：前半 220 Hz・後半 330 Hz で、前半の範囲 → 220 ±1%、無音の範囲 → 0。
  - `loop candidates fit the period`：220 Hz のこぎり 1 秒、範囲 0.2〜0.8 秒 → 空でない、16 個以下、すべて範囲の中、`end - start` が `cycles × fs/220` の ±1 サンプル×cycles 以内、よい順、始まりの差が 2 周期未満かつ長さの差が 1 周期未満の組がない、1 番目の点数 > 0.8。
  - `loop candidates in unvoiced noise use zero crossings`：ノイズだけ → 候補の両端で `mono[start-1] < 0 <= mono[start]`。
  - `analysis survives silence and tiny input`：無音 1 秒と 10 サンプル → nullptr でない、F0 は全部 0、候補は空。
  - `analysis stops when asked`：`shouldStop` が常に true → nullptr。
  - ステレオ・48 kHz で sawtooth のテストを 1 つ回す。
- [ ] Step 2: 落ちることを確かめる。
- [ ] Step 3: `analyse` を書く。モノラルは平均。段（F0 → 音量 → 発音の頭 → 周期の位置 → 包絡）の間で `shouldStop` を見る。音量は刻みを中心に 2 刻みぶんの RMS を dB（下限 −120）。発音の頭は FFT 1024・ずらし 256・ハン窓の対数振幅の増えた分の和、前後 3 点より大きい山で、局所の中央値 ×1.5 を超えるもの。周期の位置は設計書 §3-4 のとおり（有声の区間の最初の 1 周期の最大から、`fs / f0At` ずつ予想し ±30% の中の最大）。包絡は CheapTrick（`CheapTrickOption` の初期値、`q1` 既定、F0 は無声を 0 のまま渡す）の結果を `10·log10(max(p, 1e-12))`。
- [ ] Step 4: `representativePitch`（範囲の刻みの有声の F0 の対数の中央値）と `findLoopCandidates`（設計書 §3-5 のとおり）を書く。相関の窓はつなぎ目を中心に 1 周期（無声は 256 サンプル）。
- [ ] Step 5: テストを通す。コミット。

### Task 3: 素材の切り取りと保存

**Files:**
- Create: `src/core/Crop.h/.cpp`
- Modify: `src/core/Material.h`、`src/core/MaterialPool.h/.cpp`、`src/plugin/PluginProcessor.h/.cpp`
- Test: `tests/CoreTests.cpp`、`tests/ProcessorTests.cpp`

**Interfaces:**
- Produces:
  - `Material` に `std::shared_ptr<const juce::AudioBuffer<float>> original; juce::int64 cropStart = 0, cropEnd = 0; int version = 0;`（`audio` は範囲の写し。`version` は add・replace・recrop のたびにプールが増やす）。
  - `bool MaterialPool::recrop(MaterialId id, juce::int64 start, juce::int64 end);`（範囲を収め、長さは 1 以上。同じ ID で入れ替え、古いものは退避）
  - `src/core/Crop.h`：`std::vector<float> peaksOf(const juce::AudioBuffer<float>&, juce::int64 from, juce::int64 to, int bins);`、`juce::int64 nearestZeroCrossing(const juce::AudioBuffer<float>&, juce::int64 pos, juce::int64 radius);`（見つからなければ pos）、`juce::Range<juce::int64> trimSilence(const juce::AudioBuffer<float>&, juce::Range<juce::int64> range, float thresholdDb = -50.0f);`（素材の最大からのしきい値。全部無音なら range のまま）
  - プロセッサ：`bool loadMaterialFile(const juce::File&, bool analyseNow = true)`、`bool setMaterialCrop(juce::int64 start, juce::int64 end)`、`juce::Range<juce::int64> getMaterialCrop() const`、`juce::int64 getOriginalLength() const`、`std::vector<float> getOriginalPeaks(int bins) const`、`juce::int64 snapToZeroCrossing(juce::int64 pos) const`（±5 ms）、`juce::Range<juce::int64> trimSilence(juce::Range<juce::int64>) const`、`double getMaterialSampleRate() const`。`getMaterialPeaks` は `peaksOf` を使う。
  - 保存：`materialCropStart`・`materialCropEnd`。

- [ ] Step 1: 落ちるテスト：`recrop keeps the original and replaces the audio`、`recrop clamps the range`（逆向き・外・長さ 0）、`nearest zero crossing and trim silence`、`processor saves and restores the crop`（保存 → 新しいプロセッサに復元 → 範囲と `audio` の長さが同じ）、`restored crop is clamped when the file got shorter`。
- [ ] Step 2〜4: 書いて通す。`setStateInformation` は読み込み → 範囲で切る → 解析を頼む（Task 4 までは頼む所は空の関数でよい）。
- [ ] Step 5: コミット。

### Task 4: 裏のスレッドで解析し、プロセッサから渡す

**Files:**
- Create: `src/core/AnalysisWorker.h/.cpp`、`tests/NativePump.h`（Win32 のメッセージを回す。`FocusTests.cpp` の `pumpMessages` を移す）
- Modify: `src/plugin/PluginProcessor.h/.cpp`、`tests/FocusTests.cpp`
- Test: `tests/ProcessorTests.cpp`

**Interfaces:**
- Produces:
  - `class AnalysisWorker : private juce::Thread`：`void request(MaterialPtr material, AnalysisSettings settings, std::function<void(MaterialId, int version, AnalysisPtr)> done);`（`done` は裏のスレッドで呼ぶ。新しい頼みは古いものを置き換え、走っている解析は段の間で止める）、`bool waitUntilIdle(int timeoutMs);`（テスト用）、デストラクタで止める印を立てて `stopThread(-1)`。
  - プロセッサ：`void requestAnalysis();`、`madizer::AnalysisPtr getAnalysis() const;`（今の素材と版のもの。なければ nullptr）、`bool isAnalysing() const;`、`std::function<void()> onAnalysisChanged;`、`madizer::AnalysisWorker& getAnalysisWorker();`（テスト用）。

- [ ] Step 1: 落ちるテスト：`analysis arrives after loading`（読み込み → `waitUntilIdle` → メッセージを回す → `getAnalysis()` が非 null、`onAnalysisChanged` が 1 回）、`a stale analysis is dropped`（読み込み → すぐ切り直し → 待つ → 回す → 結果の `numSamples` が切ったあとの長さ）、`deleting the processor while analysing does not crash`、`loading without analysing does not start one`（`analyseNow = false` → `isAnalysing()` が false、`getAnalysis()` が null）。
- [ ] Step 2〜4: 書いて通す。WeakReference で生存を確かめ、ID と版が今のものと同じときだけ入れ替える。
- [ ] Step 5: コミット。

### Task 5: 切り取り窓

**Files:**
- Create: `src/gui/CropWindow.h/.cpp`
- Modify: `src/plugin/PluginEditor.h/.cpp`、`src/gui/MainPanels.h/.cpp`（右クリックの `Crop Sample...`、`onCropRequested`、`setCropAvailable(bool)`）、`CMakeLists.txt`
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Produces:
  ```cpp
  class CropWindow : public juce::Component {
  public:
      struct Source { juce::String name; std::vector<float> peaks; juce::int64 length = 0; double sampleRate = 44100.0;
                      std::function<juce::int64(juce::int64)> snap; std::function<juce::Range<juce::int64>(juce::Range<juce::int64>)> trim; };
      void open(Source source, juce::Range<juce::int64> current);   // 見えるようにする
      juce::Range<juce::int64> getRange() const;
      juce::Rectangle<int> waveBounds() const;
      std::function<void(juce::Range<juce::int64>)> onApply;
      std::function<void()> onCancel;
  };
  ```
  ボタンの componentID：`crop-snap`（トグル、初期オン）、`crop-trim`、`crop-whole`、`crop-cancel`、`crop-ok`。
- [ ] Step 1: 落ちるテスト：`crop window selects a range by dragging`（波形の 1/4〜3/4 をドラッグ → 範囲が長さの 1/4〜3/4 ±1 画素ぶん、snap を通る）、`crop window whole, trim, ok and cancel`、`loading a file opens the crop window and analyses on close`（エディタ：`onFileChosen` → 窓が見える・解析していない → OK → 範囲が素材に入り解析を頼む）、`the crop window does not take keyboard focus (D-016)`、`Crop Sample menu is disabled without a sample`。
- [ ] Step 2〜4: 書いて通す。画面は設計書 §3-9 の図。端のドラッグは 6 画素以内。
- [ ] Step 5: コミット。

### Task 6: 解析を見本の画面に出す

**Files:**
- Modify: `src/gui/SampleModel.h`、`src/gui/PrePanels.h/.cpp`（AnalysisView）、`src/gui/Chrome.h/.cpp`（MainPage・PrePage に渡す）、`src/plugin/PluginEditor.cpp`
- Test: `tests/GuiTests.cpp`

**Interfaces:**
- Produces:
  - `SampleModel::setCandidateSource(std::function<std::vector<LoopCandidate>(float from, float to)> source, int version);`（空の関数で見本の式に戻る。版が変わったら覚えた結果を捨て、`loopAuto` のリージョンは候補 0 を選び直す）。結果は「版・from・to」を鍵に覚える。
  - `AnalysisView::setPitchSource(std::function<std::vector<float>(float from, float to, int points, float regionStart, float regionEnd)> source);`（代表ピッチからのずれ（半音）。無声は NaN）
  - エディタの見出しの名前：解析中は `name + "  /  ANALYZING"`、終わったら `name + "  /  " + 音名とセント`（`juce::MidiMessage::getMidiNoteName(n, true, true, 3)` と `+5c` の形）。
- [ ] Step 1: 落ちるテスト：`real loop candidates replace the demo ones`（220 Hz のこぎりを読み込み → 解析を待つ → 選んだスライスの候補の長さが周期の整数倍の割合）、`loop candidates are cached until the analysis changes`（数える関数を入れて、2 回呼んで 1 回だけ）、`analysis pitch is drawn from the analysis`（ソースが呼ばれる）、`the sample title shows ANALYZING then the pitch`。
- [ ] Step 2〜4: 書いて通す。
- [ ] Step 5: Release でテストを全部走らせ、VST3・CLAP・単体の exe を作り直す。描画の時間（SnapshotTool）を確かめる。
- [ ] Step 6: 文書：マスター §7 に D-082（Q-201）・D-083（Q-202）・D-084（Q-203）・D-085（Q-105）を足し §8 は変えない、01・02 の §5 から消して本文へ、02 §6 に比べた結果、ロードマップの段階 2 の計画の列、10 の §3.3 に段階 2 の確かめることを足す、引き継ぎメモ。コミット。
