#include "core/RegionMap.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
const RegionSpec* RegionMap::find(int note) const
{
    if (regions.empty())
        return nullptr;
    if (! sliced)
        return &regions.front();
    // 同じキーに複数あるときは最初のもの（選び方 §3.3 は M2 で）
    for (const auto& r : regions)
        if (r.key == note)
            return &r;
    return nullptr;
}

const RegionSpec* RegionMap::nearest(int note) const
{
    const RegionSpec* best = nullptr;
    double bestDistance = 0.0;
    for (const auto& r : regions)
    {
        if (r.pitchHz <= 0.0f)
            continue;
        const double midi = 69.0 + 12.0 * std::log2(r.pitchHz / 440.0) + r.tuneSemitones;
        const double distance = std::abs(midi - note);
        if (best == nullptr || distance < bestDistance)
        {
            best = &r;
            bestDistance = distance;
        }
    }
    return best;
}

double RegionMap::stretchRate(double source) const
{
    if (stretch.empty() || source >= stretch.back().first)
        return 1.0;
    // source を含む区間 [前の印, 次の印)。頭は (0, 0)
    const auto next = std::upper_bound(stretch.begin(), stretch.end(), source,
                                       [](double s, const std::pair<double, double>& p) { return s < p.first; });
    const auto [s1, p1] = *next;
    const double s0 = next == stretch.begin() ? 0.0 : std::prev(next)->first;
    const double p0 = next == stretch.begin() ? 0.0 : std::prev(next)->second;
    return s1 > s0 ? juce::jmax(0.01, (p1 - p0) / (s1 - s0)) : 1.0;
}

namespace
{
juce::var adsrToVar(const AdsrSettings& a)
{
    return juce::Array<juce::var> { a.attackSec, a.decaySec, a.sustainLevel, a.releaseSec, a.attackCurve, a.decayCurve,
                                    a.releaseCurve };
}

AdsrSettings adsrFromVar(const juce::var& v)
{
    AdsrSettings a;
    if (v.size() >= 7)
    {
        a.attackSec = v[0];
        a.decaySec = v[1];
        a.sustainLevel = v[2];
        a.releaseSec = v[3];
        a.attackCurve = v[4];
        a.decayCurve = v[5];
        a.releaseCurve = v[6];
    }
    return a;
}
} // namespace

juce::var toVar(const RegionMap& map)
{
    juce::Array<juce::var> list;
    for (const auto& r : map.regions)
        list.add(juce::Array<juce::var> { r.start, r.end, r.playStart, r.loopStart, r.loopEnd, (int) r.loop, r.trigger,
                                          r.exitLoopOnRelease, r.key, r.tuneSemitones, r.volumeDb, r.pan, r.envSet,
                                          r.pitchHz, r.loopFade });
    juce::Array<juce::var> steps;
    for (const auto& step : map.steps)
    {
        juce::Array<juce::var> slices;
        for (const int s : step)
            slices.add(s);
        steps.add(slices);
    }
    auto* o = new juce::DynamicObject();
    o->setProperty("sliced", map.sliced);
    o->setProperty("mode", (int) map.mode);
    o->setProperty("steps", steps);
    juce::Array<juce::var> marks;
    for (const auto& [s, p] : map.stretch)
        marks.addArray(juce::Array<juce::var> { s, p });
    o->setProperty("stretch", marks);
    if (map.grainZoneEnd > map.grainZoneStart)
        o->setProperty("grainZone", juce::Array<juce::var> { map.grainZoneStart, map.grainZoneEnd });
    o->setProperty("regions", list);
    o->setProperty("envB", adsrToVar(map.envB));
    return juce::var(o);
}

RegionMap regionMapFromVar(const juce::var& v)
{
    RegionMap map;
    map.sliced = (bool) v.getProperty("sliced", false);
    map.envB = adsrFromVar(v["envB"]);
    if (const auto* list = v["regions"].getArray())
        for (const auto& item : *list)
        {
            if (item.size() < 13)
                continue;
            RegionSpec r;
            r.start = (juce::int64) item[0];
            r.end = (juce::int64) item[1];
            r.playStart = (juce::int64) item[2];
            r.loopStart = (juce::int64) item[3];
            r.loopEnd = (juce::int64) item[4];
            r.loop = (RegionSpec::Loop) juce::jlimit(0, 2, (int) item[5]);
            r.trigger = item[6];
            r.exitLoopOnRelease = item[7];
            r.key = item[8];
            r.tuneSemitones = item[9];
            r.volumeDb = item[10];
            r.pan = item[11];
            r.envSet = item[12];
            if (item.size() > 13)
                r.pitchHz = item[13];
            if (item.size() > 14)   // 2026-12-13 より前の保存データにはない
                r.loopFade = juce::jlimit(0.0f, 1.0f, (float) item[14]);
            map.regions.push_back(r);
        }
    map.mode = (PlayMode) juce::jlimit(0, 2, (int) v.getProperty("mode", 0));
    if (const auto* steps = v["steps"].getArray())
        for (const auto& step : *steps)
        {
            std::vector<int> slices;
            if (const auto* list = step.getArray())
                for (const auto& s : *list)
                    slices.push_back((int) s);
            map.steps.push_back(slices);
        }
    if (const auto* marks = v["stretch"].getArray())
        for (int k = 0; k + 1 < marks->size(); k += 2)
            map.stretch.push_back({ (double) (*marks)[k], (double) (*marks)[k + 1] });
    if (const auto* zone = v["grainZone"].getArray(); zone != nullptr && zone->size() == 2)   // 前の保存データにはない
    {
        map.grainZoneStart = (double) (*zone)[0];
        map.grainZoneEnd = (double) (*zone)[1];
    }
    return map;
}
} // namespace madizer
