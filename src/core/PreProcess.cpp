#include "core/PreProcess.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
bool PreSpec::empty() const
{
    if (! source.empty())
        return false;
    for (const auto& [index, steps] : slices)
        if (! steps.empty())
            return false;
    return true;
}

juce::var PreSpec::toVar() const
{
    const auto list = [](const std::vector<PreStepSpec>& steps) {
        juce::Array<juce::var> out;
        for (const auto& s : steps)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("op", s.op);
            o->setProperty("params", s.params);
            out.add(juce::var(o));
        }
        return out;
    };
    auto* o = new juce::DynamicObject();
    o->setProperty("source", list(source));
    juce::Array<juce::var> sliceList;
    for (const auto& [index, steps] : slices)
        if (! steps.empty())
        {
            auto* item = new juce::DynamicObject();
            item->setProperty("slice", index);
            item->setProperty("steps", list(steps));
            sliceList.add(juce::var(item));
        }
    o->setProperty("slices", sliceList);
    return juce::var(o);
}

PreSpec PreSpec::fromVar(const juce::var& v)
{
    const auto steps = [](const juce::var& list) {
        std::vector<PreStepSpec> out;
        if (const auto* a = list.getArray())
            for (const auto& item : *a)
                out.push_back({ (int) item["op"], item["params"] });
        return out;
    };
    PreSpec spec;
    spec.source = steps(v["source"]);
    if (const auto* a = v["slices"].getArray())
        for (const auto& item : *a)
            spec.slices[(int) item["slice"]] = steps(item["steps"]);
    return spec;
}

bool PreSpec::operator==(const PreSpec& o) const
{
    return juce::JSON::toString(toVar(), true) == juce::JSON::toString(o.toVar(), true);
}

double preParam(const juce::var& params, const char* id, double initial)
{
    return params.hasProperty(id) ? (double) params[id] : initial;
}

namespace
{
// Normalize（03 §3.3）：範囲のピーク（全チャンネル）を TARGET dBFS に
void normalize(juce::AudioBuffer<float>& audio, const juce::var& params, int from, int to)
{
    const double target = juce::Decibels::decibelsToGain(juce::jlimit(-24.0, 0.0, preParam(params, "target", -1.0)));
    float peak = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        peak = std::max(peak, audio.getMagnitude(c, from, to - from));
    if (peak < 1.0e-6f)
        return;   // 無音は上げない
    const float gain = (float) (target / peak);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        audio.applyGain(c, from, to - from, gain);
}

void reverse(juce::AudioBuffer<float>& audio, int from, int to)
{
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        std::reverse(d + from, d + to);
    }
}

// DC Remove：4 Hz の 1 次の高域通過を前向き・後ろ向きにかける（位相を動かさない。端の立ち上がりは前後で打ち消し合う）
void dcRemove(juce::AudioBuffer<float>& audio, double sampleRate, int from, int to)
{
    const double r = std::exp(-2.0 * juce::MathConstants<double>::pi * 4.0 / sampleRate);
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        // 範囲の平均を先に引き、残りのゆっくりした動きを高域通過で取る（頭の過渡を小さくする）
        double mean = 0.0;
        for (int i = from; i < to; ++i)
            mean += d[i];
        mean /= std::max(1, to - from);
        const auto pass = [&](int start, int end, int step) {
            double x1 = d[start] - mean, y1 = 0.0;
            for (int i = start; i != end; i += step)
            {
                const double x = d[i] - mean;
                const double y = x - x1 + r * y1;
                x1 = x;
                y1 = y;
                d[i] = (float) (y + mean);
            }
        };
        pass(from, to, 1);
        pass(to - 1, from - 1, -1);
        for (int i = from; i < to; ++i)
            d[i] = (float) (d[i] - mean);
    }
}

// Fade：頭を IN、終わりを OUT の長さで。CURVE は −1〜1（0 で直線、正で始めがゆっくり＝指数に近い、負で始めが速い）
void fade(juce::AudioBuffer<float>& audio, double sampleRate, const juce::var& params, int from, int to)
{
    const int length = to - from;
    const int in = std::min(length, (int) std::lround(juce::jlimit(0.0, 2000.0, preParam(params, "in", 10.0)) * 0.001 * sampleRate));
    const int out = std::min(length - in, (int) std::lround(juce::jlimit(0.0, 2000.0, preParam(params, "out", 10.0)) * 0.001 * sampleRate));
    const double curve = juce::jlimit(-1.0, 1.0, preParam(params, "curve", 0.0) / 100.0);
    const double power = std::pow(4.0, curve);   // −1 で 0.25 乗、1 で 4 乗
    const auto shape = [power](double u) { return (float) std::pow(juce::jlimit(0.0, 1.0, u), power); };
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        for (int i = 0; i < in; ++i)
            d[from + i] *= shape((double) i / in);
        for (int i = 0; i < out; ++i)
            d[to - 1 - i] *= shape((double) i / out);
    }
}
} // namespace

void applyPreStep(juce::AudioBuffer<float>& audio, double sampleRate, const PreStepSpec& step, int from, int to)
{
    from = juce::jlimit(0, audio.getNumSamples(), from);
    to = juce::jlimit(from, audio.getNumSamples(), to);
    if (to - from < 2)
        return;
    switch ((PreOpId) step.op)
    {
        case PreOpId::normalize: normalize(audio, step.params, from, to); break;
        case PreOpId::reverse:   reverse(audio, from, to); break;
        case PreOpId::dcRemove:  dcRemove(audio, sampleRate, from, to); break;
        case PreOpId::fade:      fade(audio, sampleRate, step.params, from, to); break;
        // 段階 3〜5 で作る（今は素通し）
        case PreOpId::pitchFlatten:
        case PreOpId::harmonicEq:
        case PreOpId::harmonicMorph:
        case PreOpId::breath:    break;
    }
}

bool renderPre(juce::AudioBuffer<float>& audio, double sampleRate, const PreSpec& spec, const std::vector<RegionSpec>& regions,
               const std::function<bool()>& shouldStop)
{
    const auto stop = [&] { return shouldStop && shouldStop(); };
    const int n = audio.getNumSamples();
    for (const auto& step : spec.source)
    {
        if (stop())
            return false;
        applyPreStep(audio, sampleRate, step, 0, n);
    }
    for (const auto& [index, steps] : spec.slices)
    {
        if (index < 0 || index >= (int) regions.size())
            continue;
        const auto& r = regions[(size_t) index];
        const int from = (int) juce::jlimit<juce::int64>(0, n, r.start);
        const int to = (int) (r.end > r.start ? juce::jlimit<juce::int64>(0, n, r.end) : n);
        for (const auto& step : steps)
        {
            if (stop())
                return false;
            applyPreStep(audio, sampleRate, step, from, to);
        }
    }
    return true;
}
} // namespace madizer
