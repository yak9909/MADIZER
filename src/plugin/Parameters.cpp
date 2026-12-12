#include "plugin/Parameters.h"
#include "core/Ranges.h"

namespace madizer::params
{
namespace
{
std::unique_ptr<juce::AudioParameterFloat> number(const juce::String& id, const juce::String& name, float min, float max, float step,
                                                  float initial, const char* unit = "")
{
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name,
                                                       juce::NormalisableRange<float>(min, max, step), initial,
                                                       juce::AudioParameterFloatAttributes().withLabel(unit));
}

// ENV の時間：画面のつまみと同じ指数の形（ranges::envTime。真ん中が 500 ms、0 の近くが細かい）
std::unique_ptr<juce::AudioParameterFloat> time(const char* id, const char* name, float initial)
{
    const auto range = madizer::ranges::envTime<float>();
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, range, initial,
                                                       juce::AudioParameterFloatAttributes().withLabel("ms"));
}

std::unique_ptr<juce::AudioParameterFloat> ranged(const juce::String& id, const juce::String& name, juce::NormalisableRange<float> range,
                                                  float initial, const char* unit)
{
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, range, initial,
                                                       juce::AudioParameterFloatAttributes().withLabel(unit));
}

// グラニュラー（2026-12-12）。レイヤー 1 は名前に L を付けない
void addGrainParams(juce::AudioProcessorValueTreeState::ParameterLayout& layout, int layer)
{
    const auto id = [layer](const char* base) { return layerId(base, layer); };
    const auto name = [layer](const char* n) { return layer == 0 ? juce::String(n) : "L" + juce::String(layer + 1) + " " + n; };
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id(grain), 1 }, name("GRAIN"), false));
    layout.add(ranged(id(grainSize), name("GRAIN SIZE"), madizer::ranges::grainSize<float>(), 80.0f, "ms"));
    layout.add(ranged(id(grainDensity), name("GRAIN DENSITY"), madizer::ranges::grainDensity<float>(), 25.0f, "/s"));
    layout.add(ranged(id(grainSpray), name("GRAIN SPRAY"), madizer::ranges::grainSpray<float>(), 10.0f, "ms"));
    layout.add(ranged(id(grainPitch), name("GRAIN PITCH"), madizer::ranges::grainPitch<float>(), 0.0f, "ct"));
    layout.add(number(id(grainPan), name("GRAIN PAN"), 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id(grainSync), 1 }, name("GRAIN SYNC"), false));
    // PERIOD（2026-12-12 夜）。範囲と初期値は自分で決めた（05 §3.5）
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id(grainPeriod), 1 }, name("GRAIN PERIOD"), true));
    layout.add(number(id(grainRandom), name("GRAIN RANDOM"), 0.0f, 100.0f, 0.0f, 50.0f, "%"));
    layout.add(ranged(id(grainMelt), name("GRAIN MELT"), madizer::ranges::grainMelt<float>(), 0.0f, "ms"));
    layout.add(number(id(grainBreath), name("GRAIN BREATH"), 0.0f, 100.0f, 0.0f, 100.0f, "%"));
    layout.add(number(id(grainHuman), name("GRAIN HUMAN"), -100.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id(grainSeam), 1 }, name("GRAIN SEAM"), true));
    layout.add(number(id(grainSeamWidth), name("GRAIN SEAM WIDTH"), 2.0f, 100.0f, 0.0f, 25.0f, "%"));
    layout.add(number(id(grainLayers), name("GRAIN LAYERS"), 1.0f, 4.0f, 1.0f, 1.0f));
    layout.add(number(id(grainWidth), name("GRAIN WIDTH"), 0.0f, 100.0f, 0.0f, 50.0f, "%"));
}

// 再合成の倍音の数と残りの大きさ（2026-12-12 夜。Spinal の SPECT と同じ考え方。research/plugin-analysis.md §1-2）
void addResynthParams(juce::AudioProcessorValueTreeState::ParameterLayout& layout, int layer)
{
    const auto id = [layer](const char* base) { return layerId(base, layer); };
    const auto name = [layer](const char* n) { return layer == 0 ? juce::String(n) : "L" + juce::String(layer + 1) + " " + n; };
    layout.add(number(id(resynthHarmonics), name("HARMONICS"), 1.0f, 512.0f, 1.0f, 512.0f));
    layout.add(number(id(resynthNoise), name("NOISE"), 0.0f, 100.0f, 0.0f, 100.0f, "%"));
}

// レイヤー 2〜4 のパラメータ（M6）。範囲と初期値はレイヤー 1 と同じ。名前は "L2 OCT" など
void addLayerParams(juce::AudioProcessorValueTreeState::ParameterLayout& layout, int layer)
{
    const auto id = [layer](const char* base) { return layerId(base, layer); };
    const auto name = [layer](const char* n) { return "L" + juce::String(layer + 1) + " " + n; };
    layout.add(number(id(oct), name("OCT"), -4.0f, 4.0f, 1.0f, 0.0f));
    layout.add(number(id(sem), name("SEM"), -12.0f, 12.0f, 1.0f, 0.0f));
    layout.add(number(id(fin), name("FIN"), -100.0f, 100.0f, 1.0f, 0.0f, "ct"));
    layout.add(number(id(crs), name("CRS"), -64.0f, 64.0f, 0.0f, 0.0f));   // Serum 2 と同じ ±64 の刻みなし（2026-12-12 夜に測った）
    layout.add(number(id(vol), name("VOL"), -60.0f, 6.0f, 0.1f, 0.0f, "dB"));
    layout.add(number(id(pan), name("PAN"), -100.0f, 100.0f, 1.0f, 0.0f));
    layout.add(number(id(unison), name("UNISON"), 1.0f, 16.0f, 1.0f, 1.0f));
    layout.add(number(id(detune), name("DETUNE"), 0.0f, 100.0f, 0.0f, 50.0f, "%"));
    layout.add(number(id(spread), name("SPREAD"), 0.0f, 100.0f, 0.0f, 100.0f, "%"));
    layout.add(number(id(randomStart), name("RANDOM START"), 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { id(playback), 1 }, name("PLAYBACK"), playbackNames, 0));
    layout.add(number(id(speed), name("SPEED"), 0.0f, 400.0f, 0.0f, 100.0f, "%"));
    layout.add(number(id(formantKeep), name("FORMANT KEEP"), 0.0f, 100.0f, 0.0f, 100.0f, "%"));
    layout.add(number(id(formantShift), name("FORMANT SHIFT"), -24.0f, 24.0f, 0.0f, 0.0f, "st"));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { id(wave), 1 }, name("WAVE"), waveNames, 0));
    layout.add(number(id(frame), name("FRAME"), 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(number(id(scan), name("SCAN"), 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(number(id(blend), name("BLEND"), 0.0f, 100.0f, 0.0f, 75.0f, "%"));
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id(stretch), 1 }, name("STRETCH"), false));
    addGrainParams(layout, layer);
    addResynthParams(layout, layer);
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(number(oct, "OCT", -4.0f, 4.0f, 1.0f, 0.0f));
    layout.add(number(sem, "SEM", -12.0f, 12.0f, 1.0f, 0.0f));
    layout.add(number(fin, "FIN", -100.0f, 100.0f, 1.0f, 0.0f, "ct"));
    layout.add(number(crs, "CRS", -64.0f, 64.0f, 0.0f, 0.0f));   // Serum 2 と同じ ±64 の刻みなし（2026-12-12 夜に測った）
    layout.add(number(vol, "VOL", -60.0f, 6.0f, 0.1f, 0.0f, "dB"));
    layout.add(number(pan, "PAN", -100.0f, 100.0f, 1.0f, 0.0f));
    layout.add(time(attack, "ATTACK", 12.0f));
    layout.add(time(decay, "DECAY", 320.0f));
    layout.add(number(sustain, "SUSTAIN", 0.0f, 1.0f, 0.01f, 0.72f));
    layout.add(time(release, "RELEASE", 180.0f));
    layout.add(number(attackCurve, "ATTACK CURVE", -10.0f, 10.0f, 0.0f, 0.0f));
    layout.add(number(decayCurve, "DECAY CURVE", -10.0f, 10.0f, 0.0f, 0.0f));
    layout.add(number(releaseCurve, "RELEASE CURVE", -10.0f, 10.0f, 0.0f, 0.0f));
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { bendUp, 1 }, "BEND UP", 0, 48, 4));
    layout.add(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { bendDown, 1 }, "BEND DOWN", 0, 48, 4));
    layout.add(number(master, "MASTER", -60.0f, 6.0f, 0.1f, 0.0f, "dB"));
    juce::StringArray names;
    for (int n : voiceChoices)
        names.add(juce::String(n) + " V");
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { voices, 1 }, "VOICES", names, defaultVoiceChoice));
    layout.add(number(unison, "UNISON", 1.0f, 16.0f, 1.0f, 1.0f));
    layout.add(number(detune, "DETUNE", 0.0f, 100.0f, 0.0f, 50.0f, "%"));   // Serum 2 の初期（位置 0.5、一番外 35 セント）
    layout.add(number(spread, "SPREAD", 0.0f, 100.0f, 0.0f, 100.0f, "%"));   // Serum 2・Spinal の初期は 100%
    layout.add(number(randomStart, "RANDOM START", 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { playback, 1 }, "PLAYBACK", playbackNames, 0));
    layout.add(number(speed, "SPEED", 0.0f, 400.0f, 0.0f, 100.0f, "%"));
    layout.add(number(formantKeep, "FORMANT KEEP", 0.0f, 100.0f, 0.0f, 100.0f, "%"));
    layout.add(number(formantShift, "FORMANT SHIFT", -24.0f, 24.0f, 0.0f, 0.0f, "st"));
    layout.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { wave, 1 }, "WAVE", waveNames, 0));
    layout.add(number(frame, "FRAME", 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    layout.add(number(scan, "SCAN", 0.0f, 100.0f, 0.0f, 0.0f, "%"));
    for (int i = 0; i < 8; ++i)
        layout.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { macroId(i), 1 }, "MACRO " + juce::String(i + 1),
                                                               juce::NormalisableRange<float>(0.0f, 100.0f), 0.0f,
                                                               juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.add(number(blend, "BLEND", 0.0f, 100.0f, 0.0f, 75.0f, "%"));   // レイヤー 1（2026-12-12 に足した）
    layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { stretch, 1 }, "STRETCH", false));
    addGrainParams(layout, 0);   // レイヤー 1（2026-12-12 に足した）
    addResynthParams(layout, 0);
    for (int l = 1; l < numLayers; ++l)
        addLayerParams(layout, l);
    for (int l = 0; l < numLayers; ++l)   // オンオフ：レイヤー 1 だけ初期でオン
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { layerOnId(l), 1 }, "LAYER " + juce::String(l + 1) + " ON", l == 0));
    return layout;
}
} // namespace madizer::params
