#pragma once

#include "gui/PreChain.h"

#include <map>
#include <vector>

// Linked（値が同期した処理。D-073）の組の操作。設計書：docs/superpowers/specs/2026-12-09-pre-copy-linked-design.md
// 組は SOURCE とすべてのスライスのチェーンをまたぐので、関数はチェーンの一覧を受け取る。
// 同期するのは設定（params）だけ。オン・オフと並びの位置は処理ごとに別
namespace madizer::gui
{
// PRE の処理のクリップボード（プラグインの中だけ。A/B には入れない）
struct PreClipboard
{
    bool has = false;
    PreStep step;         // 写した処理
    int sourceUid = 0;    // 写した元の処理（Paste Linked で元と同じ組にする）
    int orphanLink = 0;   // 元が消えていたときに作った組（続けて貼った処理も同じ組にする）
};

namespace prelinks
{
using Chains = std::vector<PreChain*>;

template <typename Fn>
void forEachStep(const Chains& chains, Fn&& fn)
{
    for (auto* c : chains)
        if (c != nullptr)
            for (int i = 0; i < c->size(); ++i)
                fn(c->step(i));
}

inline int newUid(const Chains& chains)
{
    int largest = 0;
    forEachStep(chains, [&](PreStep& s) { largest = std::max(largest, s.uid); });
    return largest + 1;
}

inline int newLink(const Chains& chains)
{
    int largest = 0;
    forEachStep(chains, [&](PreStep& s) { largest = std::max(largest, s.link); });
    return largest + 1;
}

// uid が 0 の処理に、今の最大の次から順に振る
inline void assignUids(const Chains& chains)
{
    int next = newUid(chains);
    forEachStep(chains, [&](PreStep& s) {
        if (s.uid == 0)
            s.uid = next++;
    });
}

inline PreStep* findUid(const Chains& chains, int uid)
{
    PreStep* found = nullptr;
    if (uid != 0)
        forEachStep(chains, [&](PreStep& s) {
            if (found == nullptr && s.uid == uid)
                found = &s;
        });
    return found;
}

inline int linkCount(const Chains& chains, int link)
{
    int n = 0;
    if (link != 0)
        forEachStep(chains, [&](PreStep& s) { n += s.link == link ? 1 : 0; });
    return n;
}

// 設定を変えた処理の params を、同じ組のほかの処理に写す
inline void syncFrom(const Chains& chains, const PreStep& edited)
{
    if (edited.link == 0)
        return;
    forEachStep(chains, [&](PreStep& s) {
        if (s.link == edited.link && s.uid != edited.uid)
            s.params = edited.params;
    });
}

// 残りが 1 つになった組は外す（印が残らないように）
inline void dropLonely(const Chains& chains)
{
    std::map<int, int> counts;
    forEachStep(chains, [&](PreStep& s) {
        if (s.link != 0)
            ++counts[s.link];
    });
    forEachStep(chains, [&](PreStep& s) {
        if (s.link != 0 && counts[s.link] < 2)
            s.link = 0;
    });
}

// Paste Linked で貼る処理に付ける組。元があれば元の組（なければ作って元にも付ける）。
// 元が消えていれば、クリップボードに覚えた組（なければ作る）
inline int linkForPaste(const Chains& chains, PreClipboard& clip)
{
    if (auto* source = findUid(chains, clip.sourceUid))
    {
        if (source->link == 0)
            source->link = newLink(chains);
        return source->link;
    }
    if (clip.orphanLink == 0)
        clip.orphanLink = newLink(chains);
    return clip.orphanLink;
}
} // namespace prelinks
} // namespace madizer::gui
