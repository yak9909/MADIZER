#include <catch2/catch_test_macros.hpp>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

// 画面を PNG に書き出す道具。ふだんは実行しない（[.] のタグ）。
// 使い方：madizer_tests "[snapshot]"  → 環境変数 MADIZER_SNAPSHOT_DIR のフォルダに page-*.png を書く
TEST_CASE("write editor snapshots", "[.][snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    const auto dir = juce::File(juce::SystemStats::getEnvironmentVariable("MADIZER_SNAPSHOT_DIR",
                                                                         juce::File::getCurrentWorkingDirectory().getFullPathName()));
    dir.createDirectory();

    for (int page = 0; page < 4; ++page)
    {
        editor.showPage(page);
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out(dir.getChildFile("page-" + juce::String(page) + ".png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(image, out);
    }
}
