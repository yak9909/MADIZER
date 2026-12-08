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
    int sourceUid = 0;    // 写した元の処理（Paste Linked で元と同じ組にする。元が消えていたら、最初に貼った処理に替える）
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

// uid が 0 の処理に、next から順に振る。next は戻らない（消した処理の番号をほかの処理に使い回さない。
// 使い回すと、クリップボードの元の番号が別の処理を指してしまう）
inline void assignUids(const Chains& chains, int& next)
{
    next = std::max(next, newUid(chains));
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

// クリップボードの元の処理（消えていたら、または別の処理なら nullptr）
inline PreStep* pasteSource(const Chains& chains, const PreClipboard& clip)
{
    auto* source = findUid(chains, clip.sourceUid);
    return source != nullptr && source->op == clip.step.op ? source : nullptr;
}

// Paste Linked で貼る処理に付ける組：元の組（元が組でなければ作って元にも付ける）。元がなければ 0
inline int linkForPaste(const Chains& chains, const PreClipboard& clip)
{
    auto* source = pasteSource(chains, clip);
    if (source == nullptr)
        return 0;
    if (source->link == 0)
        source->link = newLink(chains);
    return source->link;
}
} // namespace prelinks
} // namespace madizer::gui
