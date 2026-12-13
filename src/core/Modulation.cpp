#include "core/Modulation.h"
#include "core/Ranges.h"

#include <cmath>

namespace madizer
{
namespace
{
const juce::StringArray& noteSourceNames()
{
    static const juce::StringArray names { "VELOCITY", "NOTE", "AFTERTOUCH", "MOD WHEEL", "PITCH BEND", "RANDOM",
                                           "LOUDNESS", "PITCH DRIFT", "VOICED" };
    return names;
}

const juce::StringArray& targetIds()
{
    // ModTarget の順
    static const juce::StringArray ids = [] {
        juce::StringArray out;
        for (int l = 1; l <= 4; ++l)
            for (auto* knob : { "fin", "crs", "vol", "pan", "keep", "shift", "speed", "frame", "scan", "detune", "spread", "rand", "blend",
                                "grainsize", "graindensity", "grainspray", "grainpitch", "grainpan" })
                out.add("layer" + juce::String(l) + "." + knob);
        out.add("master.volume");
        for (int e = 1; e <= 4; ++e)
            for (auto* stage : { "attack", "decay", "sustain", "release" })
                out.add("env" + juce::String(e) + "." + stage);
        for (int l = 1; l <= 6; ++l)
            for (auto* knob : { "rate", "fade", "delay" })
                out.add("lfo" + juce::String(l) + "." + knob);
        jassert(out.size() == modTargetCount);
        return out;
    }();
    return ids;
}

juce::NormalisableRange<float> skewedAround(float start, float end, float centre)
{
    juce::NormalisableRange<float> r(start, end);
    r.setSkewForCentre(centre);
    return r;
}

// サイン（画面の LfoShape::preset(sine) と同じく、上から始まらず真ん中から上へ）
float sineAt(double phase)
{
    return (float) (0.5 + 0.5 * std::sin(phase * juce::MathConstants<double>::twoPi));
}
} // namespace

juce::String modSourceName(ModSource s)
{
    const int i = (int) s;
    if (i <= (int) ModSource::macro8)
        return "MACRO " + juce::String(i + 1);
    if (i <= (int) ModSource::env4)
        return "ENV " + juce::String(i - (int) ModSource::env1 + 1);
    if (i <= (int) ModSource::lfo6)
        return "LFO " + juce::String(i - (int) ModSource::lfo1 + 1);
    return noteSourceNames()[i - (int) ModSource::velocity];
}

std::optional<ModSource> modSourceFromName(const juce::String& name)
{
    for (int i = 0; i < modSourceCount; ++i)
        if (modSourceName((ModSource) i) == name)
            return (ModSource) i;
    return std::nullopt;
}

juce::String modTargetId(ModTarget t)
{
    return targetIds()[(int) t];
}

std::optional<ModTarget> modTargetFromName(const juce::String& id)
{
    const int i = targetIds().indexOf(id);
    if (i < 0)
        return std::nullopt;
    return (ModTarget) i;
}

juce::NormalisableRange<float> modTargetRange(ModTarget t)
{
    if ((int) t <= (int) ModTarget::layerLast)   // レイヤー 2〜4 はレイヤー 1 と同じ範囲
        t = (ModTarget) ((int) t % layerKnobCount);
    switch (t)
    {
        case ModTarget::fin:    return { -100.0f, 100.0f };
        case ModTarget::crs:    return { -64.0f, 64.0f };
        case ModTarget::vol:    return { -60.0f, 6.0f };
        case ModTarget::pan:    return { -100.0f, 100.0f };
        case ModTarget::keep:   return { 0.0f, 100.0f };
        case ModTarget::shift:  return { -24.0f, 24.0f };
        case ModTarget::speed:  return { 0.0f, 400.0f };
        case ModTarget::frame:  return { 0.0f, 100.0f };
        case ModTarget::master: return { -60.0f, 6.0f };
        case ModTarget::scan:
        case ModTarget::detune:
        case ModTarget::spread:
        case ModTarget::rand:
        case ModTarget::blend:  return { 0.0f, 100.0f };
        case ModTarget::grainSize:    return ranges::grainSize<float>();
        case ModTarget::grainDensity: return ranges::grainDensity<float>();
        case ModTarget::grainSpray:   return ranges::grainSpray<float>();
        case ModTarget::grainPitch:   return ranges::grainPitch<float>();
        case ModTarget::grainPan:     return { 0.0f, 100.0f };
        default: break;
    }
    // ENV の時間（ms。画面のつまみと同じく真ん中が 500 ms）とサステイン、LFO の RATE（Hz。真ん中 2 Hz）・FADE IN・DELAY（ms）
    const int i = (int) t;
    if (i >= (int) ModTarget::envFirst && i <= (int) ModTarget::envLast)
        return (i - (int) ModTarget::envFirst) % 4 == 2 ? juce::NormalisableRange<float> { 0.0f, 1.0f }
                                                         : ranges::envTime<float>();
    if (i >= (int) ModTarget::lfoFirst && i <= (int) ModTarget::lfoLast)
        return (i - (int) ModTarget::lfoFirst) % 3 == 0 ? skewedAround(0.01f, 40.0f, 2.0f) : skewedAround(0.0f, 4000.0f, 500.0f);
    return { 0.0f, 1.0f };
}

// ---- LFO ----
LfoSpec::LfoSpec()
{
    for (int k = 0; k <= lfoTableSize; ++k)
        table[(size_t) k] = sineAt((double) k / lfoTableSize);
}

float LfoSpec::valueAt(double phase, bool once) const
{
    if (once && phase >= 1.0)
        return table[lfoTableSize];
    const double x = (phase - std::floor(phase)) * lfoTableSize;
    const int i = juce::jlimit(0, lfoTableSize - 1, (int) x);
    const float t = (float) (x - i);
    return table[(size_t) i] + (table[(size_t) i + 1] - table[(size_t) i]) * t;
}

double lfoDivisionBeats(int division)
{
    static constexpr std::array<double, 9> beats { 32.0, 16.0, 8.0, 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
    return beats[(size_t) juce::jlimit(0, (int) beats.size() - 1, division)];
}

double LfoSpec::frequencyOf(int timing, float rateHz, int division, double bpm)
{
    if (timing == hz)
        return juce::jmax(0.0, (double) rateHz);
    double beats = lfoDivisionBeats(division);
    if (timing == dotted)
        beats *= 1.5;
    else if (timing == triplet)
        beats *= 2.0 / 3.0;
    return juce::jmax(1.0, bpm) / 60.0 / beats;
}

// ---- 量 ----
std::array<float, modTargetCount> modOffsets(const ModMap& map, const ModSourceValues& values)
{
    std::array<float, modTargetCount> out {};
    for (const auto& l : map.links)
    {
        const auto s = (size_t) l.source;
        out[(size_t) l.target] += l.amount * (l.bipolar ? values.bi[s] : values.uni[s]);
    }
    return out;
}

float modulatedValue(ModTarget t, float base, float offset)
{
    if (offset == 0.0f)
        return base;
    const auto range = modTargetRange(t);
    return range.convertFrom0to1(juce::jlimit(0.0f, 1.0f, range.convertTo0to1(base) + offset));
}

// ---- 保存 ----
juce::var toVar(const ModMap& map)
{
    juce::Array<juce::var> links, lfos;
    for (const auto& l : map.links)
        links.add(juce::Array<juce::var> { modSourceName(l.source), modTargetId(l.target), l.amount, l.bipolar });
    for (const auto& f : map.lfos)
    {
        juce::Array<juce::var> table;
        for (float v : f.table)
            table.add(v);
        auto* o = new juce::DynamicObject();
        o->setProperty("table", table);
        o->setProperty("mode", f.mode);
        o->setProperty("timing", f.timing);
        o->setProperty("hz", f.rateHz);
        o->setProperty("division", f.division);
        o->setProperty("fade", f.fadeMs);
        o->setProperty("delay", f.delayMs);
        lfos.add(juce::var(o));
    }
    juce::Array<juce::var> envs;
    for (const auto& e : map.envs)
        envs.add(juce::Array<juce::var> { e.attackSec, e.decaySec, e.sustainLevel, e.releaseSec, e.attackCurve, e.decayCurve,
                                          e.releaseCurve });
    auto* o = new juce::DynamicObject();
    o->setProperty("links", links);
    o->setProperty("lfos", lfos);
    o->setProperty("envs", envs);
    if (map.hasPlayMode)
    {
        o->setProperty("mode", (int) map.mode);
        juce::Array<juce::var> stepList;
        for (const auto& step : map.steps)
        {
            juce::Array<juce::var> items;
            for (const auto& item : step)
                items.add(juce::Array<juce::var> { item.layer, item.slice });
            stepList.add(items);
        }
        o->setProperty("steps", stepList);
        o->setProperty("sequenceToKey", map.sequenceToKey);
    }
    if (map.hasEnvB)
    {
        const auto& e = map.envB;
        o->setProperty("envB", juce::Array<juce::var> { e.attackSec, e.decaySec, e.sustainLevel, e.releaseSec, e.attackCurve,
                                                        e.decayCurve, e.releaseCurve });
    }
    return juce::var(o);
}

ModMap modMapFromVar(const juce::var& v)
{
    ModMap map;
    if (auto* links = v["links"].getArray())
        for (const auto& item : *links)
        {
            const auto source = modSourceFromName(item[0].toString());
            const auto target = modTargetFromName(item[1].toString());
            if (source && target)
                map.links.push_back({ *source, *target, juce::jlimit(-1.0f, 1.0f, (float) (double) item[2]), (bool) item[3] });
        }
    if (auto* lfos = v["lfos"].getArray())
        for (int i = 0; i < juce::jmin(lfos->size(), (int) map.lfos.size()); ++i)
        {
            const auto& item = (*lfos)[i];
            auto& f = map.lfos[(size_t) i];
            if (auto* table = item["table"].getArray(); table != nullptr && table->size() == lfoTableSize + 1)
                for (int k = 0; k <= lfoTableSize; ++k)
                    f.table[(size_t) k] = juce::jlimit(0.0f, 1.0f, (float) (double) (*table)[k]);
            f.mode = juce::jlimit(0, 2, (int) item["mode"]);
            f.timing = juce::jlimit(0, 3, (int) item["timing"]);
            f.rateHz = (float) (double) item.getProperty("hz", 2.0);
            f.division = (int) item.getProperty("division", 5);
            f.fadeMs = (float) (double) item["fade"];
            f.delayMs = (float) (double) item["delay"];
        }
    if (auto* envs = v["envs"].getArray())
        for (int i = 0; i < juce::jmin(envs->size(), (int) map.envs.size()); ++i)
        {
            const auto& e = (*envs)[i];
            if (e.size() < 7)
                continue;
            const auto at = [&e](int k) { return (float) (double) e[k]; };
            map.envs[(size_t) i] = { at(0), at(1), at(2), at(3), at(4), at(5), at(6) };
        }
    if (v.hasProperty("mode"))
    {
        map.hasPlayMode = true;
        map.mode = (PlayMode) juce::jlimit(0, 2, (int) v["mode"]);
        map.sequenceToKey = (bool) v.getProperty("sequenceToKey", false);
        if (const auto* stepList = v["steps"].getArray())
            for (const auto& step : *stepList)
            {
                std::vector<StepSlice> items;
                if (const auto* list = step.getArray())
                    for (const auto& item : *list)
                        items.push_back({ (int) item[1], juce::jlimit(0, 3, (int) item[0]) });
                map.steps.push_back(std::move(items));
            }
    }
    if (const auto& e = v["envB"]; e.size() >= 7)
    {
        const auto at = [&e](int k) { return (float) (double) e[k]; };
        map.hasEnvB = true;
        map.envB = { at(0), at(1), at(2), at(3), at(4), at(5), at(6) };
    }
    return map;
}
} // namespace madizer
