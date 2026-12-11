#include "core/RegionMap.h"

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
                                          r.exitLoopOnRelease, r.key, r.tuneSemitones, r.volumeDb, r.pan, r.envSet });
    auto* o = new juce::DynamicObject();
    o->setProperty("sliced", map.sliced);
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
            map.regions.push_back(r);
        }
    return map;
}
} // namespace madizer
