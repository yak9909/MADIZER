# 段階 1：鳴る最小のサンプラー 実装計画

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 音声ファイルを 1 つ読み込み、リサンプル再生・OCT/SEM/FIN/CRS・上下別のピッチベンド・ENV 1（ADSR）・ポリで鳴らせる VST3 / CLAP プラグインを作り、FL Studio と REAPER で読み込めてキーボード入力を DAW に渡すことを確かめる。

**Architecture:** 音を作る部分（素材プール、ピッチ計算、ADSR、ボイス、エンジン）は `src/core/` に、JUCE のプラグインの枠（パラメータ、状態の保存、画面）は `src/plugin/` に分ける。core は JUCE の `juce_audio_basics` と `juce_audio_formats` だけを使い、DAW なしで Catch2 のテストから直接呼べるようにする。テストの実行ファイルは、プラグインの共有コードのターゲット（JUCE が作る `MADIZER` という静的ライブラリ）にリンクする（pamplejuce と同じ形）。

**Tech Stack:** C++20、JUCE 8（AGPLv3。git submodule）、clap-juce-extensions（git submodule）、Catch2 v3（CMake FetchContent）、CMake 3.31（Visual Studio 付属）、MSVC（Visual Studio 2022 Build Tools）

**Spec:** `docs/design/00-master.md` と、01・05・09・10。ロードマップは `docs/superpowers/plans/2026-12-07-roadmap.md`

## Global Constraints

- 言語は C++20。コンパイラは MSVC（Visual Studio 2022 Build Tools、x64）。CMake は `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` を使う（`PATH` の msys2 の cmake は使わない）。
- ジェネレーターは `"Visual Studio 17 2022"`、`-A x64`。
- 形式は VST3 ＋ CLAP（D-052）。開発用に Standalone も作る。VST2 は作らない。
- JUCE 8 を AGPLv3 で使い、MADIZER も AGPLv3 で公開する（D-053）。リポジトリの直下に AGPLv3 の全文を `LICENSE` として置く。
- 商用のクローズドなライブラリは使わない（D-050）。Windows でしか動かない API を core で使わない（D-051）。
- プラグインの画面は、値・文字列の入力中以外はキーボード入力を受け取らない（D-016）。CMake で `EDITOR_WANTS_KEYBOARD_FOCUS FALSE`。
- オーディオスレッド（`processBlock` とそこから呼ぶ関数）では、メモリの確保・解放とロックをしない。素材のメモリは、オーディオスレッドで最後の参照が消えないようにする（Task 2、Task 6）。
- パラメータの ID は英小文字の ASCII。表示名は Serum に合わせた短い英語（OCT など）でよい（画面の本番は段階 8）。
- テストは Catch2 v3。近い値の比較は `Catch::Approx`（`#include <catch2/catch_approx.hpp>`）を使う。計画の中の `Approx(...)` は `Catch::Approx(...)` のこと。
- テストで `MadizerAudioProcessor` を作るときは、そのテストケースの先頭に `juce::ScopedJuceInitialiser_GUI juceInit;` を置く（JUCE のメッセージの仕組みを初期化するため）。
- 会社名などに個人の情報を入れない。`COMPANY_NAME "MADIZER"`、`BUNDLE_ID "com.madizer.madizer"`、`PLUGIN_MANUFACTURER_CODE Mdzr`、`PLUGIN_CODE Mdz1`、CLAP の ID `com.madizer.madizer`。
- 暫定値（段階 1 ではこれで作り、未決事項が決まったら直す）：
  - OCT −4〜+4、SEM −12〜+12、FIN −100〜+100 セント、CRS −48〜+48 半音（Q-502）
  - ピッチベンドの幅：上 0〜48・初期値 4、下 0〜48・初期値 4（下は −方向の大きさ。D-012）
  - 素材の保存は、ファイルの場所（絶対パス）だけ（Q-102）

## Review Focus

1. **素材のサンプルレートと DAW のサンプルレートが違う**（44.1 kHz の素材を 48 kHz で鳴らす）：同じキーで同じ高さに聞こえること。→ Task 3 の `playbackRatio` のテストと Task 6 のテストで確かめる。
2. **モノラルの素材**：左右両方から同じ音が出ること。ステレオの素材は左右がそのまま出ること。→ Task 5 のテスト。
3. **鳴っている途中で別の素材を読み込む**：落ちないこと。オーディオスレッドでメモリが解放されないこと。→ Task 2（`collectGarbage`）と Task 6（`setMaterial` 中の発音）のテスト。
4. **とても高いピッチ**（OCT +4 ＋ ピッチベンド上 48）：素材の終わりを越えて読まないこと。→ Task 5 のテスト。
5. **押していないノートの「離す」や、同じノートの連打**：鳴りっぱなしのボイスが残らないこと。→ Task 6 のテスト。

---

## ファイル構成

```
CMakeLists.txt                 プロジェクト全体（JUCE、CLAP、Catch2、プラグイン、テスト）
LICENSE                        AGPLv3 全文
.gitignore                     build/ を除外
.gitmodules
external/JUCE/                 submodule（JUCE 8 の最新タグ）
external/clap-juce-extensions/ submodule（再帰的に clap も入る）
src/core/Material.h            素材（不変）と MaterialId
src/core/MaterialPool.h/.cpp   素材プール（追加・参照・差し替え・後片付け）
src/core/AudioFileLoader.h/.cpp 音声ファイル → 音声データ
src/core/Pitch.h/.cpp          ピッチの計算（05 §3.2、§3.3）
src/core/Adsr.h/.cpp           ENV 1（ADSR）
src/core/SamplerVoice.h/.cpp   リサンプル再生のボイス 1 つ
src/core/Engine.h/.cpp         MIDI → ボイスの割り当て → 出力
src/plugin/Parameters.h/.cpp   パラメータの ID・範囲・初期値
src/plugin/PluginProcessor.h/.cpp  JUCE の AudioProcessor
src/plugin/PluginEditor.h/.cpp     最小の画面（読み込みボタン＋汎用のつまみ）
tests/*Tests.cpp               Catch2 のテスト
```

---

### Task 1: プロジェクトの土台

**Files:**
- Create: `CMakeLists.txt`、`LICENSE`、`.gitignore`、`.gitmodules`、`src/plugin/PluginProcessor.h/.cpp`、`src/plugin/PluginEditor.h/.cpp`（空に近いもの）、`tests/SmokeTests.cpp`
- Submodule: `external/JUCE`、`external/clap-juce-extensions`

**Interfaces:**
- Produces：CMake のターゲット `MADIZER`（JUCE の共有コード）、`MADIZER_VST3`、`MADIZER_CLAP`、`MADIZER_Standalone`、`madizer_tests`。以降のタスクは `src/core/*.cpp` を `target_sources(MADIZER PRIVATE ...)` に、`tests/*.cpp` を `madizer_tests` に足す。
- Produces：クラス `MadizerAudioProcessor`（`src/plugin/PluginProcessor.h`）、`MadizerAudioProcessorEditor`（`src/plugin/PluginEditor.h`）。この時点では無音を出すだけ。

- [ ] **Step 1: リポジトリを作る**

```bash
git init
git submodule add https://github.com/juce-framework/JUCE.git external/JUCE
git submodule add https://github.com/free-audio/clap-juce-extensions.git external/clap-juce-extensions
git -C external/clap-juce-extensions submodule update --init --recursive
```
JUCE は `git -C external/JUCE tag -l "8.*"` の一番新しいタグを checkout する。clap-juce-extensions は main の最新コミットのままにする。どちらも使ったタグ・コミットをコミットメッセージに書く。

- [ ] **Step 2: `LICENSE` に AGPLv3 の全文を置く**

`https://www.gnu.org/licenses/agpl-3.0.txt` の内容をそのまま保存する。`.gitignore` には `build/` と `.vs/` を書く。

- [ ] **Step 3: `CMakeLists.txt` を書く**

決めておく値：
- `cmake_minimum_required(VERSION 3.22)`、`project(MADIZER VERSION 0.1.0)`、`set(CMAKE_CXX_STANDARD 20)`
- `add_subdirectory(external/JUCE)`、`add_subdirectory(external/clap-juce-extensions EXCLUDE_FROM_ALL)`
- `juce_add_plugin(MADIZER COMPANY_NAME "MADIZER" BUNDLE_ID "com.madizer.madizer" IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE PLUGIN_MANUFACTURER_CODE Mdzr PLUGIN_CODE Mdz1 FORMATS VST3 Standalone PRODUCT_NAME "MADIZER")`
- `clap_juce_extensions_plugin(TARGET MADIZER CLAP_ID "com.madizer.madizer" CLAP_FEATURES instrument sampler stereo)`
- `target_link_libraries(MADIZER PRIVATE juce::juce_audio_utils juce::juce_audio_formats PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)`
- `target_compile_definitions(MADIZER PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)`
- Catch2：`FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.7.1)`、`FetchContent_MakeAvailable(Catch2)`
- テスト：`add_executable(madizer_tests tests/SmokeTests.cpp)`、`target_link_libraries(madizer_tests PRIVATE MADIZER Catch2::Catch2WithMain)`、`target_include_directories(madizer_tests PRIVATE src)`、`include(CTest)`、`include(Catch)`、`catch_discover_tests(madizer_tests)`

- [ ] **Step 4: 無音を出すだけのプロセッサと、空の画面を書く**

`MadizerAudioProcessor`：`juce::AudioProcessor` を継承。バス構成は出力ステレオ 1 本だけ。`processBlock` は `buffer.clear()`。`createEditor()` は `MadizerAudioProcessorEditor` を返す。`createPluginFilter()` を定義する。
`MadizerAudioProcessorEditor`：大きさ 600×400、コンストラクタで `setWantsKeyboardFocus(false)`。

- [ ] **Step 5: 動作確認用のテストを書く**

```cpp
// tests/SmokeTests.cpp
TEST_CASE("processor produces silence before any material is loaded") {
    MadizerAudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    buf.applyGain(0.0f); buf.setSample(0, 0, 1.0f);
    juce::MidiBuffer midi;
    p.processBlock(buf, midi);
    REQUIRE(buf.getMagnitude(0, 512) == 0.0f);
}
```

- [ ] **Step 6: 構成してビルドし、テストを流す**

Run（PowerShell）：
```powershell
$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$ctest = Join-Path (Split-Path $cmake) "ctest.exe"
& $cmake -S . -B build -G "Visual Studio 17 2022" -A x64
& $cmake --build build --config Debug --target MADIZER_VST3 MADIZER_CLAP MADIZER_Standalone madizer_tests
& $ctest --test-dir build -C Debug --output-on-failure
```
Expected：ビルドが通り、`build/MADIZER_artefacts/Debug/VST3/MADIZER.vst3` と `build/MADIZER_artefacts/Debug/CLAP/MADIZER.clap` ができる。ctest は `1 tests passed` 相当で 0 失敗。

- [ ] **Step 7: Commit**

```bash
git add .
git commit -m "chore: JUCE 8 と clap-juce-extensions でプロジェクトの土台を作る"
```

---

### Task 2: 素材と素材プール

**Files:**
- Create: `src/core/Material.h`、`src/core/MaterialPool.h/.cpp`、`src/core/AudioFileLoader.h/.cpp`
- Test: `tests/MaterialPoolTests.cpp`、`tests/AudioFileLoaderTests.cpp`

**Interfaces:**
- Produces（namespace `madizer`）：
```cpp
using MaterialId = std::uint32_t;
struct Material {                       // 作ったあとは変えない
    MaterialId id;
    juce::String name;
    juce::File sourceFile;
    double sampleRate;
    juce::AudioBuffer<float> audio;     // 読み込んだチャンネル数・長さのまま（01 §3.1）
};
using MaterialPtr = std::shared_ptr<const Material>;

class MaterialPool {                    // メッセージスレッドから使う
public:
    MaterialId add(juce::String name, juce::File file, double sampleRate, juce::AudioBuffer<float> audio);
    MaterialPtr get(MaterialId id) const;          // 無ければ nullptr
    bool replace(MaterialId id, juce::File file, double sampleRate, juce::AudioBuffer<float> audio); // 同じ ID のまま中身を差し替える
    void collectGarbage();                         // 差し替えで外れた素材のうち、ほかから参照されていないものを解放する
    std::size_t size() const;                      // 今の素材の数（外れたものは数えない）
    std::size_t retiredCount() const;              // 外れてまだ解放していない素材の数
};

struct LoadedAudio { juce::AudioBuffer<float> audio; double sampleRate; };
std::optional<LoadedAudio> loadAudioFile(const juce::File& file);  // WAV・AIFF・FLAC。読めなければ std::nullopt
```
- `replace` は古い `Material` をすぐには解放せず、退避リストに移す。退避した素材は `collectGarbage()` で、`use_count() == 1`（プールだけが持っている）ものだけ解放する。こうして、鳴っているボイスが古い素材を持っていても、オーディオスレッドで解放が起きないようにする。

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("add returns unique ids and get returns the material") {
    MaterialPool pool;
    auto a = pool.add("a", {}, 48000.0, juce::AudioBuffer<float>(1, 10));
    auto b = pool.add("b", {}, 44100.0, juce::AudioBuffer<float>(2, 20));
    REQUIRE(a != b);
    REQUIRE(pool.get(b)->sampleRate == 44100.0);
    REQUIRE(pool.get(b)->audio.getNumChannels() == 2);
    REQUIRE(pool.get(999) == nullptr);
}
TEST_CASE("replace keeps the id and retires the old material until unused") {
    MaterialPool pool;
    auto id = pool.add("a", {}, 48000.0, juce::AudioBuffer<float>(1, 10));
    MaterialPtr held = pool.get(id);                     // 鳴っているボイスの代わり
    REQUIRE(pool.replace(id, {}, 48000.0, juce::AudioBuffer<float>(1, 30)));
    REQUIRE(pool.get(id)->audio.getNumSamples() == 30);
    pool.collectGarbage();
    REQUIRE(pool.retiredCount() == 1);                   // まだ held が持っている
    held.reset();
    pool.collectGarbage();
    REQUIRE(pool.retiredCount() == 0);
}
TEST_CASE("loadAudioFile keeps sample rate and channel count") {
    // 44100 Hz・ステレオ・100 サンプルの WAV を一時フォルダに書き出してから読む
    auto loaded = loadAudioFile(tempWav);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->sampleRate == 44100.0);
    REQUIRE(loaded->audio.getNumChannels() == 2);
    REQUIRE(loaded->audio.getNumSamples() == 100);
}
TEST_CASE("loadAudioFile returns nullopt for a non-audio file") {
    REQUIRE_FALSE(loadAudioFile(tempTextFile).has_value());
}
```
一時ファイルは `juce::File::createTempFile(".wav")` と `juce::WavAudioFormat` で書く。

- [ ] **Step 2: テストが失敗することを確かめる**

Run：Task 1 Step 6 のビルドと ctest
Expected：`MaterialPool` が未定義でビルドが失敗する。

- [ ] **Step 3: `MaterialPool` と `loadAudioFile` を実装する**

`loadAudioFile` は `juce::AudioFormatManager::registerBasicFormats()` を使う。ID は 1 から順に振る（0 は「無し」の意味で使わない）。

- [ ] **Step 4: テストが通ることを確かめる**

Expected：4 つのテストがすべて PASS。

- [ ] **Step 5: Commit**

```bash
git add src/core tests CMakeLists.txt
git commit -m "feat: 素材プールと音声ファイルの読み込みを追加する"
```

---

### Task 3: ピッチの計算

**Files:**
- Create: `src/core/Pitch.h/.cpp`
- Test: `tests/PitchTests.cpp`

**Interfaces:**
- Produces（namespace `madizer`）：
```cpp
struct PitchSettings {
    int   rootNote = 60;            // リージョンの基準ピッチ（05 §3.2）
    float keytrack = 1.0f;          // 0 か 1（Q-506 は段階 3）
    int   octave = 0;               // OCT
    int   semitone = 0;             // SEM
    float fineCents = 0.0f;         // FIN
    float coarseSemitones = 0.0f;   // CRS
    float bendUpSemitones = 4.0f;   // D-012
    float bendDownSemitones = 4.0f; // 下方向の大きさ（正の値）
};
// pitchBend は -1〜+1（MIDI の 14bit 値を正規化したもの）
float computeSemitoneOffset(const PitchSettings& s, int midiNote, float pitchBend);
double playbackRatio(float semitoneOffset, double materialSampleRate, double hostSampleRate);
float normalizePitchWheel(int value14bit);   // 8192 → 0、16383 → +1、0 → -1
```
式（05 §3.2）：`(note − rootNote) × keytrack + octave × 12 + semitone + coarse + fine / 100 + bend`。bend は `pitchBend ≥ 0 ? pitchBend × up : pitchBend × down`。比率は `2^(offset/12) × materialSampleRate / hostSampleRate`。

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("semitone offset follows the 05 formula") {
    PitchSettings s;
    REQUIRE(computeSemitoneOffset(s, 72, 0.0f) == Approx(12.0f));
    s.octave = 1; s.semitone = -2; s.fineCents = 50.0f; s.coarseSemitones = 0.5f;
    REQUIRE(computeSemitoneOffset(s, 60, 0.0f) == Approx(11.0f));
}
TEST_CASE("pitch bend uses separate up and down ranges") {
    PitchSettings s; s.bendUpSemitones = 4.0f; s.bendDownSemitones = 12.0f;
    REQUIRE(computeSemitoneOffset(s, 60, 1.0f) == Approx(4.0f));
    REQUIRE(computeSemitoneOffset(s, 60, -0.5f) == Approx(-6.0f));
}
TEST_CASE("keytrack off ignores the played note") {
    PitchSettings s; s.keytrack = 0.0f;
    REQUIRE(computeSemitoneOffset(s, 72, 0.0f) == Approx(0.0f));
}
TEST_CASE("playback ratio accounts for sample rate difference") {
    REQUIRE(playbackRatio(12.0f, 48000.0, 48000.0) == Approx(2.0));
    REQUIRE(playbackRatio(0.0f, 44100.0, 48000.0) == Approx(0.91875));
}
TEST_CASE("pitch wheel normalisation") {
    REQUIRE(normalizePitchWheel(8192) == Approx(0.0f));
    REQUIRE(normalizePitchWheel(16383) == Approx(1.0f).margin(1e-4));
    REQUIRE(normalizePitchWheel(0) == Approx(-1.0f));
}
```

- [ ] **Step 2: テストが失敗することを確かめる**（`Pitch.h` が無くてビルドが失敗する）
- [ ] **Step 3: `Pitch.cpp` を実装する**（`normalizePitchWheel` は `(v − 8192) / 8192`、上側は `8191` で割る）
- [ ] **Step 4: テストが通ることを確かめる**（5 つが PASS）
- [ ] **Step 5: Commit**（`feat: ピッチの計算を追加する`）

---

### Task 4: ENV 1（ADSR）

**Files:**
- Create: `src/core/Adsr.h/.cpp`
- Test: `tests/AdsrTests.cpp`

**Interfaces:**
- Produces（namespace `madizer`）：
```cpp
struct AdsrSettings { float attackSec = 0.005f, decaySec = 0.1f, sustainLevel = 1.0f, releaseSec = 0.1f; };
class Adsr {
public:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };
    void setSampleRate(double sr);
    void setSettings(const AdsrSettings& s);
    void noteOn();          // 今の値から Attack を始める（0 からとは限らない）
    void noteOff();         // 今の値から Release を始める
    float next();           // 1 サンプル進めて値（0〜1）を返す
    Stage stage() const;
    bool isActive() const;  // Idle 以外
};
```
決まり：各段は直線。Attack は今の値から 1 まで `attackSec` で、Decay は 1 から `sustainLevel` まで `decaySec` で、Release は「noteOff したときの値」から 0 まで `releaseSec` で進む。時間 0 の段は、次の `next()` で終わりの値になる。段階 3 で D-022（終わりから逆算するリリース）を足すので、Release を始める関数は `noteOff()` 1 つにまとめておく。

- [ ] **Step 1: 失敗するテストを書く**（サンプルレート 1000、各時間 0.01 秒 ＝ 10 サンプル）

```cpp
TEST_CASE("attack decay sustain release are linear") {
    Adsr e; e.setSampleRate(1000.0);
    e.setSettings({0.01f, 0.01f, 0.5f, 0.01f});
    e.noteOn();
    for (int i = 0; i < 4; ++i) e.next();
    REQUIRE(e.next() == Approx(0.5f));            // 5 サンプル目
    for (int i = 0; i < 5; ++i) e.next();
    REQUIRE(e.stage() == Adsr::Stage::Decay);
    for (int i = 0; i < 10; ++i) e.next();
    REQUIRE(e.stage() == Adsr::Stage::Sustain);
    REQUIRE(e.next() == Approx(0.5f));
    e.noteOff();
    for (int i = 0; i < 10; ++i) e.next();
    REQUIRE(e.stage() == Adsr::Stage::Idle);
    REQUIRE_FALSE(e.isActive());
}
TEST_CASE("note off during attack releases from the current level") {
    Adsr e; e.setSampleRate(1000.0);
    e.setSettings({0.01f, 0.01f, 1.0f, 0.01f});
    e.noteOn();
    for (int i = 0; i < 4; ++i) e.next();          // 0.4
    e.noteOff();
    REQUIRE(e.next() == Approx(0.36f));            // 0.4 から 10 サンプルで 0
}
TEST_CASE("zero attack reaches full level immediately") {
    Adsr e; e.setSampleRate(1000.0);
    e.setSettings({0.0f, 0.0f, 1.0f, 0.0f});
    e.noteOn();
    REQUIRE(e.next() == Approx(1.0f));
}
```

- [ ] **Step 2: 失敗を確かめる** → **Step 3: 実装** → **Step 4: 3 つが PASS** → **Step 5: Commit**（`feat: ENV 1 の ADSR を追加する`）

---

### Task 5: リサンプル再生のボイス

**Files:**
- Create: `src/core/SamplerVoice.h/.cpp`
- Test: `tests/SamplerVoiceTests.cpp`

**Interfaces:**
- Consumes：`MaterialPtr`（Task 2）、`Adsr`・`AdsrSettings`（Task 4）
- Produces（namespace `madizer`）：
```cpp
class SamplerVoice {
public:
    void setSampleRate(double hostSampleRate);
    void noteOn(int midiNote, float velocity /*0..1*/, MaterialPtr material, double ratio, const AdsrSettings& env, std::uint64_t order);
    void noteOff();                 // ENV のリリースに入る（Gate。05・04 §3.4.1）
    void kill();                    // すぐ止める（ボイスを奪うとき）
    void setRatio(double ratio);    // ピッチベンドなどで高さが変わったとき
    bool isActive() const;
    int  note() const;
    std::uint64_t order() const;    // 鳴らし始めた順番（古いものから奪うため）
    void renderAdd(juce::AudioBuffer<float>& out, int startSample, int numSamples); // out に足し込む
};
```
決まり：
- 読み出し位置は `double`。1 出力サンプルごとに `ratio` だけ進める。補間は 4 点のエルミート補間。位置の前後で素材の外を読むときは 0 とみなす。
- 位置が素材の最後のサンプルを越えたら、そのボイスは止まる（段階 1 ではループしない）。
- 音量は `velocity × ENV`。
- 素材がモノラルなら、同じ値を左右に足す。ステレオなら左右をそのまま足す。出力が 1 チャンネルのときは左だけ足す。
- `MaterialPtr` はボイスが持つ。止まったときに `reset()` しない（オーディオスレッドで解放させないため。次の `noteOn` で上書きされる。上書きで解放されることはない。プールが持っているため。Task 2 の `collectGarbage` の決まりと合わせる）。

- [ ] **Step 1: 失敗するテストを書く**

素材は「値 = サンプル番号 ÷ 1000」のランプ（1000 サンプル）。ENV は `{0, 0, 1, 0}`（すぐ最大、すぐ消える）。velocity 1。
```cpp
TEST_CASE("ratio 1 reproduces the material") {        // out[i] == i/1000（補間の誤差 1e-4 まで）
}
TEST_CASE("ratio 2 reads every second sample") {       // out[i] == 2i/1000
}
TEST_CASE("voice stops at the end of the material without reading past it") {
    // ratio 2.0 で 600 サンプル描く → 500 サンプル目以降は 0、isActive() == false
}
TEST_CASE("very high ratio does not read out of bounds") {
    // ratio = 2^((48+48)/12) = 256 で 64 サンプル描く。落ちず、isActive() == false になる
}
TEST_CASE("mono material is copied to both channels") {
    // 出力 2ch。左右のサンプルが等しい
}
TEST_CASE("stereo material keeps channels") {
    // 左 = ランプ、右 = 0 の素材 → 出力の右が 0
}
TEST_CASE("velocity scales the output") {               // velocity 0.5 → out[i] == 0.5 × i/1000
}
```

- [ ] **Step 2: 失敗を確かめる** → **Step 3: 実装** → **Step 4: 7 つが PASS** → **Step 5: Commit**（`feat: リサンプル再生のボイスを追加する`）

---

### Task 6: エンジン（MIDI とボイスの割り当て）

**Files:**
- Create: `src/core/Engine.h/.cpp`
- Test: `tests/EngineTests.cpp`

**Interfaces:**
- Consumes：Task 2〜5 のすべて
- Produces（namespace `madizer`）：
```cpp
class Engine {
public:
    static constexpr int kMaxVoices = 64;
    void prepare(double hostSampleRate, int maxBlockSize);   // ボイスはここで kMaxVoices 個作っておく
    void setMaterial(MaterialPtr material);                  // メッセージスレッドから呼ぶ
    void setPitchSettings(const PitchSettings& s);           // オーディオスレッドから呼ぶ（processBlock の先頭）
    void setAdsrSettings(const AdsrSettings& s);             // 同上。次の noteOn から効く
    void setMaxVoices(int n);                                 // 1〜kMaxVoices。同上
    void process(juce::AudioBuffer<float>& out, const juce::MidiBuffer& midi); // out を消してから描く
    int activeVoiceCount() const;
};
```
決まり：
- 素材は `std::atomic<std::shared_ptr<const Material>>` で受け渡す。オーディオスレッドは `load()` で読むだけ。
- MIDI はサンプル単位の位置で処理する（イベントの位置でブロックを分けて描く）。
- ノートオン：素材が無ければ何もしない。空いているボイスが無く、鳴っている数が上限なら、`order` が一番小さい（一番古い）ボイスを `kill()` して使う（05 §3.4。私の判断）。同じノートの連打は、別のボイスとして重ねる。
- ノートオフ：そのノート番号で鳴っている全ボイスを `noteOff()`。鳴っていないノートなら何もしない。
- ベロシティ 0 のノートオンは、ノートオフとして扱う。
- ピッチベンド：`normalizePitchWheel` で正規化し、鳴っている全ボイスの `setRatio` を計算し直す。
- ボイスモード（モノ・レガート・ポルタメント）は段階 1 では作らない。ポリだけ。

- [ ] **Step 1: 失敗するテストを書く**（ホスト 48000 Hz、素材は 48000 Hz・モノラル・1 秒の 440 Hz のサイン）

```cpp
TEST_CASE("note on produces sound and note off releases it") {
    // ノートオン（60, ベロシティ 100）→ 出力の最大値 > 0、activeVoiceCount() == 1
    // ノートオフ → リリース 0.1 秒（初期値）より十分あと（0.2 秒ぶん描く）で activeVoiceCount() == 0
}
TEST_CASE("no material means silence") {
    // setMaterial しないでノートオン → 出力 0、activeVoiceCount() == 0
}
TEST_CASE("oldest voice is stolen when the limit is reached") {
    // setMaxVoices(2)。ノート 60, 62, 64 を順にオン → activeVoiceCount() == 2
    // そのあとノート 60 をオフ → activeVoiceCount() == 2 のまま（60 はもう鳴っていない）
}
TEST_CASE("note off for a note that is not playing does nothing") {
    // ノートオフ（70）だけ → 落ちず、activeVoiceCount() == 0
}
TEST_CASE("repeated note on stacks voices and one note off releases all of them") {
    // ノート 60 を 2 回オン → 2。ノートオフ 60 を 1 回 → 0.2 秒後に 0
}
TEST_CASE("material sample rate different from host keeps the pitch") {
    // 素材 44100 Hz の 441 Hz サイン、ホスト 48000 Hz、ノート 60（rootNote 60）
    // 出力のゼロ交差の数から周波数を求め、441 Hz ± 1 Hz
}
TEST_CASE("pitch bend changes the pitch of sounding voices") {
    // ノート 60 → ピッチベンド 16383（上 4 半音）→ 周波数が 440 × 2^(4/12) ± 1 Hz
}
TEST_CASE("setting a new material while voices sound keeps them playing") {
    // ノートオン → setMaterial(別の素材) → 鳴っているボイスは古い素材で鳴り続け、落ちない
    // 新しいノートオンは新しい素材で鳴る
}
```
周波数はテスト用の関数 `estimateFrequency(const juce::AudioBuffer<float>&, double sr)`（上向きのゼロ交差を数える）を `tests/TestHelpers.h` に置いて使う。

- [ ] **Step 2: 失敗を確かめる** → **Step 3: 実装** → **Step 4: 8 つが PASS** → **Step 5: Commit**（`feat: MIDI とボイスの割り当てを行うエンジンを追加する`）

---

### Task 7: プラグインへの組み込みと DAW での確認

**Files:**
- Create: `src/plugin/Parameters.h/.cpp`
- Modify: `src/plugin/PluginProcessor.h/.cpp`、`src/plugin/PluginEditor.h/.cpp`
- Test: `tests/ProcessorTests.cpp`

**Interfaces:**
- Consumes：`Engine`（Task 6）、`MaterialPool`・`loadAudioFile`（Task 2）
- Produces：
```cpp
juce::AudioProcessorValueTreeState::ParameterLayout madizer::createParameterLayout();
class MadizerAudioProcessor : public juce::AudioProcessor {
public:
    bool loadMaterialFile(const juce::File& file);     // メッセージスレッドから呼ぶ。読めなければ false
    juce::File getMaterialFile() const;
    juce::AudioProcessorValueTreeState& getState();
    // AudioProcessor の必須の関数
};
```
パラメータ（ID / 表示名 / 範囲 / 初期値）：
| ID | 表示名 | 範囲 | 初期値 |
|---|---|---|---|
| `oct` | OCT | −4〜+4（整数） | 0 |
| `sem` | SEM | −12〜+12（整数） | 0 |
| `fin` | FIN | −100〜+100 | 0 |
| `crs` | CRS | −48〜+48 | 0 |
| `bendUp` | Bend Up | 0〜48（整数） | 4 |
| `bendDown` | Bend Down | 0〜48（整数） | 4 |
| `rootNote` | Root | 0〜127（整数） | 60 |
| `keytrack` | Keytrack | オン・オフ | オン |
| `attack` | Attack | 0〜10 秒 | 0.005 |
| `decay` | Decay | 0〜10 秒 | 0.1 |
| `sustain` | Sustain | 0〜1 | 1 |
| `release` | Release | 0〜10 秒 | 0.1 |
| `maxVoices` | Voices | 1〜64（整数） | 16 |

決まり：
- `processBlock` の先頭で、パラメータの値（`getRawParameterValue` の atomic）を読み、`setPitchSettings`・`setAdsrSettings`・`setMaxVoices` を呼んでから `engine.process` を呼ぶ。
- `loadMaterialFile`：`loadAudioFile` → プールに追加（2 回目以降は `replace`）→ `engine.setMaterial(pool.get(id))` → `pool.collectGarbage()`。
- 状態の保存：APVTS の状態に、属性 `materialPath`（絶対パス。Q-102 の暫定）を足して保存する。読み込み時は、パスのファイルがあれば `loadMaterialFile` する。無ければ素材なしのままにする。
- 画面：上に「読み込み」ボタン（`juce::TextButton`）。押すと `juce::FileChooser`（`*.wav;*.aiff;*.aif;*.flac`）を非同期で開き、選んだファイルで `loadMaterialFile`。その下に読み込んだファイル名の表示、その下に `juce::GenericAudioProcessorEditor` を子として置く。エディター自体は `setWantsKeyboardFocus(false)` のまま。

- [ ] **Step 1: 失敗するテストを書く**

```cpp
TEST_CASE("loaded material sounds through processBlock") {
    // サインの WAV を一時ファイルに書き、loadMaterialFile → true
    // prepareToPlay(48000, 512)、ノートオン 60 を含む MidiBuffer で processBlock → 出力の最大値 > 0
}
TEST_CASE("state round trip restores parameters and material path") {
    // oct を +2 にして loadMaterialFile → getStateInformation
    // 新しいプロセッサで setStateInformation → oct == +2、getMaterialFile() が同じパス
}
TEST_CASE("missing material file on restore leaves the processor silent") {
    // 保存後にファイルを消す → setStateInformation しても落ちず、processBlock の出力は 0
}
TEST_CASE("parameter layout matches the plan") {
    // 13 個の ID がすべてあり、bendUp と bendDown の初期値が 4
}
```

- [ ] **Step 2: 失敗を確かめる** → **Step 3: 実装** → **Step 4: 4 つが PASS、全テストも PASS**

- [ ] **Step 5: Release でビルドし、DAW で確かめる**

Run：
```powershell
& $cmake --build build --config Release --target MADIZER_VST3 MADIZER_CLAP
```
`build/MADIZER_artefacts/Release/VST3/MADIZER.vst3` を `C:\Program Files\Common Files\VST3\` に、`build/MADIZER_artefacts/Release/CLAP/MADIZER.clap` を `C:\Program Files\Common Files\CLAP\` にコピーする（コピーはユーザーの確認を得てから行う）。

FL Studio と REAPER で、VST3 版と CLAP 版それぞれについて次を確かめ、結果を `docs/design/10-gui.md` の §3.3 の下に「段階 1 の確認結果」として表で書き足す（Q-1001 の判断材料）。
1. 読み込みボタンで WAV を読み込み、鍵盤で鳴る。OCT・ピッチベンドで高さが変わる
2. つまみを操作したあと、スペースキーで DAW の再生・停止ができる（D-016）
3. つまみの数値入力欄で、数字・小数点・マイナス・Enter・Esc が入力欄に届く
4. 入力を確定したあと、スペースキーがすぐ DAW に戻る
5. プロジェクトを保存して開き直すと、素材とつまみの値が戻る

Expected：1・2・5 はすべての組み合わせで OK。3・4 で NG の組み合わせがあれば、それを記録する（直すのは段階 8。Q-1001）。

- [ ] **Step 6: Commit**

```bash
git add src tests docs/design/10-gui.md
git commit -m "feat: エンジンをプラグインに組み込み、最小の画面を付ける"
```
