#pragma once

#include "gui/PreChain.h"

#include <vector>

// FX のつまみの一覧（08、D-079）。見本なので音は処理せず、値だけを持つ。
// 値は PreStep::params に { id: 値 } の形で入れる。つまみはモジュレーションでつなげる（ボイスFX はボイス、
// マスターFX はグローバル。マスター R-1）。1 つの FX のつまみは 4 つまで（PROCESS と同じ 56 px の列に 1 段で並べる）
namespace madizer::gui::fxparams
{
struct Param
{
    const char* id;
    const char* name;
    double min, max, initial;
    const char* suffix;
    int decimals;
    double skewMid;   // 0 ならまっすぐ。周波数・時間は真ん中の値を決めて曲げる
};

inline bool isFx(PreOp op)
{
    return (int) op >= (int) PreOp::eq;
}

inline std::vector<Param> paramsOf(PreOp op)
{
    switch (op)
    {
        // 事前処理（D-110。core/PreProcess と同じ id と初期値）。モジュレーションはできない（マスター R-1）
        case PreOp::normalize:
            return { { "target", "TARGET", -24.0, 0.0, -1.0, " dB", 1, 0.0 } };
        case PreOp::fade:
            return { { "in", "IN", 0.0, 2000.0, 10.0, " ms", 0, 100.0 }, { "out", "OUT", 0.0, 2000.0, 10.0, " ms", 0, 100.0 },
                     { "curve", "CURVE", -100.0, 100.0, 0.0, " %", 0, 0.0 } };
        case PreOp::eq:
            return { { "low", "LOW", -18.0, 18.0, 0.0, " dB", 1, 0.0 }, { "mid", "MID", -18.0, 18.0, 0.0, " dB", 1, 0.0 },
                     { "freq", "MID FREQ", 100.0, 8000.0, 1000.0, " Hz", 0, 1000.0 }, { "high", "HIGH", -18.0, 18.0, 0.0, " dB", 1, 0.0 } };
        case PreOp::filter:
            return { { "cutoff", "CUTOFF", 20.0, 20000.0, 8000.0, " Hz", 0, 1000.0 }, { "reso", "RESO", 0.0, 100.0, 10.0, " %", 0, 0.0 },
                     { "drive", "DRIVE", 0.0, 100.0, 0.0, " %", 0, 0.0 }, { "mix", "MIX", 0.0, 100.0, 100.0, " %", 0, 0.0 } };
        case PreOp::saturation:
            return { { "drive", "DRIVE", 0.0, 100.0, 30.0, " %", 0, 0.0 }, { "tone", "TONE", -100.0, 100.0, 0.0, "", 0, 0.0 },
                     { "mix", "MIX", 0.0, 100.0, 100.0, " %", 0, 0.0 } };
        case PreOp::compressor:
            return { { "threshold", "THRESH", -60.0, 0.0, -18.0, " dB", 1, 0.0 }, { "ratio", "RATIO", 1.0, 20.0, 4.0, ":1", 1, 4.0 },
                     { "attack", "ATTACK", 0.1, 100.0, 10.0, " ms", 1, 10.0 }, { "release", "RELEASE", 10.0, 1000.0, 120.0, " ms", 0, 120.0 } };
        case PreOp::chorus:
            return { { "rate", "RATE", 0.01, 10.0, 0.8, " Hz", 2, 1.0 }, { "depth", "DEPTH", 0.0, 100.0, 40.0, " %", 0, 0.0 },
                     { "mix", "MIX", 0.0, 100.0, 50.0, " %", 0, 0.0 } };
        case PreOp::phaser:
        case PreOp::flanger:
            return { { "rate", "RATE", 0.01, 10.0, 0.4, " Hz", 2, 1.0 }, { "depth", "DEPTH", 0.0, 100.0, 50.0, " %", 0, 0.0 },
                     { "feedback", "FEEDBACK", 0.0, 95.0, 30.0, " %", 0, 0.0 }, { "mix", "MIX", 0.0, 100.0, 50.0, " %", 0, 0.0 } };
        case PreOp::delay:
            return { { "time", "TIME", 1.0, 2000.0, 375.0, " ms", 0, 300.0 }, { "feedback", "FEEDBACK", 0.0, 95.0, 35.0, " %", 0, 0.0 },
                     { "tone", "TONE", -100.0, 100.0, 0.0, "", 0, 0.0 }, { "mix", "MIX", 0.0, 100.0, 25.0, " %", 0, 0.0 } };
        case PreOp::reverb:
            return { { "size", "SIZE", 0.0, 100.0, 60.0, " %", 0, 0.0 }, { "decay", "DECAY", 0.1, 20.0, 2.5, " s", 1, 2.5 },
                     { "damp", "DAMP", 0.0, 100.0, 40.0, " %", 0, 0.0 }, { "mix", "MIX", 0.0, 100.0, 25.0, " %", 0, 0.0 } };
        default:
            return {};
    }
}

// params の読み書き。ない値は初期値
inline double valueOf(const juce::var& params, const Param& p)
{
    return params.hasProperty(p.id) ? (double) params[p.id] : p.initial;
}

inline juce::var withValue(const juce::var& params, const Param& p, double value)
{
    auto* o = new juce::DynamicObject();
    if (auto* old = params.getDynamicObject())
        for (auto& prop : old->getProperties())
            o->setProperty(prop.name, prop.value);
    o->setProperty(p.id, value);
    return juce::var(o);
}

// つなぐ先の名前：ボイスFX は "voicefx<番号>.<id>"、マスターFX は "masterfx<番号>.<id>"。番号は処理の uid
inline juce::String modTarget(PreStage stage, int uid, const Param& p)
{
    return (stage == PreStage::voiceFx ? "voicefx" : "masterfx") + juce::String(uid) + "." + p.id;
}

inline bool isFxTarget(const juce::String& target)
{
    return target.startsWith("voicefx") || target.startsWith("masterfx");
}
} // namespace madizer::gui::fxparams
