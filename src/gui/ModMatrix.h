#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <vector>

// モジュレーションの接続の一覧（09 §3.4）。見本の画面で使う。本番ではエンジンのマトリクスに置き換える。
// ソースの名前："MACRO 1"〜"MACRO 8"、"ENV 1"〜"ENV 4"、"LFO 1"〜"LFO 6"
// つなぐ先の名前：つまみごとの名前（"layer.oct"、"lfo2.rate" など）
namespace madizer::gui
{
struct ModLink
{
    juce::String source, target;
    double amount = 0.5;   // -1〜1。パラメータの範囲に対する割合
    bool bipolar = false;  // 片側（0〜1 で動かす） / 両側（-1〜1 で動かす）
    bool bypass = false;
};

class ModMatrix
{
public:
    static constexpr double defaultAmount = 0.5;

    // ソースの持ち物のつまみの名前の頭（"LFO 2" → "lfo2."）。自分で自分を動かす接続は作らない
    static juce::String ownerPrefix(const juce::String& source)
    {
        return source.removeCharacters(" ").toLowerCase() + ".";
    }

    static bool canConnect(const juce::String& source, const juce::String& target)
    {
        return source.isNotEmpty() && target.isNotEmpty() && !target.startsWith(ownerPrefix(source));
    }

    // つなぐ。同じ組がすでにあれば何もしない。新しくつないだら true
    bool connect(const juce::String& source, const juce::String& target, double amount = defaultAmount)
    {
        if (!canConnect(source, target) || find(source, target) != nullptr)
            return false;
        links.push_back({ source, target, juce::jlimit(-1.0, 1.0, amount) });
        return true;
    }

    void remove(const juce::String& source, const juce::String& target)
    {
        links.erase(std::remove_if(links.begin(), links.end(),
                                   [&](const ModLink& l) { return l.source == source && l.target == target; }),
                    links.end());
    }

    void removeAllTo(const juce::String& target)
    {
        links.erase(std::remove_if(links.begin(), links.end(), [&](const ModLink& l) { return l.target == target; }),
                    links.end());
    }

    ModLink* find(const juce::String& source, const juce::String& target)
    {
        for (auto& l : links)
            if (l.source == source && l.target == target)
                return &l;
        return nullptr;
    }

    void setAmount(const juce::String& source, const juce::String& target, double amount)
    {
        if (auto* l = find(source, target))
            l->amount = juce::jlimit(-1.0, 1.0, amount);
    }

    std::vector<ModLink> linksTo(const juce::String& target) const
    {
        std::vector<ModLink> out;
        for (auto& l : links)
            if (l.target == target)
                out.push_back(l);
        return out;
    }

    std::vector<ModLink> linksFrom(const juce::String& source) const
    {
        std::vector<ModLink> out;
        for (auto& l : links)
            if (l.source == source)
                out.push_back(l);
        return out;
    }

    const std::vector<ModLink>& all() const { return links; }
    void clear() { links.clear(); }

    // ---- MOD ページの MATRIX から行の番号で編集する（10 §3.5.1） ----
    int size() const { return (int) links.size(); }
    ModLink* at(int index) { return juce::isPositiveAndBelow(index, size()) ? &links[(size_t) index] : nullptr; }

    // 行のソースとつなぐ先を変える。つなげない組（自分を動かす）や、ほかの行と同じ組になるときは何もしない
    bool relink(int index, const juce::String& source, const juce::String& target)
    {
        auto* link = at(index);
        if (link == nullptr || !canConnect(source, target))
            return false;
        if (auto* other = find(source, target); other != nullptr && other != link)
            return false;
        link->source = source;
        link->target = target;
        return true;
    }

    void removeAt(int index)
    {
        if (juce::isPositiveAndBelow(index, size()))
            links.erase(links.begin() + index);
    }

    // つまみの値（0〜1 の割合）と接続から、値が動く範囲を求める（輪で描く範囲）
    static juce::Range<double> sweep(double value, const ModLink& link)
    {
        if (link.bypass)
            return { value, value };
        const double a = link.amount;
        const double lo = link.bipolar ? value - std::abs(a) : juce::jmin(value, value + a);
        const double hi = link.bipolar ? value + std::abs(a) : juce::jmax(value, value + a);
        return { juce::jlimit(0.0, 1.0, lo), juce::jlimit(0.0, 1.0, hi) };
    }

    // A/B の切り替えで使う（09 は保存形式を決めていないので、見本の中だけの形）
    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (auto& l : links)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("source", l.source);
            o->setProperty("target", l.target);
            o->setProperty("amount", l.amount);
            o->setProperty("bipolar", l.bipolar);
            o->setProperty("bypass", l.bypass);
            list.add(juce::var(o));
        }
        return list;
    }

    void fromVar(const juce::var& v)
    {
        links.clear();
        if (auto* list = v.getArray())
            for (auto& item : *list)
                links.push_back({ item["source"].toString(), item["target"].toString(), (double) item["amount"],
                                  (bool) item["bipolar"], (bool) item["bypass"] });
    }

private:
    std::vector<ModLink> links;
};
} // namespace madizer::gui
