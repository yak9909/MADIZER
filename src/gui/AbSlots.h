#pragma once

#include <juce_core/juce_core.h>

// A/B（設定一式を 2 つ持って聞き比べる。10 §3.9）。状態の中身は呼ぶ側が作る（juce::var）。
namespace madizer::gui
{
class AbSlots
{
public:
    int getActive() const { return active; }

    // 今の状態を今のスロットにしまい、もう片方の状態を返す。
    // まだ一度も開いていないスロットは、今の状態の写しから始める。
    juce::var switchTo(int slot, const juce::var& current)
    {
        slot = juce::jlimit(0, 1, slot);
        slots[active] = current;
        active = slot;
        if (slots[slot].isVoid())
            slots[slot] = current;
        return slots[slot];
    }

    // COPY：今の状態を覚える。PASTE：覚えた状態を今のスロットに入れる（A を B へ写すときは、A で COPY、B で PASTE）
    void copy(const juce::var& current) { clipboard = current; }
    bool canPaste() const { return !clipboard.isVoid(); }
    juce::var paste()
    {
        slots[active] = clipboard;
        return clipboard;
    }

    // 保存用（D-080）：選んでいる組の番号と、2 つの組（選んでいる組は current で置き換える）
    juce::var toVar(const juce::var& current) const
    {
        auto* o = new juce::DynamicObject();
        o->setProperty("active", active);
        o->setProperty("slots", juce::Array<juce::var> { active == 0 ? current : slots[0], active == 1 ? current : slots[1] });
        return juce::var(o);
    }

    // 保存したものを戻し、選んでいる組の状態を返す（無ければ void）
    juce::var fromVar(const juce::var& v)
    {
        const auto* list = v["slots"].getArray();
        if (list == nullptr || list->size() != 2)
            return {};
        slots[0] = (*list)[0];
        slots[1] = (*list)[1];
        active = juce::jlimit(0, 1, (int) v["active"]);
        return slots[active];
    }

private:
    juce::var slots[2];
    juce::var clipboard;
    int active = 0;
};
} // namespace madizer::gui
