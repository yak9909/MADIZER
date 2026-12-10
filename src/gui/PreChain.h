#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <vector>

// PRE ページの事前処理のチェーン（03、06。見本：docs/superpowers/specs/2026-12-08-pre-page-design.md）。
// 素材単位（SOURCE）とリージョン単位（SLICE）の 2 段（D-046）。音は処理しない見本のモデル。
// FX ページのボイスFX・マスターFX のチェーン（08、D-079）も同じ形で持つ（段 voiceFx・masterFx と FX の処理）
namespace madizer::gui
{
enum class PreStage { source, slice, voiceFx, masterFx };

enum class PreOp
{
    normalize, reverse, dcRemove, fade, pitchFlatten, harmonicEq, harmonicMorph, breath,
    // FX（08 §3.2。ボイスFX・マスターFX に置く）
    eq, filter, saturation, compressor, chorus, phaser, flanger, delay, reverb
};
inline constexpr PreOp lastPreOp = PreOp::reverb;

inline juce::String preOpName(PreOp op)
{
    switch (op)
    {
        case PreOp::normalize:     return "Normalize";
        case PreOp::reverse:       return "Reverse";
        case PreOp::dcRemove:      return "DC Remove";
        case PreOp::fade:          return "Fade";
        case PreOp::pitchFlatten:  return "Pitch Flatten";
        case PreOp::harmonicEq:    return "Harmonic EQ";
        case PreOp::harmonicMorph: return "Harmonic Morph";
        case PreOp::breath:        return "Breath";
        case PreOp::eq:            return "EQ";
        case PreOp::filter:        return "Filter";
        case PreOp::saturation:    return "Saturation";
        case PreOp::compressor:    return "Compressor";
        case PreOp::chorus:        return "Chorus";
        case PreOp::phaser:        return "Phaser";
        case PreOp::flanger:       return "Flanger";
        case PreOp::delay:         return "Delay";
        case PreOp::reverb:        return "Reverb";
    }
    return {};
}

// 段ごとに置ける処理（設計書の並び順）。Pitch Flatten はリージョンの代表ピッチに寄せるので SLICE だけ、
// DC Remove は素材全体の処理なので SOURCE だけ
inline std::vector<PreOp> allowedOps(PreStage stage)
{
    // ボイスFX・マスターFX：08 §3.2 で○か△のもの。ディレイ・リバーブはボイスでは△（離したあとの残響が切れる、重い）
    if (stage == PreStage::voiceFx || stage == PreStage::masterFx)
        return { PreOp::eq, PreOp::filter, PreOp::saturation, PreOp::compressor, PreOp::chorus,
                 PreOp::phaser, PreOp::flanger, PreOp::delay, PreOp::reverb };
    if (stage == PreStage::source)
        return { PreOp::normalize, PreOp::reverse, PreOp::dcRemove, PreOp::fade,
                 PreOp::harmonicEq, PreOp::harmonicMorph, PreOp::breath };
    return { PreOp::pitchFlatten, PreOp::normalize, PreOp::reverse, PreOp::fade,
             PreOp::harmonicEq, PreOp::harmonicMorph, PreOp::breath };
}

inline bool isAllowed(PreOp op, PreStage stage)
{
    const auto ops = allowedOps(stage);
    return std::find(ops.begin(), ops.end(), op) != ops.end();
}

struct PreStep
{
    PreOp op = PreOp::normalize;
    bool enabled = true;
    juce::var params;   // 処理ごとの設定（PreProcess.h の toVar の形）
    int uid = 0;        // PrePage の中で一意の番号（0 は未設定。PreLinks.h の assignUids で振る）
    int link = 0;       // Linked の組の番号（0 は Linked でない。D-073）
};

class PreChain
{
public:
    // 置けない処理なら false。足したら末尾に入る
    bool add(PreOp op, PreStage stage)
    {
        if (! isAllowed(op, stage))
            return false;
        steps.push_back({ op, true, {} });
        return true;
    }

    // index は 0〜size に押さえる。置けるかは呼ぶ側が isAllowed で確かめる
    void insert(int index, PreStep step)
    {
        index = juce::jlimit(0, size(), index);
        steps.insert(steps.begin() + index, std::move(step));
    }

    void remove(int index)
    {
        if (isValid(index))
            steps.erase(steps.begin() + index);
    }

    // to は 0〜size-1 に押さえる
    void move(int from, int to)
    {
        if (! isValid(from))
            return;
        to = juce::jlimit(0, size() - 1, to);
        auto s = steps[(size_t) from];
        steps.erase(steps.begin() + from);
        steps.insert(steps.begin() + to, std::move(s));
    }

    void setEnabled(int index, bool on)
    {
        if (isValid(index))
            steps[(size_t) index].enabled = on;
    }

    int size() const { return (int) steps.size(); }
    const PreStep& step(int i) const { return steps[(size_t) i]; }
    PreStep& step(int i) { return steps[(size_t) i]; }

    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (auto& s : steps)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("op", (int) s.op);
            o->setProperty("on", s.enabled);
            o->setProperty("params", s.params);
            o->setProperty("uid", s.uid);
            o->setProperty("link", s.link);
            list.add(juce::var(o));
        }
        return list;
    }

    void fromVar(const juce::var& v)
    {
        steps.clear();
        if (auto* list = v.getArray())
            for (auto& item : *list)
            {
                const int op = (int) item["op"];
                if (op < 0 || op > (int) lastPreOp)
                    continue;
                // uid・link のない前の保存データは 0（未設定・Linked でない）として読む
                steps.push_back({ (PreOp) op, (bool) item["on"], item["params"],
                                  (int) item.getProperty("uid", 0), (int) item.getProperty("link", 0) });
            }
    }

private:
    bool isValid(int i) const { return i >= 0 && i < size(); }

    std::vector<PreStep> steps;
};
} // namespace madizer::gui
