#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// モジュレーションのソースとつなぐ先の一覧（09 §3.1、10 §3.5.1 の MOD ページ）。見本の画面で使う。
// つなぐ先の名前は、各欄のつまみの setModTarget と同じ（テストで突き合わせる）。
namespace madizer::gui::modcatalog
{
struct Group
{
    juce::String name;
    juce::StringArray items;
};

// ソース：MACRO・ENV・LFO は MAIN と下段にもある。NOTE は演奏情報とランダム、ANALYSIS は解析データ（D-044）
inline std::vector<Group> sourceGroups()
{
    const auto numbered = [](const juce::String& prefix, int n) {
        juce::StringArray out;
        for (int i = 1; i <= n; ++i)
            out.add(prefix + " " + juce::String(i));
        return out;
    };
    return { { "MACRO", numbered("MACRO", 8) },
             { "ENV", numbered("ENV", 4) },
             { "LFO", numbered("LFO", 6) },
             { "NOTE", { "VELOCITY", "NOTE", "AFTERTOUCH", "MOD WHEEL", "PITCH BEND", "RANDOM" } },
             { "ANALYSIS", { "LOUDNESS", "PITCH DRIFT", "VOICED" } } };
}

inline juce::StringArray allSources()
{
    juce::StringArray out;
    for (auto& g : sourceGroups())
        out.addArray(g.items);
    return out;
}

struct Target
{
    juce::String id, label;   // id：つまみの名前（"layer1.shift"）、label：画面の名前（"SHIFT"）
};

struct TargetGroup
{
    juce::String name;   // "LAYER 1" など
    std::vector<Target> items;
};

// つなぐ先：ボイスとグローバルのつまみ（オフラインのつまみは入れない。マスター R-1）
inline std::vector<TargetGroup> targetGroups()
{
    std::vector<TargetGroup> out;
    for (int l = 1; l <= 4; ++l)
    {
        TargetGroup g { "LAYER " + juce::String(l), {} };
        const auto prefix = "layer" + juce::String(l) + ".";
        for (auto [id, label] : { std::pair { "speed", "SPEED" }, { "scan", "SCAN" }, { "frame", "WT POS" }, { "fin", "FIN" },
                                  { "crs", "CRS" }, { "keep", "KEEP" }, { "shift", "SHIFT" }, { "vol", "VOL" }, { "pan", "PAN" },
                                  { "detune", "DET" }, { "spread", "WIDTH" }, { "rand", "RAND" }, { "blend", "BLEND" },
                                  { "grainsize", "GRAIN SIZE" }, { "graindensity", "GRAIN DENSITY" }, { "grainspray", "GRAIN SPRAY" },
                                  { "grainpitch", "GRAIN PITCH" }, { "grainpan", "GRAIN PAN" } })
            g.items.push_back({ prefix + id, label });
        out.push_back(std::move(g));
    }
    for (int e = 1; e <= 4; ++e)
    {
        TargetGroup g { "ENV " + juce::String(e), {} };
        const auto prefix = "env" + juce::String(e) + ".";
        for (auto [id, label] : { std::pair { "attack", "ATTACK" }, { "decay", "DECAY" }, { "sustain", "SUSTAIN" }, { "release", "RELEASE" } })
            g.items.push_back({ prefix + id, label });
        out.push_back(std::move(g));
    }
    for (int f = 1; f <= 6; ++f)
    {
        TargetGroup g { "LFO " + juce::String(f), {} };
        const auto prefix = "lfo" + juce::String(f) + ".";
        for (auto [id, label] : { std::pair { "rate", "RATE" }, { "fade", "FADE IN" }, { "delay", "DELAY" } })
            g.items.push_back({ prefix + id, label });
        out.push_back(std::move(g));
    }
    out.push_back({ "GLOBAL", { { "master.volume", "MASTER VOL" }, { "glide", "GLIDE" } } });
    return out;
}

// 行に出す名前："LAYER 1 SHIFT"、"ENV 2 ATTACK"、"MASTER VOL"。一覧にない名前はそのまま
inline juce::String targetName(const juce::String& id)
{
    for (auto& g : targetGroups())
        for (auto& t : g.items)
            if (t.id == id)
                return g.name == "GLOBAL" ? t.label : g.name + " " + t.label;
    // FX のつまみ（"voicefx3.drive" → "VOICE FX 3 DRIVE"。番号は FX の uid。D-079）
    for (auto [prefix, name] : { std::pair { "voicefx", "VOICE FX " }, { "masterfx", "MASTER FX " } })
        if (id.startsWith(prefix))
            return name + id.fromFirstOccurrenceOf(prefix, false, false).upToFirstOccurrenceOf(".", false, false) + " "
                   + id.fromFirstOccurrenceOf(".", false, false).toUpperCase();
    return id;
}
} // namespace madizer::gui::modcatalog
