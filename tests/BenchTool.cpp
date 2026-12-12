#include <catch2/catch_test_macros.hpp>

#include "TestSignals.h"
#include "core/Analysis.h"
#include "plugin/Parameters.h"
#include "core/Wavetable.h"
#include "core/Engine.h"
#include "core/MaterialPool.h"
#include "core/LoopCandidates.h"
#include "core/PitchTracking.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

#include <iostream>
#include <map>

#if JUCE_WINDOWS
 #define NOMINMAX
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
#endif

// 描画と A/B の切り替えにかかる時間を測る道具。ふだんは実行しない（[.] のタグ）。
// 使い方：Release で madizer_tests "[bench]"。読み方は docs/design/10-gui.md §3.12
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

    // 同じ画面をソフトウェア描画で描いたとき（JUCE 8 の Windows の既定は Direct2D）
    juce::Image softImage(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true, juce::SoftwareImageType());
    const auto paintSoft = [&] {
        juce::Graphics g(softImage);
        editor.paintEntireComponent(g, true);
    };
    paintSoft();
    std::cout << "whole window paint (software): " << averageMs(5, paintSoft) << " ms\n";
    editor.showPage(1);
    paintSoft();
    std::cout << "whole window paint (software, PRE): " << averageMs(5, paintSoft) << " ms\n";
    editor.showPage(2);   // MOD ページ（2026-12-10。大きな LFO の線に光を重ねる）
    paintSoft();
    std::cout << "whole window paint (software, MOD): " << averageMs(5, paintSoft) << " ms\n";
    editor.showPage(3);   // FX ページ（2026-12-10）
    paintSoft();
    std::cout << "whole window paint (software, FX): " << averageMs(5, paintSoft) << " ms\n";
    editor.showPage(0);
    std::cout << "env area paint (software): " << averageMs(5, [&] {
        juce::Graphics g(softImage);
        g.reduceClipRegion(editor.getLocalArea(findById(editor, "env")->getParentComponent(), findById(editor, "env")->getBounds()));
        editor.paintEntireComponent(g, true);
    }) << " ms\n";

    // ENV のグラフのあたりだけを描き直す（ドラッグ中の 1 フレームに近い）
    auto* env = findById(editor, "env");
    const auto envArea = editor.getLocalArea(env->getParentComponent(), env->getBounds());
    std::cout << "env area paint: " << averageMs(5, [&] {
        juce::Graphics g(image);
        g.reduceClipRegion(envArea);
        editor.paintEntireComponent(g, true);
    }) << " ms\n";

    // 部品ごとに、自分の paint だけ（子を除く）の時間を測り、遅い順に出す
    std::vector<std::pair<double, juce::String>> perComponent;
    std::function<void(juce::Component&, juce::String)> walk = [&](juce::Component& c, juce::String path) {
        const auto name = path + "/" + (c.getComponentID().isNotEmpty() ? c.getComponentID()
                                                                         : juce::String(typeid(c).name()).fromLastOccurrenceOf(" ", false, false));
        if (c.getWidth() > 0 && c.getHeight() > 0 && (c.isVisible() || &c == &editor))
        {
            juce::Image local(juce::Image::ARGB, c.getWidth(), c.getHeight(), true);
            // 文脈を作って閉じる決まった時間（Direct2D で約 0.8 ms）を除くため、1 つの文脈で 20 回描いてならす
            const auto ms = averageMs(1, [&] {
                juce::Graphics g(local);
                for (int i = 0; i < 20; ++i)
                    c.paint(g);
            }) / 20.0;
            perComponent.emplace_back(ms, name + " (" + juce::String(c.getWidth()) + "x" + juce::String(c.getHeight()) + ")");
            for (auto* child : c.getChildren())
                walk(*child, name);
        }
    };
    walk(editor, "");
    std::sort(perComponent.begin(), perComponent.end(), [](auto& a, auto& b) { return a.first > b.first; });
    double total = 0.0;
    std::map<juce::String, std::pair<int, double>> byKind;   // 部品の種類ごとの数と合計
    for (auto& [ms, name] : perComponent)
    {
        total += ms;
        auto kind = name.fromLastOccurrenceOf("/", false, false).upToFirstOccurrenceOf(" ", false, false);
        byKind[kind].first++;
        byKind[kind].second += ms;
    }
    std::cout << "components: " << perComponent.size() << ", sum of own paints: " << total << " ms\n";
    for (auto& [kind, v] : byKind)
        if (v.second > 0.5)
            std::cout << "  kind " << kind << ": " << v.first << " pcs, " << v.second << " ms\n";
    for (size_t i = 0; i < std::min<size_t>(25, perComponent.size()); ++i)
        std::cout << "  " << juce::String(perComponent[i].first, 2) << " ms  " << perComponent[i].second << "\n";

#if JUCE_WINDOWS
    // 実際の窓：画面に出してメッセージを回し、毎回描き直しを頼んで、1 回の描画の間隔を測る。
    // Direct2D の窓は画面の更新（60 Hz なら 16.7 ms）に合わせて描くので、間隔が 16.7 ms 前後なら間に合っている。
    {
        struct Probe : juce::Component
        {
            std::vector<double> times;
            void paint(juce::Graphics& g) override
            {
                times.push_back(juce::Time::getMillisecondCounterHiRes());
                g.fillAll(juce::Colours::black);
            }
        } probe;
        editor.addAndMakeVisible(probe);
        probe.setBounds(0, 0, 1, 1);
        editor.addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        editor.setVisible(true);

        const auto pump = [](double ms, const std::function<void()>& eachTurn) {
            const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
            while (juce::Time::getMillisecondCounterHiRes() < end)
            {
                eachTurn();
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                Sleep(1);
            }
        };
        const auto frameMs = [&](const char* what, const std::function<void()>& invalidate) {
            pump(300.0, [&] { probe.repaint(); });   // 落ち着かせる
            probe.times.clear();
            pump(1500.0, [&] { invalidate(); probe.repaint(); });
            const auto& t = probe.times;
            const double avg = t.size() > 1 ? (t.back() - t.front()) / (double) (t.size() - 1) : -1.0;
            double worst = 0.0;
            for (size_t i = 1; i < t.size(); ++i)
                worst = std::max(worst, t[i] - t[i - 1]);
            std::cout << "real window, " << what << ": " << avg << " ms per frame (worst " << worst << " ms, " << t.size() << " frames)\n";
        };
        frameMs("probe only", [] {});
        frameMs("env area", [&] { env->repaint(); });
        auto* lfoGraph = findById(editor, "lfo-graph");
        frameMs("lfo graph", [&] { lfoGraph->repaint(); });
        auto* wave = findById(editor, "waveform");
        frameMs("waveform", [&] { wave->repaint(); });
        frameMs("whole window", [&] { editor.repaint(); });

        // PRE ページを開いた状態（倍音の棒とピッチの曲線を描く。2026-12-08 の PRE の見本）
        editor.showPage(1);
        frameMs("whole window (PRE)", [&] { editor.repaint(); });
        auto* analysis = findById(editor, "pre-analysis");
        frameMs("pre analysis", [&] { analysis->repaint(); });
        editor.showPage(0);

        int abSlot = 0;
        frameMs("A/B switch every turn", [&] { editor.switchAb(abSlot = 1 - abSlot); });

        // 測り方の確かめ：ソフトウェア描画に切り替えると、画面全体の描き直しは間に合わなくなるはず
        if (auto* peer = editor.getPeer(); peer != nullptr && peer->getAvailableRenderingEngines().size() > 1)
        {
            peer->setCurrentRenderingEngine(0);
            frameMs("whole window (software renderer)", [&] { editor.repaint(); });
        }
        editor.removeFromDesktop();
        editor.removeChildComponent(&probe);
    }
#endif

    int slot = 0;
    std::cout << "A/B switch (state only): " << averageMs(4, [&] { editor.switchAb(slot = 1 - slot); }) << " ms\n";

    // 切り替えのあと、描き直しが必要になる範囲（画面全体なら、上の全体の描画の時間がかかる）
    editor.switchAb(slot = 1 - slot);
    std::cout << "A/B switch + whole repaint: " << averageMs(2, [&] {
        editor.switchAb(slot = 1 - slot);
        paintAll();
    }) << " ms\n";
}

// 解析の速さ（02 §6 の比較）。10 秒・60 秒のビブラートつきのこぎり波、44.1 kHz
TEST_CASE("measure pitch tracking", "[.][bench]")
{
    for (const double seconds : { 10.0, 60.0 })
    {
        const auto x = testsignals::sawtooth(220.0, seconds, 44100.0, 50.0, 5.0);
        for (const auto method : { madizer::PitchMethod::harvest, madizer::PitchMethod::yin })
        {
            const auto ms = averageMs(1, [&] {
                madizer::trackPitch(method, x.data(), (int) x.size(), 44100.0, 0.005, 50.0, 1100.0);
            });
            std::cout << (method == madizer::PitchMethod::harvest ? "Harvest " : "YIN ") << seconds << " s: " << ms << " ms\n";
        }
    }
}

// 解析全体の速さ（ピッチ・音量・発音の頭・周期の位置・包絡）
TEST_CASE("measure whole analysis", "[.][bench]")
{
    for (const double seconds : { 10.0, 60.0 })
    {
        const auto x = testsignals::sawtooth(220.0, seconds, 44100.0, 50.0, 5.0);
        juce::AudioBuffer<float> buffer(1, (int) x.size());
        buffer.copyFrom(0, 0, x.data(), (int) x.size());
        for (const auto method : { madizer::PitchMethod::harvest, madizer::PitchMethod::yin })
        {
            madizer::AnalysisSettings settings;
            settings.pitch = method;
            madizer::AnalysisPtr result;
            const auto ms = averageMs(1, [&] { result = madizer::analyse(buffer, 44100.0, settings); });
            std::cout << "analyse (" << (method == madizer::PitchMethod::harvest ? "Harvest" : "YIN") << ") " << seconds
                      << " s: " << ms << " ms, envelope " << result->envelopeDb.size() * sizeof(float) / 1048576.0 << " MB\n";
        }
    }
}

// ループ候補（メッセージスレッドで計算する。範囲全体、ビブラートつきのこぎり波）
TEST_CASE("measure loop candidates", "[.][bench]")
{
    for (const double seconds : { 10.0, 60.0 })
    {
        const auto x = testsignals::sawtooth(220.0, seconds, 44100.0, 50.0, 5.0);
        juce::AudioBuffer<float> buffer(1, (int) x.size());
        buffer.copyFrom(0, 0, x.data(), (int) x.size());
        const auto analysis = madizer::analyse(buffer, 44100.0, madizer::AnalysisSettings {});
        size_t count = 0;
        const auto ms = averageMs(1, [&] { count = madizer::findLoopCandidates(*analysis, 0, analysis->numSamples).size(); });
        std::cout << "loop candidates " << seconds << " s: " << ms << " ms (" << count << " kept)\n";
    }
}

// 再生方式ごとの CPU（1 秒を描く時間。44.1 kHz、ブロック 512）。8 音 × UNI 1 と、1 音 × UNI 16（110 Hz）
TEST_CASE("measure playback methods", "[.][bench]")
{
    const double fs = 44100.0;
    const auto x = testsignals::sawtooth(110.0, 3.0, fs, 30.0, 5.0);
    madizer::MaterialPool pool;
    juce::AudioBuffer<float> buffer(1, (int) x.size());
    buffer.copyFrom(0, 0, x.data(), (int) x.size());
    const auto id = pool.add("saw", {}, fs, buffer);
    auto analysis = madizer::analyse(pool.get(id)->audio, fs, madizer::AnalysisSettings {});
    // 再合成のモデル（残り）も作る：GRAIN の PERIOD の BREATH が声と息を分ける道を通るように（2026-12-12 夜）
    analysis = madizer::refinePitch(*analysis, madizer::PitchMethod::harvest, madizer::AnalysisSettings {}, {}, &pool.get(id)->audio);
    const auto table = madizer::makeWavetableFromAnalysis(*analysis);
    // つなぎあり（M5）：LFO 1 → FIN、LFO 2 → SHIFT、ENV 2 → CRS、MACRO 1 → LFO 1 の RATE
    auto links = std::make_shared<madizer::ModMap>();
    links->links = { { madizer::ModSource::lfo1, madizer::ModTarget::fin, 0.2f, true },
                     { (madizer::ModSource) ((int) madizer::ModSource::lfo1 + 1), madizer::ModTarget::shift, 0.3f, true },
                     { (madizer::ModSource) ((int) madizer::ModSource::env1 + 1), madizer::ModTarget::crs, 0.1f, false },
                     { madizer::ModSource::macro1, madizer::lfoTarget(0, 0), 0.3f, false } };
    for (const bool withLinks : { false, true })
    // 4 はリサンプル再生 ＋ STRETCH、5 は ＋ GRAIN の CLOUD（80 ms・50 粒/秒＝重なり 4）、6 は CLOUD の上限（500 ms・200 粒/秒）、
    // 7 は GRAIN の PERIOD（LAYERS 4・BREATH 50%・MELT 100 ms、2 オクターブ上のキー：周期が短いほど表を作る回数が多い）
    // 8・9 は PSOLA・Resynth の GRAIN の PERIOD（7 と同じ重い設定）、10・11 は PSOLA・Resynth の CLOUD（80 ms・50 粒/秒。2026-12-13）
    for (const int method : { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 })
        for (const auto [notes, unison] : { std::pair { 8, 1 }, std::pair { 16, 1 }, std::pair { 1, 16 }, std::pair { 8, 16 } })
        {
            madizer::Engine engine;
            engine.prepare(fs, 512);
            engine.setMaterial(pool.get(id));
            engine.setAnalysis(analysis);
            engine.setWavetable(0, table);
            engine.setMaxVoices(64);
            madizer::PlaybackSettings p;
            p.method = method == 8 || method == 10 ? madizer::PlaybackMethod::psola
                       : method == 9 || method == 11 ? madizer::PlaybackMethod::resynth
                       : method >= 4 ? madizer::PlaybackMethod::resample : (madizer::PlaybackMethod) method;
            p.stretch = method == 4;
            p.grain.on = method >= 5;
            p.grain.density = method == 6 ? 200.0f : 50.0f;
            p.grain.sizeMs = method == 6 ? 500.0f : 80.0f;
            p.grain.sprayMs = 10.0f;
            p.grain.period = method == 7 || method == 8 || method == 9;
            p.grain.periodSettings.layers = 4;
            p.grain.periodSettings.breath = 0.5f;
            p.grain.periodSettings.meltMs = 100.0f;
            engine.setPlayback(p);
            engine.setUnison({ unison, 0.3f, 0.5f, 0.0f });
            if (withLinks)
            {
                engine.setModMap(links);
                engine.setMacros({ 0.5f });
            }
            juce::MidiBuffer midi;
            for (int k = 0; k < notes; ++k)
                midi.addEvent(juce::MidiMessage::noteOn(1, (method >= 7 && method <= 9 ? 72 : 48) + k * 3, 1.0f), 0);
            juce::AudioBuffer<float> block(2, 512);
            // 平均のほかに、最初のブロック（鳴らし始め）と一番重いブロックの時間。512 サンプルは 11.6 ms
            double firstMs = 0.0, worstMs = 0.0;   // worstMs は最初のブロックを除く
            const auto ms = averageMs(1, [&] {
                for (int b = 0; b < (int) (fs / 512); ++b)
                {
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    engine.process(block, b == 0 ? midi : juce::MidiBuffer {});
                    const double blockMs = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - t0) * 1000.0;
                    if (b == 0)
                        firstMs = blockMs;
                    else
                        worstMs = std::max(worstMs, blockMs);
                }
            });
            std::cout << (withLinks ? "[4 links] " : "") << (method == 4 ? juce::String ("Resample+STRETCH") : method == 5 ? juce::String ("Resample+GRAIN") : method == 6 ? juce::String ("Resample+GRAIN max") : method == 7 ? juce::String ("GRAIN PERIOD") : method == 8 ? juce::String ("PSOLA+GRAIN PERIOD") : method == 9 ? juce::String ("Resynth+GRAIN PERIOD") : method == 10 ? juce::String ("PSOLA+GRAIN CLOUD") : method == 11 ? juce::String ("Resynth+GRAIN CLOUD") : madizer::params::playbackNames[method]) << " " << notes << " notes x UNI " << unison << ": " << ms
                      << " ms per second (" << ms / 10.0 << " % of real time), first block " << firstMs << " ms, worst later block " << worstMs << " ms\n";
        }
}

// タイムストレッチ 1 つの重さ：鳴らし始め（outputSeek）と、鳴っている間の 512 サンプル
#include "core/Stretcher.h"
TEST_CASE("measure one stretcher", "[.][bench]")
{
    const double fs = 44100.0;
    const auto x = testsignals::sawtooth(110.0, 3.0, fs, 30.0, 5.0);
    madizer::Stretcher s;
    s.prepare(fs);
    s.setTranspose(1.5);
    for (const bool formant : { false, true })
    {
        s.setFormant(1.0, formant, 0.0);
        const int n = s.startLength(1.0);
        auto fill = [&](int count, int from) {
            for (int c = 0; c < 2; ++c)
                std::copy(x.begin() + from, x.begin() + from + count, s.input(c));
        };
        const double startMs = averageMs(20, [&] { fill(n, 0); s.start(n); });
        int at = n;
        const double blockMs = averageMs(200, [&] {
            fill(512, at);
            s.process(512, 512);
            at = (at + 512) % (int) (x.size() - 1024);
        });
        std::cout << "one stretcher (formant compensation " << (formant ? "on" : "off") << "): start " << startMs << " ms (" << n
                  << " inputs, latency " << s.outputLatency() << "), steady 512 samples " << blockMs << " ms\n";
    }
}

#if JUCE_WINDOWS
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
TEST_CASE("measure stretcher memory", "[.][bench]")
{
    auto privateBytes = [] {
        PROCESS_MEMORY_COUNTERS_EX pmc {};
        GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &pmc, sizeof(pmc));
        return (double) pmc.PrivateUsage;
    };
    const double before = privateBytes();
    std::vector<madizer::Stretcher> many(64);
    for (auto& s : many)
        s.prepare(44100.0);
    std::cout << "stretcher memory: " << (privateBytes() - before) / 64.0 / 1024.0 << " KB each (44.1 kHz)\n";
}
#endif
