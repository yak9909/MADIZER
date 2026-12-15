cmake_minimum_required(VERSION 3.22)

project(MADIZER VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(external/JUCE)
add_subdirectory(external/clap-juce-extensions EXCLUDE_FROM_ALL)

# WORLD（声の解析。Harvest・CheapTrick。修正 BSD。THIRD_PARTY_NOTICES.md）。部品の world だけを作る
set(WORLD_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(WORLD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/World EXCLUDE_FROM_ALL)

# Signalsmith Stretch（タイムストレッチ・ピッチシフト・フォルマント。MIT。THIRD_PARTY_NOTICES.md）と、その FFT の Signalsmith Linear（MIT）。
# 設計書 2026-12-12-playback-rework-design.md §1-3。どちらもヘッダだけのライブラリ。サブモジュールの版を使う（FetchContent はしない）
add_subdirectory(external/signalsmith-linear EXCLUDE_FROM_ALL)
add_subdirectory(external/signalsmith-stretch EXCLUDE_FROM_ALL)

juce_add_plugin(MADIZER
    COMPANY_NAME "MADIZER"
    BUNDLE_ID "com.madizer.madizer"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Mdzr
    PLUGIN_CODE Mdz1
    FORMATS VST3 Standalone
    PRODUCT_NAME "MADIZER")

clap_juce_extensions_plugin(TARGET MADIZER
    CLAP_ID "com.madizer.madizer"
    CLAP_FEATURES instrument sampler stereo)

target_sources(MADIZER PRIVATE
    src/core/MaterialPool.cpp
    src/core/AudioFileLoader.cpp
    src/core/Pitch.cpp
    src/core/Adsr.cpp
    src/core/SamplerVoice.cpp
    src/core/Engine.cpp
    src/core/PitchTracking.cpp
    src/core/Analysis.cpp
    src/core/LoopCandidates.cpp
    src/core/Crop.cpp
    src/core/AnalysisWorker.cpp
    src/core/RegionMap.cpp
    src/core/Slicing.cpp
    src/core/Psola.cpp
    src/core/PeriodGrain.cpp
    src/core/WaveformPyramid.cpp
    src/core/PreProcess.cpp
    src/core/Wavetable.cpp
    src/core/Resynth.cpp
    src/core/HarmonicModel.cpp
    src/core/AdditiveSynth.cpp
    src/core/Modulation.cpp
    src/core/Stretcher.cpp
    src/core/StretchPool.cpp
    src/plugin/Parameters.cpp
    src/plugin/PluginProcessor.cpp
    src/plugin/PluginEditor.cpp
    src/plugin/ParamBridge.cpp
    src/gui/MadizerLookAndFeel.cpp
    src/gui/Skin.cpp
    src/gui/Widgets.cpp
    src/gui/HostFocus.cpp
    src/gui/CropWindow.cpp
    src/gui/MainPanels.cpp
    src/gui/Modulation.cpp
    src/gui/ModPage.cpp
    src/gui/FxPage.cpp
    src/gui/Chrome.cpp
    src/gui/PrePanels.cpp
    src/gui/ProcessStack.cpp)

target_include_directories(MADIZER PUBLIC src)

# ソースは UTF-8（日本語のコメントを含む）。MSVC は指定しないと Shift_JIS として読む。
if(MSVC)
    target_compile_options(MADIZER PUBLIC /utf-8)
endif()

target_compile_definitions(MADIZER PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(MADIZER
    PRIVATE
        world
        signalsmith-stretch
        juce::juce_dsp
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- テスト ----
include(FetchContent)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1)
FetchContent_MakeAvailable(Catch2)

add_executable(madizer_tests
    tests/SmokeTests.cpp
    tests/CoreTests.cpp
    tests/ProcessorTests.cpp
    tests/BindingTests.cpp
    tests/GuiTests.cpp
    tests/FocusTests.cpp
    tests/AnalysisTests.cpp
    tests/EnvScaleTests.cpp
    tests/SampleModelTests.cpp
    tests/ModulationTests.cpp
    tests/EngineModulationTests.cpp
    tests/LayerTests.cpp
    tests/LfoShapeTests.cpp
    tests/PreChainTests.cpp
    tests/PreLinksTests.cpp
    tests/PreProcessTests.cpp
    tests/SnapshotTool.cpp
    tests/BenchTool.cpp
    tests/RenderTool.cpp
    tests/LabTests.cpp
    tools/lab/LabRender.cpp
    tools/lab/LabHarmor.cpp
    tools/lab/LabLoop.cpp
    tools/lab/LabSustain.cpp)

target_link_libraries(madizer_tests PRIVATE MADIZER Catch2::Catch2WithMain signalsmith-stretch)
target_include_directories(madizer_tests PRIVATE src tools $<TARGET_PROPERTY:MADIZER,INCLUDE_DIRECTORIES>)
target_compile_definitions(madizer_tests PRIVATE $<TARGET_PROPERTY:MADIZER,COMPILE_DEFINITIONS>)

# ---- 聞き比べの Lab（試験用のアプリ。設計書 docs/superpowers/specs/2026-12-15-method-lab-design.md）----
add_executable(madizer_lab WIN32
    tools/lab/LabMain.cpp
    tools/lab/LabRender.cpp
    tools/lab/LabHarmor.cpp
    tools/lab/LabLoop.cpp
    tools/lab/LabSustain.cpp)
target_link_libraries(madizer_lab PRIVATE MADIZER signalsmith-stretch)
target_include_directories(madizer_lab PRIVATE src $<TARGET_PROPERTY:MADIZER,INCLUDE_DIRECTORIES>)
target_compile_definitions(madizer_lab PRIVATE $<TARGET_PROPERTY:MADIZER,COMPILE_DEFINITIONS> JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

include(CTest)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
catch_discover_tests(madizer_tests)
