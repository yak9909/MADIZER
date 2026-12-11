#include "plugin/Parameters.h"

namespace madizer::params
{
namespace
{
std::unique_ptr<juce::AudioParameterFloat> number(const char* id, const char* name, float min, float max, float step,
                                                  float initial, const char* unit = "")
{
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name,
                                                       juce::NormalisableRange<float>(min, max, step), initial,
                                                       juce::AudioParameterFloatAttributes().withLabel(unit));
}

// ENV の時間：画面のつまみと同じく、真ん中が 500 ms
std::unique_ptr<juce::AudioParameterFloat> time(const char* id, const char* name, float initial)
{
    juce::NormalisableRange<float> range(0.0f, 10000.0f, 1.0f);
    range.setSkewForCentre(500.0f);
    return std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { id, 1 }, name, range, initial,
                                                       juce::AudioParameterFloatAttributes().withLabel("ms"));
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(number(oct, "OCT", -4.0f, 4.0f, 1.0f, 0.0f));
    layout.add(number(sem, "SEM", -12.0f, 12.0f, 1.0f, 0.0f));
    layout.add(number(fin, "FIN", -100.0f, 100.0f, 1.0f, 0.0f, "ct"));
    layout.add(number(crs, "CRS", -48.0f, 48.0f, 1.0f, 0.0f));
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
    layout.add(number(detune, "DETUNE", 0.0f, 100.0f, 0.0f, 20.0f, "%"));
    layout.add(number(spread, "SPREAD", 0.0f, 100.0f, 0.0f, 50.0f, "%"));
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
    return layout;
}
} // namespace madizer::params
