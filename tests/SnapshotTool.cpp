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

    const auto write = [&](const juce::String& name) {
        const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out(dir.getChildFile(name + ".png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(image, out);
    };

    for (int page = 0; page < 4; ++page)
    {
        editor.showPage(page);
        write("page-" + juce::String(page));
    }

    // モジュレーションをつないだ状態と、ドラッグ中の状態（10 §3.10）
    editor.showPage(0);
    auto& hub = editor.getModulationHub();
    hub.matrix.connect("ENV 2", "layer1.shift", 0.4);
    hub.matrix.connect("LFO 1", "layer1.shift", -0.3);
    hub.matrix.connect("MACRO 1", "master.volume", -0.5);
    hub.matrix.connect("LFO 1", "layer1.pan", 0.5);
    hub.matrix.find("LFO 1", "layer1.pan")->bipolar = true;
    hub.matrix.connect("MACRO 2", "lfo1.rate", 0.3);
    write("page-0-linked");

    hub.dragging = "LFO 2";
    write("page-0-dragging");
}
