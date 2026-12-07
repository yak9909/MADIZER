#include <catch2/catch_test_macros.hpp>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <iostream>

// 描画と A/B の切り替えにかかる時間を測る道具。ふだんは実行しない（[.] のタグ）。
// 使い方：madizer_tests "[bench]"
namespace
{
juce::Component* findById(juce::Component& root, const juce::String& id)
{
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = findById(*child, id))
            return found;
    return nullptr;
}

template <typename Fn>
double averageMs(int times, Fn&& fn)
{
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < times; ++i)
        fn();
    return (juce::Time::getMillisecondCounterHiRes() - start) / times;
}
} // namespace

TEST_CASE("measure painting and A/B switching", "[.][bench]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);

    const auto paintAll = [&] {
        juce::Graphics g(image);
        editor.paintEntireComponent(g, true);
    };
    paintAll();
    std::cout << "whole window paint: " << averageMs(3, paintAll) << " ms\n";

    // ENV のグラフのあたりだけを描き直す（ドラッグ中の 1 フレームに近い）
    auto* env = findById(editor, "env");
    const auto envArea = editor.getLocalArea(env->getParentComponent(), env->getBounds());
    std::cout << "env area paint: " << averageMs(5, [&] {
        juce::Graphics g(image);
        g.reduceClipRegion(envArea);
        editor.paintEntireComponent(g, true);
    }) << " ms\n";

    int slot = 0;
    std::cout << "A/B switch (state only): " << averageMs(4, [&] { editor.switchAb(slot = 1 - slot); }) << " ms\n";

    // 切り替えのあと、描き直しが必要になる範囲（画面全体なら、上の全体の描画の時間がかかる）
    editor.switchAb(slot = 1 - slot);
    std::cout << "A/B switch + whole repaint: " << averageMs(2, [&] {
        editor.switchAb(slot = 1 - slot);
        paintAll();
    }) << " ms\n";
}
