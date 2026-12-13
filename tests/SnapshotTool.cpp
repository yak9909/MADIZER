#include <catch2/catch_test_macros.hpp>

#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include "plugin/Parameters.h"
#include "NativePump.h"

// 本物の声を読み込んで、再生方式ごとの SAMPLE の見え方を書き出す（D-109）。ふだんは実行しない
TEST_CASE("write SAMPLE snapshots per playback method with a real voice", "[.][snapshot]")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.setSize(editor.getWidth(), editor.getHeight());
    const auto file = juce::File(__FILE__).getParentDirectory().getParentDirectory().getChildFile("external/World/test/vaiueo2d.wav");
    if (! file.existsAsFile())
        return;
    const auto dir = juce::File(juce::SystemStats::getEnvironmentVariable("MADIZER_SNAPSHOT_DIR",
                                                                         juce::File::getCurrentWorkingDirectory().getFullPathName()));
    dir.createDirectory();
    processor.loadMaterialFile(file, true, 0);
    processor.getAnalysisWorker().waitUntilIdle(60000);
    madizer::test::pumpMessages(40);
    auto& state = processor.getState();
    const auto set = [&](const char* id, float normalised) {
        if (auto* p = state.getParameter(madizer::params::layerId(id, 0)))
            p->setValueNotifyingHost(normalised);
    };
    auto& wave = editor.getMainPage().getWaveform();
    const auto write = [&](const juce::String& name) {
        madizer::test::pumpMessages(60);   // 画面の時計（方式ごとの重ね物を更新する。50 ms ごと）
        const auto image = wave.createComponentSnapshot(wave.getLocalBounds(), true, 1.0f);
        juce::FileOutputStream out(dir.getChildFile(name + ".png"));
        out.setPosition(0);
        out.truncate();
        juce::PNGImageFormat().writeImageToStream(image, out);
    };
    const char* names[] { "resample", "psola", "resynth", "wavetable" };
    for (int method = 0; method < 4; ++method)
    {
        set(madizer::params::playback, (float) method / 3.0f);
        write(juce::String("sample-") + names[method]);
    }
    set(madizer::params::playback, 0.0f);
    wave.setView(0.30f, 1.0f / 32.0f);
    write("sample-zoom-32");
    wave.setView(0.30f, 1.0f / 32.0f);
    wave.setView(0.30f, 0.004f);
    write("sample-zoom-max");
    wave.setView(0.0f, 1.0f);

    // PRE（D-110）：SOURCE に Normalize −12 dB と Fade（IN 200 ms）を入れ、作り終えてから PRE のページを撮る
    editor.getPrePage().loadState(juce::JSON::parse(
        R"({"source":[{"op":0,"on":true,"params":{"target":-12}},{"op":3,"on":true,"params":{"in":200,"out":50,"curve":0}}],"slices":[],"generation":0})"));
    for (int i = 0; i < 100 && (processor.isPreProcessing(0) || ! processor.isPreApplied(0) || processor.isAnalysing(0)); ++i)
    {
        madizer::test::pumpMessages(4);
        processor.getAnalysisWorker().waitUntilIdle(100);
    }
    madizer::test::pumpMessages(20);
    editor.showPage(1);
    madizer::test::pumpMessages(20);
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds(), true, 1.0f);
    juce::FileOutputStream out(dir.getChildFile("pre-real.png"));
    out.setPosition(0);
    out.truncate();
    juce::PNGImageFormat().writeImageToStream(image, out);
}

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

    // LAYER の GRAIN のページ（2026-12-12）
    editor.showPage(0);
    {
        auto& layer = editor.getMainPage().getLayerPanel();
        layer.showPage(1);
        layer.getGrain().setToggleState(true, juce::sendNotificationSync);
        write("page-0-grain");   // PERIOD（2026-12-12 夜。初期値）
        layer.getGrainPeriod().setToggleState(false, juce::sendNotificationSync);
        write("page-0-grain-cloud");
        layer.getGrainPeriod().setToggleState(true, juce::sendNotificationSync);
        // 再生方式ごとに SAMPLE に重ねるもの（⑦）。見本には解析がないので、作った値で描く
        using Overlay = madizer::gui::WaveformView::PlaybackOverlay;
        auto& wave = editor.getMainPage().getWaveform();
        Overlay zone;
        zone.mode = Overlay::grainZone;
        zone.zoneStart = 0.32f;
        zone.zoneEnd = 0.47f;
        wave.setPlaybackOverlay(zone);
        write("page-0-overlay-grainzone");
        Overlay grain;
        grain.mode = Overlay::grain;
        grain.spray = 0.03f;
        wave.setPlaybackOverlay(grain);
        write("page-0-overlay-grain");
        Overlay psola;
        psola.mode = Overlay::psola;
        for (int i = 0; i < 400; ++i)
            psola.marks.push_back((float) i / 400.0f);
        psola.frameStep = 1.0f / 300.0f;
        for (int i = 0; i < 300; ++i)
            psola.pitchHz.push_back((i / 50) % 2 == 0 ? (float) (200.0 + 30.0 * std::sin(i * 0.1)) : 0.0f);
        wave.setPlaybackOverlay(psola);
        write("page-0-overlay-psola");
        Overlay table;
        table.mode = Overlay::wavetable;
        for (int i = 0; i < 64; ++i)
            table.frames.push_back((float) i / 64.0f);
        wave.setPlaybackOverlay(table);
        write("page-0-overlay-wavetable");
        wave.setPlaybackOverlay({});
        layer.getGrain().setToggleState(false, juce::sendNotificationSync);
        layer.showPage(0);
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
    hub.dragging = {};

    // MOD ページ：上の接続の一覧と、LFO 1 を選んだ状態（10 §3.5.1）
    hub.matrix.connect("VELOCITY", "layer1.vol", 0.25);
    hub.matrix.find("MACRO 2", "lfo1.rate")->bypass = true;
    editor.showPage(2);
    if (auto* page = dynamic_cast<madizer::gui::ModPage*>(editor.findChildWithID("page-mod")))
        page->getSources().select("LFO 1");
    write("page-2-matrix");
    editor.showPage(0);

    // ループを探す範囲を引いて、3 番目の候補を選んだ状態（D-067）
    std::function<juce::Component*(juce::Component&)> findWaveform = [&](juce::Component& c) -> juce::Component* {
        if (c.getComponentID() == "waveform")
            return &c;
        for (auto* child : c.getChildren())
            if (auto* found = findWaveform(*child))
                return found;
        return nullptr;
    };
    if (auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findWaveform(editor)))
    {
        waveform->setSearchRange(0.36f, 0.42f);
        waveform->stepCandidate(+1);
        waveform->stepCandidate(+1);
    }
    write("page-0-search");
    // ループのフェード（D-108）：拡大して、30% のフェードの区間とつまみ
    if (auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findWaveform(editor)))
    {
        waveform->getLoopFade().getSlider().setValue(30.0, juce::sendNotificationSync);
        waveform->refresh();
        waveform->setView(0.33f, 0.12f);
        write("page-0-loopfade");
        waveform->setView(0.0f, 1.0f);
    }

    // 波形を拡大した状態（Ctrl ＋ホイール。10 §3.5.1）
    if (auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findWaveform(editor)))
    {
        waveform->setView(0.30f, 0.20f);
        write("page-0-zoomed");
        waveform->setView(0.0f, 1.0f);
    }

    // 範囲の伸び縮み（D-076）：選んでいるスライスに x2 の区間と x0.5 の区間、その間に選んだ範囲
    std::function<juce::Component*(juce::Component&)> findMain = [&](juce::Component& c) -> juce::Component* {
        if (c.getComponentID() == "page-main")
            return &c;
        for (auto* child : c.getChildren())
            if (auto* found = findMain(*child))
                return found;
        return nullptr;
    };
    auto* mainPage = dynamic_cast<madizer::gui::MainPage*>(findMain(editor));
    if (auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findWaveform(editor)); waveform != nullptr && mainPage != nullptr)
    {
        auto& model = mainPage->getModel();
        const int i = model.getSelected();
        const auto& r = model.region(i);
        const float w = r.end - r.start;
        // 伸び縮みの印：選んでいるスライスの中ほどに 2 つ付け、右の印を右へ動かす（間が伸び、うしろが押されて素材が長くなる）
        model.addStretchMarkers(r.start + w * 0.2f, r.start + w * 0.5f);
        model.moveStretchMarker(1, model.getStretchMarkers()[1].position + w * 0.3f);
        waveform->refresh();
        write("page-0-stretch");
        // あとの PNG に残さない
        model.removeStretchMarker(1);
        model.removeStretchMarker(0);
        waveform->refresh();
    }

    // PRE ページ（案 A）：Pitch Flatten を選んだ初めの状態と、Harmonic EQ を足して描いた状態
    std::function<juce::Component*(juce::Component&, const juce::String&)> findById =
        [&](juce::Component& c, const juce::String& id) -> juce::Component* {
        if (c.getComponentID() == id)
            return &c;
        for (auto* child : c.getChildren())
            if (auto* found = findById(*child, id))
                return found;
        return nullptr;
    };

    // ENV の区間のカーブ（D-077）：ATTACK を上へ、DECAY と RELEASE を下へ膨らませた形
    if (auto* graph = dynamic_cast<madizer::gui::EnvGraph*>(findById(editor, "env-graph")))
    {
        auto env = graph->getEnvelope();
        const auto saved = env;
        env.attackCurve = -3.0;
        env.decayCurve = -4.0;
        env.releaseCurve = -4.0;
        graph->setEnvelope(env);
        write("page-0-env-curve");
        graph->setEnvelope(saved);
    }

    editor.showPage(1);
    write("page-1-flatten");

    auto* sourceChain = dynamic_cast<madizer::gui::ChainPanel*>(findById(editor, "source-chain"));
    auto* stack = dynamic_cast<madizer::gui::ProcessStack*>(findById(editor, "pre-process"));
    if (sourceChain != nullptr && stack != nullptr)
    {
        sourceChain->addOp(madizer::gui::PreOp::harmonicEq);
        auto& step = sourceChain->getChain()->step(sourceChain->getChain()->size() - 1);
        madizer::gui::harmoniceq::Gains gains;
        for (int i = 0; i < madizer::gui::harmoniceq::count; ++i)
            gains.set(i, i < 3 ? 4.0f - 2.0f * (float) i : -3.0f * std::sqrt((float) i) + 2.0f * std::sin((float) i * 0.9f));
        step.params = gains.toVar();
        stack->rebuild();   // 帯は作るときに設定を読むので、書いたあとに作り直す
        write("page-1-eq");
    }

    // Linked（D-073）：スライスの Pitch Flatten を全スライスへ Linked で貼り、SOURCE の Normalize を Linked で複製した状態
    if (auto* page = dynamic_cast<madizer::gui::PrePage*>(findById(editor, "page-pre")))
    {
        page->copyStep(madizer::gui::PreStage::slice, 0);
        page->pasteToAllSlices(true);
        page->duplicateStep(madizer::gui::PreStage::source, 0, true);
        write("page-1-linked");
    }
}
