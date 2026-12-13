#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "gui/Layout.h"
#include "gui/Palette.h"
#include "gui/PrePanels.h"
#include "gui/ProcessStack.h"
#include "plugin/PluginEditor.h"
#include "plugin/PluginProcessor.h"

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

void collectAll(juce::Component& root, juce::Array<juce::Component*>& out)
{
    out.add(&root);
    for (auto* child : root.getChildren())
        collectAll(*child, out);
}

juce::Rectangle<int> boundsInEditor(juce::Component& editor, juce::Component& c)
{
    return editor.getLocalArea(c.getParentComponent(), c.getBounds());
}

madizer::gui::Knob* findKnob(juce::Component& root, const juce::String& target)
{
    juce::Array<juce::Component*> all;
    collectAll(root, all);
    for (auto* c : all)
        if (auto* k = dynamic_cast<madizer::gui::Knob*>(c); k != nullptr && k->getModTarget() == target)
            return k;
    return nullptr;
}

void dropSource(madizer::gui::Knob& knob, const juce::String& source)
{
    const juce::DragAndDropTarget::SourceDetails details(juce::var("mod:" + source), nullptr, {});
    REQUIRE(knob.isInterestedInDragSource(details));
    knob.itemDropped(details);
}
} // namespace

TEST_CASE("every source has a drag handle (10 section 3.10)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    for (auto id : { "mod-handle-macro1", "mod-handle-macro8", "mod-handle-env1", "mod-handle-lfo1" })
    {
        INFO(id);
        REQUIRE(findById(editor, id) != nullptr);
    }
}

TEST_CASE("dropping a source on a knob connects them, and own knobs refuse their source")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& matrix = editor.getModulationHub().matrix;

    auto* shift = findKnob(editor, "layer1.vol");
    REQUIRE(shift != nullptr);
    dropSource(*shift, "ENV 2");
    dropSource(*shift, "MACRO 3");
    REQUIRE(matrix.linksTo("layer1.vol").size() == 2);

    auto* master = findKnob(editor, "master.volume");
    REQUIRE(master != nullptr);
    dropSource(*master, "LFO 1");
    REQUIRE(matrix.find("LFO 1", "master.volume") != nullptr);

    auto* lfoRate = findKnob(editor, "lfo1.rate");
    REQUIRE(lfoRate != nullptr);
    REQUIRE_FALSE(lfoRate->isInterestedInDragSource({ juce::var("mod:LFO 1"), nullptr, {} }));

    // オフラインのつまみ（SENS など）はつなげない（マスター R-1）
    juce::Array<juce::Component*> all;
    collectAll(editor, all);
    int targets = 0;
    for (auto* c : all)
        if (auto* k = dynamic_cast<madizer::gui::Knob*>(c); k != nullptr && k->getModTarget().isNotEmpty())
            ++targets;
    REQUIRE(targets >= 15);
}

TEST_CASE("A/B keeps two sets of settings, including modulation (10 section 3.9)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& matrix = editor.getModulationHub().matrix;
    auto* master = findKnob(editor, "master.volume");
    REQUIRE(master != nullptr);

    master->getSlider().setValue(-12.0, juce::sendNotificationSync);
    dropSource(*master, "MACRO 1");

    editor.switchAb(1);                       // B は A の写しから始まる
    REQUIRE(master->getSlider().getValue() == -12.0);
    REQUIRE(matrix.all().size() == 1);

    master->getSlider().setValue(-3.0, juce::sendNotificationSync);
    matrix.clear();

    editor.switchAb(0);
    REQUIRE(master->getSlider().getValue() == -12.0);
    REQUIRE(matrix.all().size() == 1);

    editor.switchAb(1);
    REQUIRE(master->getSlider().getValue() == -3.0);
    REQUIRE(matrix.all().empty());

    // B で COPY、A で PASTE：A が B と同じになる
    editor.copySettings();
    editor.switchAb(0);
    editor.pasteSettings();
    REQUIRE(master->getSlider().getValue() == -3.0);
    REQUIRE(matrix.all().empty());
}

TEST_CASE("A/B restores the slices and their loops")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findById(editor, "waveform"));
    REQUIRE(waveform != nullptr);
    const auto a = editor.captureState();

    editor.switchAb(1);
    auto& model = editor.getMainPage().getModel();
    const auto& region = model.region(model.getSelected());
    waveform->setSearchRange(region.start, region.end);   // 範囲を引いてから候補を選ぶ（D-067）
    waveform->stepCandidate(+1);
    waveform->stepCandidate(+1);
    const auto b = editor.captureState();
    REQUIRE_FALSE(juce::JSON::toString(a) == juce::JSON::toString(b));

    editor.switchAb(0);
    REQUIRE(juce::JSON::toString(editor.captureState()) == juce::JSON::toString(a));
    editor.switchAb(1);
    REQUIRE(juce::JSON::toString(editor.captureState()) == juce::JSON::toString(b));
}

TEST_CASE("the waveform view zooms within the whole sample and cannot scroll past either end")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findById(editor, "waveform"));
    REQUIRE(waveform != nullptr);

    REQUIRE(waveform->getViewStart() == 0.0f);
    REQUIRE(waveform->getViewLength() == 1.0f);

    waveform->setView(0.9f, 0.25f);   // 右の端を越える → 端に寄せる
    REQUIRE(waveform->getViewLength() == 0.25f);
    REQUIRE(waveform->getViewStart() == 0.75f);

    waveform->setView(-0.5f, 0.25f);  // 左の端を越える
    REQUIRE(waveform->getViewStart() == 0.0f);

    waveform->setView(0.5f, 0.0001f); // 拡大しすぎ → 一番拡大した大きさで止まる
    REQUIRE(waveform->getViewLength() == madizer::gui::WaveformView::minViewLength);

    waveform->setView(0.3f, 5.0f);    // 縮小しすぎ → 全体
    REQUIRE(waveform->getViewStart() == 0.0f);
    REQUIRE(waveform->getViewLength() == 1.0f);
}

TEST_CASE("macros sit in two rows of four and the keyboard gets the freed width")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    juce::Array<int> rows;
    for (int i = 1; i <= 8; ++i)
    {
        auto* knob = findById(editor, "macro-" + juce::String(i));
        REQUIRE(knob != nullptr);
        rows.addIfNotAlreadyThere(boundsInEditor(editor, *knob).getY());
    }
    REQUIRE(rows.size() == 2);

    const auto macros = boundsInEditor(editor, *findById(editor, "macros"));
    const auto bottom = boundsInEditor(editor, *findById(editor, "bottom"));
    REQUIRE(macros.getY() - bottom.getY() == 8);     // 上に見出しの行を置かない
    REQUIRE(macros.getHeight() == 96);
    REQUIRE(findById(editor, "keyboard")->getWidth() >= 720);
}

TEST_CASE("palette matches the values taken from reference image 4 (D-068)")
{
    using namespace madizer::gui;
    REQUIRE(palette::background == juce::Colour(0xff0b0c0f));
    REQUIRE(palette::panel == juce::Colour(0xff0f1013));
    REQUIRE(palette::raised == juce::Colour(0xff131519));
    REQUIRE(palette::outline == juce::Colour(0xff1e1f23));
    REQUIRE(palette::selection == juce::Colour(0xff393c4c));
    REQUIRE(palette::tabSelected == juce::Colour(0xff999db4));
    REQUIRE(palette::knobRing == juce::Colour(0xff818399));
    REQUIRE(palette::whiteKey == juce::Colour(0xff898aa1));
}

TEST_CASE("editor contains every panel of layout 1 (10 section 3.5)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    for (auto id : { "header", "tabs", "page-main", "page-pre", "page-mod", "page-fx",
                     "layers", "layer", "waveform", "slice", "env", "env-graph", "lfo", "lfo-graph", "sequence", "macros",
                     "bottom", "master", "ab" })
    {
        INFO(id);
        REQUIRE(findById(editor, id) != nullptr);
    }
}

TEST_CASE("switching tabs shows exactly one page")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    const juce::StringArray pages { "page-main", "page-pre", "page-mod", "page-fx" };
    REQUIRE(editor.getCurrentPage() == 0);

    for (int i = 0; i < pages.size(); ++i)
    {
        editor.showPage(i);
        REQUIRE(editor.getCurrentPage() == i);
        for (int j = 0; j < pages.size(); ++j)
            REQUIRE(findById(editor, pages[j])->isVisible() == (i == j));
    }
}

TEST_CASE("no component takes keyboard focus outside text entry (D-016)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    juce::Array<juce::Component*> all;
    collectAll(editor, all);
    REQUIRE(all.size() > 20);

    for (auto* c : all)
    {
        if (dynamic_cast<juce::TextEditor*>(c) != nullptr)
            continue; // 値・文字列の入力中だけ現れる入力欄
        INFO(c->getComponentID() << " " << typeid(*c).name());
        REQUIRE_FALSE(c->getWantsKeyboardFocus());
    }
}

TEST_CASE("main page panels fit in the window and do not overlap")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    const juce::StringArray ids { "header", "layers", "layer", "waveform", "slice", "env", "lfo", "sequence", "bottom" };
    juce::Array<juce::Rectangle<int>> rects;

    for (auto& id : ids)
    {
        auto* c = findById(editor, id);
        auto r = boundsInEditor(editor, *c);
        INFO(id << " " << r.toString());
        REQUIRE_FALSE(r.isEmpty());
        REQUIRE(editor.getLocalBounds().contains(r));
        rects.add(r);
    }

    for (int i = 0; i < rects.size(); ++i)
        for (int j = i + 1; j < rects.size(); ++j)
        {
            INFO(ids[i] << " / " << ids[j]);
            REQUIRE_FALSE(rects[i].intersects(rects[j]));
        }
}

TEST_CASE("page tabs sit in the header, and the macros in the bottom bar (10 section 3.5)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    REQUIRE(boundsInEditor(editor, *findById(editor, "header")).contains(boundsInEditor(editor, *findById(editor, "tabs"))));
    REQUIRE(boundsInEditor(editor, *findById(editor, "bottom")).contains(boundsInEditor(editor, *findById(editor, "macros"))));
}

TEST_CASE("panel edges and gaps are multiples of 8 (D-063)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    for (auto id : { "header", "tabs", "layers", "layer", "waveform", "slice", "env", "env-graph", "lfo", "sequence", "macros",
                     "bottom", "ab" })
    {
        const auto r = boundsInEditor(editor, *findById(editor, id));
        INFO(id << " " << r.toString());
        REQUIRE(r.getX() % 8 == 0);
        REQUIRE(r.getY() % 8 == 0);
        REQUIRE(r.getWidth() % 8 == 0);
        REQUIRE(r.getHeight() % 8 == 0);
    }

    // パネルどうしの間は 8（2026-12-08 に詰めた。D-069）
    const auto waveform = boundsInEditor(editor, *findById(editor, "waveform"));
    const auto slice = boundsInEditor(editor, *findById(editor, "slice"));
    const auto env = boundsInEditor(editor, *findById(editor, "env"));
    const auto layers = boundsInEditor(editor, *findById(editor, "layers"));
    REQUIRE(slice.getX() - waveform.getRight() == 8);
    REQUIRE(env.getY() - waveform.getBottom() == 8);
    REQUIRE(waveform.getX() - layers.getRight() == 8);

    // ENV と LFO は横に並び、間は 8（LFO は ENV の窓を短くして詰め込む）
    const auto lfo = boundsInEditor(editor, *findById(editor, "lfo"));
    REQUIRE(lfo.getX() - env.getRight() == 8);
    REQUIRE(lfo.getY() == env.getY());
    REQUIRE(lfo.getRight() == waveform.getRight());
}

TEST_CASE("the chain panel adds a process, selects it and removes the selection with it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain chain;
    ChainPanel panel("source-chain", "SOURCE CHAIN", PreStage::source);
    panel.setBounds(0, 0, 240, 400);
    panel.setChain(&chain);

    int changes = 0;
    panel.onChanged = [&changes] { ++changes; };
    panel.addOp(PreOp::normalize);
    panel.addOp(PreOp::reverse);
    REQUIRE(chain.size() == 2);
    REQUIRE(panel.getSelected() == 1);
    REQUIRE(changes == 2);

    panel.removeStep(1);
    REQUIRE(chain.size() == 1);
    REQUIRE(panel.getSelected() == -1);
}

TEST_CASE("a slice chain does not offer DC Remove")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain chain;
    ChainPanel panel("slice-chain", "SLICE CHAIN", PreStage::slice);
    panel.setBounds(0, 0, 264, 400);
    panel.setChain(&chain);
    panel.addOp(PreOp::dcRemove);
    REQUIRE(chain.size() == 0);
    REQUIRE(panel.getSelected() == -1);
}

TEST_CASE("dropping a dragged row outside the list puts it at an end")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain chain;
    ChainPanel panel("source-chain", "SOURCE CHAIN", PreStage::source);
    panel.setBounds(0, 0, 240, 400);
    panel.setChain(&chain);
    panel.addOp(PreOp::normalize);
    panel.addOp(PreOp::reverse);
    panel.addOp(PreOp::fade);

    // 差し込む位置：一覧より上は 0、下は末尾
    REQUIRE(panel.insertIndexAt(-100) == 0);
    REQUIRE(panel.insertIndexAt(9999) == 3);
    panel.moveStep(0, panel.insertIndexAt(9999));
    REQUIRE(chain.step(2).op == PreOp::normalize);
    REQUIRE(chain.size() == 3);
}

TEST_CASE("dragging across the harmonic bars draws each bar and stays in range")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    harmoniceq::Gains g;
    HarmonicEqEditor e;
    e.setBounds(0, 0, 640, 200);
    e.setGains(&g);
    REQUIRE(e.barAt(0) == 0);
    REQUIRE(e.barAt(639) == 31);
    REQUIRE(e.barAt(-50) == 0);
    REQUIRE(e.barAt(9999) == 31);
    // 欄の外までドラッグしても -24〜+12 dB に収まる
    REQUIRE(e.dbAt(-500) == harmoniceq::maxDb);
    REQUIRE(e.dbAt(5000) == harmoniceq::minDb);
}

TEST_CASE("a pitch flatten strip writes default settings into an empty step")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain slice;
    slice.add(PreOp::pitchFlatten, PreStage::slice);
    ProcessStack stack;
    stack.setBounds(0, 0, 744, 360);
    stack.setChains(nullptr, &slice, "SLICE 3");
    // 設定がまだない処理には初期値（CENTER・DRIFT 80 %）を書く
    pitchflatten::Params params;
    params.center = 0.0f;
    params.fromVar(slice.step(0).params);
    REQUIRE(params.center == 0.8f);
}

namespace
{
template <typename T>
T* findChildOfType(juce::Component& root)
{
    for (auto* child : root.getChildren())
    {
        if (auto* found = dynamic_cast<T*>(child))
            return found;
        if (auto* found = findChildOfType<T>(*child))
            return found;
    }
    return nullptr;
}

madizer::gui::ChainPanel& chainPanel(juce::Component& editor, const juce::String& id)
{
    auto* panel = dynamic_cast<madizer::gui::ChainPanel*>(findById(editor, id));
    REQUIRE(panel != nullptr);
    return *panel;
}

int chainSize(juce::Component& editor, const juce::String& id)
{
    auto* chain = chainPanel(editor, id).getChain();
    return chain != nullptr ? chain->size() : 0;
}

madizer::gui::MainPage& mainPageOf(juce::Component& editor)
{
    auto* page = dynamic_cast<madizer::gui::MainPage*>(findById(editor, "page-main"));
    REQUIRE(page != nullptr);
    return *page;
}

madizer::gui::PrePage& prePageOf(juce::Component& editor)
{
    auto* page = dynamic_cast<madizer::gui::PrePage*>(findById(editor, "page-pre"));
    REQUIRE(page != nullptr);
    return *page;
}

// c の座標 p にマウスがある MouseEvent（mouseMove・mouseDown・mouseWheelMove を直接呼ぶため）
juce::MouseEvent mouseAt(juce::Component& c, juce::Point<int> p, juce::ModifierKeys mods = {}, juce::Point<int> downAt = { -1, -1 })
{
    if (downAt.x < 0)
        downAt = p;
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &c, &c, now, downAt.toFloat(), now, 1, p != downAt);
}

juce::MouseWheelDetails wheel(float deltaY, float deltaX = 0.0f)
{
    juce::MouseWheelDetails d {};
    d.deltaX = deltaX;
    d.deltaY = deltaY;
    return d;
}
} // namespace

TEST_CASE("re-slicing clears the slice chains on the PRE page")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    editor.showPage(1);
    REQUIRE(chainSize(editor, "slice-chain") == 1);   // スライス 3 に Pitch Flatten
    REQUIRE(chainPanel(editor, "slice-chain").getChain()->step(0).op == madizer::gui::PreOp::pitchFlatten);

    editor.showPage(0);
    mainPageOf(editor).getModel().reslice(madizer::gui::SampleModel::equal);
    editor.showPage(1);
    REQUIRE(chainSize(editor, "slice-chain") == 0);
    REQUIRE(chainSize(editor, "source-chain") == 2);   // 素材単位のチェーンは残る
}

TEST_CASE("A/B switches the PRE chains too")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);

    editor.switchAb(1);
    chainPanel(editor, "source-chain").addOp(madizer::gui::PreOp::reverse);
    REQUIRE(chainSize(editor, "source-chain") == 3);
    editor.switchAb(0);
    REQUIRE(chainSize(editor, "source-chain") == 2);
    editor.switchAb(1);
    REQUIRE(chainSize(editor, "source-chain") == 3);
}

TEST_CASE("A/B does not drop the slice chains of the other slot after re-slicing in one")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    editor.switchAb(1);
    mainPageOf(editor).getModel().reslice(madizer::gui::SampleModel::equal);
    editor.showPage(1);
    REQUIRE(chainSize(editor, "slice-chain") == 0);
    editor.switchAb(0);   // A は分け直していないので、スライス 3 の Pitch Flatten が残る
    REQUIRE(chainSize(editor, "slice-chain") == 1);
}

TEST_CASE("stepping the slice on the PRE page changes the slice selected on MAIN")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);

    prePageOf(editor).stepSlice(+1);
    REQUIRE(mainPageOf(editor).getModel().getSelected() == 3);
    REQUIRE(chainSize(editor, "slice-chain") == 0);
    prePageOf(editor).stepSlice(-1);
    REQUIRE(chainSize(editor, "slice-chain") == 1);
}

TEST_CASE("PRE page panels follow the 2026-12-09 layout and multiples of 8")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);

    for (auto id : { "source-chain", "slice-chain", "pre-process", "pre-analysis" })
    {
        const auto r = boundsInEditor(editor, *findById(editor, id));
        INFO(id << " " << r.toString());
        REQUIRE(r.getX() % 8 == 0);
        REQUIRE(r.getY() % 8 == 0);
        REQUIRE(r.getWidth() % 8 == 0);
        REQUIRE(r.getHeight() % 8 == 0);
    }
    // 左の列の上から下までが PROCESS、右の上に SOURCE と SLICE を左右に、右の下に ANALYSIS（ユーザーの図）
    const auto process = boundsInEditor(editor, *findById(editor, "pre-process"));
    const auto source = boundsInEditor(editor, *findById(editor, "source-chain"));
    const auto slice = boundsInEditor(editor, *findById(editor, "slice-chain"));
    const auto analysis = boundsInEditor(editor, *findById(editor, "pre-analysis"));
    REQUIRE(process.getWidth() == madizer::gui::layout::preProcessColumn);
    REQUIRE(process.getHeight() == source.getHeight() + madizer::gui::layout::gap + analysis.getHeight());
    REQUIRE(source.getX() == process.getRight() + madizer::gui::layout::gap);
    REQUIRE(source.getWidth() == slice.getWidth());
    REQUIRE(source.getRight() + madizer::gui::layout::gap == slice.getX());
    REQUIRE(analysis.getX() == source.getX());
    REQUIRE(analysis.getRight() == slice.getRight());
    REQUIRE(analysis.getHeight() == madizer::gui::layout::lowerRow);
}

TEST_CASE("the analysis view zooms like the waveform view")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    SampleModel model;
    AnalysisView view(model);
    view.setBounds(0, 0, 640, 296);
    view.setView(0.9f, 0.5f);
    REQUIRE(view.getViewStart() == 0.5f);
    REQUIRE(view.getViewLength() == 0.5f);
    view.setView(0.0f, 0.001f);
    REQUIRE(view.getViewLength() == AnalysisView::minViewLength);
}

// ---- PROCESS（処理を全部並べる欄。docs/superpowers/specs/2026-12-08-pre-stack-design.md） ----
TEST_CASE("process strips are as tall as their contents")
{
    using namespace madizer::gui;
    // 帯 = 内側の余白 8 ＋ 見出しの行 24 ＋（中身があれば 8 ＋中身）＋ 8
    REQUIRE(ProcessStack::stripHeight({ PreOp::reverse, true, {} }) == 40);      // 設定のない処理は見出しの行だけ
    REQUIRE(ProcessStack::stripHeight({ PreOp::normalize, true, {} }) == 112);   // TARGET のつまみの段 64（D-110）
    REQUIRE(ProcessStack::stripHeight({ PreOp::pitchFlatten, true, {} }) == 168);   // つまみの段 64 ＋ 8 ＋説明 3 行 48
    REQUIRE(ProcessStack::stripHeight({ PreOp::harmonicEq, true, {} }) == 192);     // 棒の欄 128 ＋番号の行 16
    REQUIRE(ProcessStack::stripHeight({ PreOp::pitchFlatten, false, {} }) == 40);  // オフは見出しの行だけ
}

TEST_CASE("the process stack lists the source steps, then the slice steps")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain source, slice;
    source.add(PreOp::normalize, PreStage::source);
    source.add(PreOp::dcRemove, PreStage::source);
    slice.add(PreOp::pitchFlatten, PreStage::slice);
    ProcessStack stack;
    stack.setBounds(0, 0, 744, 360);
    stack.setChains(&source, &slice, "SLICE 3");
    REQUIRE(stack.stripCount() == 3);
    REQUIRE(stack.stripStage(0) == PreStage::source);
    REQUIRE(stack.stripStepIndex(1) == 1);
    REQUIRE(stack.stripStage(2) == PreStage::slice);
    REQUIRE(stack.stripBounds(1).getY() > stack.stripBounds(0).getBottom());
    REQUIRE(stack.stripBounds(2).getY() > stack.stripBounds(1).getBottom() + layout::space);   // 間に SLICE 3 の見出し

    // 見出しのクリック：onSelect で段と番号を知らせ、その帯を選んだ印にする
    std::pair<PreStage, int> clicked { PreStage::source, -1 };
    stack.onSelect = [&](PreStage s, int i) { clicked = { s, i }; };
    stack.clickHeader(2);
    REQUIRE(clicked.first == PreStage::slice);
    REQUIRE(clicked.second == 0);
    REQUIRE(stack.isStripSelected(2));
    REQUIRE_FALSE(stack.isStripSelected(0));

    // 空のチェーン：帯なし
    PreChain empty;
    stack.setChains(&empty, nullptr, "REGION");
    REQUIRE(stack.stripCount() == 0);
}

TEST_CASE("selecting a strip below the view scrolls it into view")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain source;
    for (int i = 0; i < 6; ++i)
        source.add(PreOp::harmonicEq, PreStage::source);
    ProcessStack stack;
    stack.setBounds(0, 0, 744, 360);
    stack.setChains(&source, nullptr, "REGION");
    REQUIRE(stack.getViewport().getViewPositionY() == 0);
    stack.setSelected(PreStage::source, 5);
    REQUIRE(stack.isStripSelected(5));
    REQUIRE(stack.getViewport().getViewArea().contains(stack.stripBounds(5)));
}

TEST_CASE("rebuilt strips do not take keyboard focus (D-016)")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain source, slice;
    source.add(PreOp::harmonicEq, PreStage::source);
    slice.add(PreOp::pitchFlatten, PreStage::slice);
    ProcessStack stack;
    stack.setBounds(0, 0, 744, 360);
    stack.setChains(&source, &slice, "SLICE 3");
    std::function<void(juce::Component&)> check = [&](juce::Component& c) {
        REQUIRE_FALSE(c.getWantsKeyboardFocus());
        REQUIRE_FALSE(c.getMouseClickGrabsKeyboardFocus());
        for (auto* child : c.getChildren())
            check(*child);
    };
    for (int i = 0; i < stack.stripCount(); ++i)
        check(*stack.stripComponent(i));
}

// ---- PRE ページの PROCESS と一覧の連動 ----
TEST_CASE("choosing a row in a chain marks its strip, and clicking a strip header selects the row")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    REQUIRE(stack.stripCount() == 3);   // Normalize・DC Remove・Pitch Flatten

    chainPanel(editor, "source-chain").select(1);
    chainPanel(editor, "source-chain").onSelect(1);
    REQUIRE(stack.isStripSelected(1));

    stack.clickHeader(2);
    REQUIRE(chainPanel(editor, "slice-chain").getSelected() == 0);
    REQUIRE(chainPanel(editor, "source-chain").getSelected() == -1);
}

TEST_CASE("removing the selected process removes its strip and the mark")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    stack.clickHeader(2);
    chainPanel(editor, "slice-chain").removeStep(0);
    REQUIRE(stack.stripCount() == 2);
    for (int i = 0; i < stack.stripCount(); ++i)
        REQUIRE_FALSE(stack.isStripSelected(i));
}

TEST_CASE("a strip knob writes to the current step after the other chain changed")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    chainPanel(editor, "source-chain").addOp(madizer::gui::PreOp::reverse);   // 帯が作り直される
    REQUIRE(stack.stripCount() == 4);

    // Pitch Flatten の帯の CENTER（帯の中の最初の Knob）を 20 % に
    auto* knob = findChildOfType<madizer::gui::Knob>(*stack.stripComponent(3));
    REQUIRE(knob != nullptr);
    knob->getSlider().setValue(20.0, juce::sendNotificationSync);
    madizer::gui::pitchflatten::Params p;
    p.fromVar(chainPanel(editor, "slice-chain").getChain()->step(0).params);
    REQUIRE(p.center == Catch::Approx(0.2f));
}

TEST_CASE("turning a process off in its strip folds the strip and updates the chain")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    REQUIRE(findChildOfType<madizer::gui::IconButton>(*stack.stripComponent(2)) != nullptr);   // 帯に電源がある
    // 電源ボタンのクリックは作り直しを後に回す（メッセージを回す関数がテストでは使えない）ので、同期の入口で確かめる
    stack.toggleStrip(2, false);
    REQUIRE_FALSE(chainPanel(editor, "slice-chain").getChain()->step(0).enabled);
    REQUIRE(stack.stripComponent(2)->getHeight() == 40);

    // 一覧の行の電源も消えた表示になる
    madizer::gui::IconButton* listPower = nullptr;
    for (auto* child : chainPanel(editor, "slice-chain").getChildren())
        if (auto* b = dynamic_cast<madizer::gui::IconButton*>(child); b != nullptr && b->getName() == "power")
        {
            listPower = b;
            break;
        }
    REQUIRE(listPower != nullptr);
    REQUIRE_FALSE(listPower->getToggleState());
}

TEST_CASE("the mouse wheel over a strip knob scrolls the panel, not the knob")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    auto* knob = findChildOfType<madizer::gui::Knob>(*stack.stripComponent(2));
    REQUIRE(knob != nullptr);
    REQUIRE_FALSE(knob->getSlider().isScrollWheelEnabled());
}

TEST_CASE("strips follow the current slice chain after A/B, re-slicing and stepping the slice")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();

    // CENTER をこの値にして、今のスライスのチェーンに入ったかを見る
    auto setCenterAndCheck = [&](double percent) {
        auto* knob = findChildOfType<madizer::gui::Knob>(*stack.stripComponent(stack.stripCount() - 1));
        REQUIRE(knob != nullptr);
        knob->getSlider().setValue(percent, juce::sendNotificationSync);
        madizer::gui::pitchflatten::Params p;
        p.fromVar(chainPanel(editor, "slice-chain").getChain()->step(0).params);
        REQUIRE(p.center == Catch::Approx(percent / 100.0));
    };

    SECTION("A/B")
    {
        editor.switchAb(1);
        REQUIRE(stack.stripCount() == 3);
        setCenterAndCheck(30.0);
        editor.switchAb(0);
        REQUIRE(stack.stripCount() == 3);
        setCenterAndCheck(40.0);
    }
    SECTION("re-slicing")
    {
        mainPageOf(editor).getModel().reslice(madizer::gui::SampleModel::equal);
        editor.showPage(0);
        editor.showPage(1);
        REQUIRE(stack.stripCount() == 2);   // スライスのチェーンは消えた
        chainPanel(editor, "slice-chain").addOp(madizer::gui::PreOp::pitchFlatten);
        REQUIRE(stack.stripCount() == 3);
        setCenterAndCheck(50.0);
    }
    SECTION("stepping the slice")
    {
        prePageOf(editor).stepSlice(+1);
        REQUIRE(stack.stripCount() == 2);
        chainPanel(editor, "slice-chain").addOp(madizer::gui::PreOp::pitchFlatten);
        setCenterAndCheck(60.0);
        prePageOf(editor).stepSlice(-1);
        REQUIRE(stack.stripCount() == 3);
        setCenterAndCheck(70.0);
    }
}

TEST_CASE("analysis draws the slice's pitch flatten without a selection")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    chainPanel(editor, "slice-chain").select(-1);
    chainPanel(editor, "slice-chain").onSelect(-1);
    auto* analysis = dynamic_cast<madizer::gui::AnalysisView*>(findById(editor, "pre-analysis"));
    REQUIRE(analysis != nullptr);
    REQUIRE(analysis->showsFlatten());
}

// ---- ホバーの印（docs/superpowers/specs/2026-12-09-pre-layout-hover-design.md §3.2） ----
TEST_CASE("list rows and segments know which item is under the mouse, and forget it on exit")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto* layers = dynamic_cast<LayerList*>(findById(editor, "layers"));
    REQUIRE(layers != nullptr);
    layers->mouseMove(mouseAt(*layers, layers->rowBounds(1).getCentre()));   // 2 行目の真ん中
    REQUIRE(layers->getHoveredRow() == 1);
    layers->mouseExit(mouseAt(*layers, { -5, -5 }));
    REQUIRE(layers->getHoveredRow() == -1);

    Segmented seg { { "GATE", "TRIGGER" } };
    seg.setBounds(0, 0, 160, 24);
    seg.mouseMove(mouseAt(seg, { 120, 12 }));
    REQUIRE(seg.getHovered() == 1);
    seg.mouseExit(mouseAt(seg, { -5, -5 }));
    REQUIRE(seg.getHovered() == -1);
}

TEST_CASE("chain rows and strip headers light up under the mouse")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& chain = chainPanel(editor, "source-chain");
    chain.mouseMove(mouseAt(chain, chain.rowBounds(1).getCentre()));
    REQUIRE(chain.getHoveredRow() == 1);
    chain.mouseExit(mouseAt(chain, { -5, -5 }));
    REQUIRE(chain.getHoveredRow() == -1);

    auto& stack = prePageOf(editor).getProcessStack();
    auto& strip = *stack.stripComponent(2);   // Pitch Flatten（中身あり）
    strip.mouseMove(mouseAt(strip, { strip.getWidth() / 2, layout::pad + layout::row / 2 }));
    REQUIRE(stack.isStripHeaderHovered(2));
    strip.mouseMove(mouseAt(strip, { strip.getWidth() / 2, strip.getHeight() - layout::pad - 2 }));   // 中身の上：見出しではない
    REQUIRE_FALSE(stack.isStripHeaderHovered(2));
}

// 本物の窓を最前面に出すので、ふだんは走らせない（madizer_tests "[window]"）
TEST_CASE("a row's hover clears when the mouse leaves through its power button", "[.][window]")
{
    // JUCE は、子（電源ボタン）から外へ直接出たとき、子にだけ mouseExit を送る。実際の窓に出し、本物のマウスの流れで確かめる
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    // JUCE はカーソルの下の窓を画面の重なりで探すので、ほかの窓の後ろに出ないよう常に最前面に出す
    editor.setAlwaysOnTop(true);
    editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    editor.setVisible(true);
    editor.toFront(false);
    auto* peer = editor.getPeer();
    REQUIRE(peer != nullptr);
    auto& layers = *dynamic_cast<LayerList*>(findById(editor, "layers"));
    const auto send = [&](juce::Point<int> inLayers) {
        peer->handleMouseEvent(juce::MouseInputSource::InputSourceType::mouse, editor.getLocalPoint(&layers, inLayers).toFloat(), {},
                               juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                               juce::Time::currentTimeMillis());
    };
    const auto row = layers.rowBounds(1);
    send(row.getCentre());
    REQUIRE(layers.getHoveredRow() == 1);
    const juce::Point<int> power { row.getRight() - layout::layerRow / 2, row.getCentreY() };   // 行の右の電源ボタン
    send(power);
    REQUIRE(layers.getHoveredRow() == 1);
    send({ layers.getWidth() + 40, row.getCentreY() });   // 電源ボタンからそのまま外へ
    REQUIRE(layers.getHoveredRow() == -1);
    editor.removeFromDesktop();
}

TEST_CASE("a mostly vertical trackpad swipe still zooms")
{
    using namespace madizer::gui;
    auto d = wheel(0.5f, 0.02f);   // 縦のスワイプに、少しだけ横の動きが混じる
    const auto v = waveview::applyWheel({ 0.0f, 1.0f }, 0.5f, d, false, 1.0f / 32.0f);
    REQUIRE(v.length < 1.0f);
}

TEST_CASE("grabbing the grip of a partly visible strip does not scroll it away")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    PreChain source;
    for (int i = 0; i < 6; ++i)
        source.add(PreOp::harmonicEq, PreStage::source);
    ProcessStack stack;
    stack.setBounds(0, 0, 744, 360);
    stack.setChains(&source, nullptr, "REGION");
    const auto view = stack.getViewport().getViewArea();
    REQUIRE(view.intersects(stack.stripBounds(1)));
    REQUIRE_FALSE(view.contains(stack.stripBounds(1)));   // 帯 1 は一部だけ見えている
    auto& strip = *stack.stripComponent(1);
    strip.mouseDown(mouseAt(strip, { layout::layerRow / 2, layout::pad + layout::row / 2 }, juce::ModifierKeys::leftButtonModifier));
    REQUIRE(stack.getViewport().getViewPositionY() == 0);
    REQUIRE(stack.isStripSelected(1));
    stack.endStripDrag();
}

// ---- ホイールで拡大縮小、波形のスライスのホバー、ANALYSIS でスライスを選ぶ（§3.1、§3.2、§3.3） ----
TEST_CASE("the mouse wheel zooms the waveform without Ctrl, and Shift + wheel scrolls it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& waveform = *dynamic_cast<WaveformView*>(findById(editor, "waveform"));
    const juce::Point<int> centre { waveform.getWidth() / 2, 140 };   // 波形の欄の中
    waveform.mouseWheelMove(mouseAt(waveform, centre), wheel(0.5f));
    REQUIRE(waveform.getViewLength() < 1.0f);
    const float length = waveform.getViewLength(), start = waveform.getViewStart();
    waveform.mouseWheelMove(mouseAt(waveform, centre, juce::ModifierKeys::shiftModifier), wheel(-0.2f));
    REQUIRE(waveform.getViewLength() == length);
    REQUIRE(waveform.getViewStart() != start);
    waveform.mouseWheelMove(mouseAt(waveform, centre), wheel(0.0f, 0.2f));   // タッチパッドの横の動き
    REQUIRE(waveform.getViewLength() == length);
    for (int i = 0; i < 40; ++i)   // 拡大しきってもさらに回す
        waveform.mouseWheelMove(mouseAt(waveform, centre), wheel(0.5f));
    REQUIRE(waveform.getViewLength() == WaveformView::minViewLength);
    for (int i = 0; i < 400; ++i)   // 端を越えて送る
        waveform.mouseWheelMove(mouseAt(waveform, centre, juce::ModifierKeys::shiftModifier), wheel(-0.5f));
    REQUIRE(waveform.getViewStart() == Catch::Approx(1.0f - WaveformView::minViewLength));
}

TEST_CASE("the waveform lights the slice under the mouse")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& waveform = *dynamic_cast<WaveformView*>(findById(editor, "waveform"));
    auto& model = mainPageOf(editor).getModel();
    const auto& r = model.region(4);
    waveform.mouseMove(mouseAt(waveform, { waveform.xOf((r.start + r.end) * 0.5f), 160 }));
    REQUIRE(waveform.getHoveredSlice() == 4);
    waveform.mouseExit(mouseAt(waveform, { -5, -5 }));
    REQUIRE(waveform.getHoveredSlice() == -1);
}

TEST_CASE("the analysis view zooms with the wheel, lights the slice under the mouse and selects it on click")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& analysis = *dynamic_cast<AnalysisView*>(findById(editor, "pre-analysis"));
    auto& model = mainPageOf(editor).getModel();
    // スライス 5（番号 4）の真ん中、波形の欄の高さ
    const auto& r = model.region(4);
    const juce::Point<int> p { analysis.xOf((r.start + r.end) * 0.5f), analysis.getHeight() / 2 };

    analysis.mouseMove(mouseAt(analysis, p));
    REQUIRE(analysis.getHoveredSlice() == 4);
    analysis.mouseExit(mouseAt(analysis, { -5, -5 }));
    REQUIRE(analysis.getHoveredSlice() == -1);

    analysis.mouseDown(mouseAt(analysis, p, juce::ModifierKeys::middleButtonModifier));   // ミドルクリックは選ばない
    analysis.mouseUp(mouseAt(analysis, p));
    REQUIRE(model.getSelected() == 2);
    analysis.mouseDown(mouseAt(analysis, p, juce::ModifierKeys::leftButtonModifier));
    analysis.mouseUp(mouseAt(analysis, p));
    REQUIRE(model.getSelected() == 4);
    REQUIRE(mainPageOf(editor).getModel().getSelected() == 4);
    REQUIRE(chainSize(editor, "slice-chain") == 0);   // スライス 5 のチェーン（空）に変わった

    analysis.mouseWheelMove(mouseAt(analysis, p), wheel(0.5f));
    REQUIRE(analysis.getViewLength() < 1.0f);

    // 分けないとき（REGION）はホバーも選択もしない
    model.reslice(SampleModel::none);
    analysis.mouseMove(mouseAt(analysis, p));
    REQUIRE(analysis.getHoveredSlice() == -1);
    bool clicked = false;
    analysis.onSliceClicked = [&](int) { clicked = true; };
    analysis.mouseDown(mouseAt(analysis, p, juce::ModifierKeys::leftButtonModifier));
    REQUIRE_FALSE(clicked);
}

// ---- ドラッグの半透明の写しと PROCESS の並べ替え（§3.4、§3.5） ----
TEST_CASE("dragging a chain row shows a see-through copy that follows the mouse")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& chain = chainPanel(editor, "source-chain");
    const auto grip = chain.rowBounds(0).withWidth(layout::layerRow).getCentre();
    chain.mouseDown(mouseAt(chain, grip, juce::ModifierKeys::leftButtonModifier));
    const auto to = grip.translated(0, layout::layerRow + layout::space + 20);
    chain.mouseDrag(mouseAt(chain, to, juce::ModifierKeys::leftButtonModifier, grip));
    REQUIRE(chain.getGhost().isVisible());
    REQUIRE(chain.getGhost().getY() == chain.rowBounds(0).getY() + (to.y - grip.y));
    chain.mouseUp(mouseAt(chain, to, {}, grip));
    REQUIRE_FALSE(chain.getGhost().isVisible());
    REQUIRE(chain.getChain()->step(0).op == PreOp::dcRemove);   // Normalize が下へ
}

TEST_CASE("dragging a strip by its grip reorders its own chain only")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    // 帯 0（Normalize）を帯 1（DC Remove）の下へ
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    REQUIRE(stack.getGhost().isVisible());
    stack.dragStripTo(stack.stripBounds(1).getBottom() - 2);
    REQUIRE(stack.getDropIndex() == 2);
    REQUIRE(stack.getGhost().getY() == stack.stripBounds(1).getBottom() - 2 - 10);
    stack.endStripDrag();
    REQUIRE_FALSE(stack.getGhost().isVisible());
    REQUIRE(chainPanel(editor, "source-chain").getChain()->step(0).op == PreOp::dcRemove);
    REQUIRE(stack.stripStage(1) == PreStage::source);

    // スライスの段の上で離しても、SOURCE の端に入る
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    stack.dragStripTo(stack.stripBounds(2).getBottom() - 2);
    REQUIRE(stack.getDropIndex() == 2);
    stack.endStripDrag();
    REQUIRE(chainPanel(editor, "source-chain").getChain()->step(0).op == PreOp::normalize);
    REQUIRE(chainPanel(editor, "slice-chain").getChain()->size() == 1);
}

TEST_CASE("a strip drag is dropped when the strips are rebuilt mid-drag")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    bool moved = false;
    stack.onMove = [&](PreStage, int, int) { moved = true; };
    stack.beginStripDrag(0, stack.stripBounds(0).getY() + 10);
    stack.dragStripTo(stack.stripBounds(1).getBottom() - 2);
    stack.rebuild();
    REQUIRE_FALSE(stack.getGhost().isVisible());
    REQUIRE(stack.getDropIndex() == -1);
    stack.endStripDrag();
    REQUIRE_FALSE(moved);
}

// ---- PRE のコピー・貼り付けと Linked（2026-12-09 の設計書） ----
namespace
{
madizer::gui::PreChain& chainOf(juce::Component& editor, const juce::String& id)
{
    auto* chain = chainPanel(editor, id).getChain();
    REQUIRE(chain != nullptr);
    return *chain;
}
} // namespace

TEST_CASE("copy and paste puts an independent copy below the selection")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::source, 0);
    page.pasteStep(PreStage::source, 0, false);
    auto& source = chainOf(editor, "source-chain");
    REQUIRE(source.size() == 3);
    REQUIRE(source.step(1).op == PreOp::normalize);
    REQUIRE(source.step(2).op == PreOp::dcRemove);
    REQUIRE(source.step(0).uid != source.step(1).uid);
    REQUIRE(source.step(0).link == 0);
    REQUIRE(source.step(1).link == 0);
    REQUIRE(chainPanel(editor, "source-chain").getSelected() == 1);
}

TEST_CASE("duplicate linked shares params with the original and shows the link count")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.duplicateStep(PreStage::slice, 0, true);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.size() == 2);
    REQUIRE(slice.step(0).link != 0);
    REQUIRE(slice.step(0).link == slice.step(1).link);
    REQUIRE(chainPanel(editor, "slice-chain").linkCountOf(slice.step(0)) == 2);

    pitchflatten::Params p;
    p.center = 0.25f;
    slice.step(0).params = p.toVar();
    page.getProcessStack().onEdited(PreStage::slice, 0);
    pitchflatten::Params q;
    q.fromVar(slice.step(1).params);
    REQUIRE(q.center == Catch::Approx(0.25f));
}

TEST_CASE("a linked step visible twice refreshes the other strip without rebuilding")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::slice, 0);
    page.pasteToAllSlices(true);   // 今のスライスにも 2 つ目の Pitch Flatten が入る
    auto& stack = page.getProcessStack();
    REQUIRE(stack.stripCount() == 4);
    auto* other = stack.stripComponent(3);
    auto* knob = findChildOfType<Knob>(*stack.stripComponent(2));
    REQUIRE(knob != nullptr);
    knob->getSlider().setValue(30.0, juce::sendNotificationSync);
    REQUIRE(stack.stripComponent(3) == other);
    auto* otherKnob = findChildOfType<Knob>(*other);
    REQUIRE(otherKnob != nullptr);
    REQUIRE(otherKnob->getSlider().getValue() == Catch::Approx(30.0));
}

TEST_CASE("paste to all slices appends to every slice, linked as one group")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& model = mainPageOf(editor).getModel();
    REQUIRE(model.size() > 2);
    page.copyStep(PreStage::slice, 0);
    const int link0 = chainOf(editor, "slice-chain").step(0).link;
    REQUIRE(link0 == 0);
    page.pasteToAllSlices(true);
    const int link = chainOf(editor, "slice-chain").step(0).link;
    REQUIRE(link != 0);
    for (int i = 0; i < model.size(); ++i)
    {
        page.selectSlice(i);
        auto& chain = chainOf(editor, "slice-chain");
        REQUIRE(chain.size() > 0);
        REQUIRE(chain.step(chain.size() - 1).op == PreOp::pitchFlatten);
        REQUIRE(chain.step(chain.size() - 1).link == link);
    }
}

TEST_CASE("a source-only process cannot be pasted into slices")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    REQUIRE_FALSE(page.canPaste(PreStage::source));   // クリップボードが空
    page.copyStep(PreStage::source, 1);   // DC Remove
    REQUIRE(page.canPaste(PreStage::source));
    REQUIRE_FALSE(page.canPaste(PreStage::slice));
    REQUIRE_FALSE(page.canPasteToAllSlices());
    page.pasteStep(PreStage::slice, -1, false);
    page.pasteToAllSlices(false);
    REQUIRE(chainOf(editor, "slice-chain").size() == 1);
}

TEST_CASE("make unique keeps the values and drops the link mark when one is left")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.duplicateStep(PreStage::slice, 0, true);
    page.makeUnique(PreStage::slice, 1);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.step(0).link == 0);
    REQUIRE(slice.step(1).link == 0);
    REQUIRE(slice.step(0).params == slice.step(1).params);
}

TEST_CASE("re-slicing drops links whose partners were in the cleared slices")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::source, 0);   // Normalize は SLICE にも置ける
    page.pasteToAllSlices(true);
    REQUIRE(chainOf(editor, "source-chain").step(0).link != 0);

    editor.showPage(0);
    mainPageOf(editor).getModel().reslice(SampleModel::equal);
    editor.showPage(1);
    REQUIRE(chainOf(editor, "source-chain").step(0).link == 0);
}

TEST_CASE("paste linked after A/B links only the pasted step when the source is gone")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::slice, 0);
    editor.switchAb(1);
    chainPanel(editor, "slice-chain").removeStep(0);   // B に元の処理を残さない
    page.pasteStep(PreStage::slice, -1, true);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.size() == 1);
    REQUIRE(slice.step(0).link == 0);
}

namespace
{
// メニューの項目の番号と、押せるかどうか
std::map<int, bool> menuItems(const juce::PopupMenu& menu)
{
    std::map<int, bool> items;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().itemID != 0)
            items[it.getItem().itemID] = it.getItem().isEnabled;
    return items;
}
} // namespace

TEST_CASE("the step menu greys out what cannot be done")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    const auto id = [](StepMenuItem item) { return (int) item; };

    auto empty = menuItems(page.stepMenu(PreStage::source, 0));
    REQUIRE(empty.at(id(StepMenuItem::copy)));
    REQUIRE(empty.at(id(StepMenuItem::duplicate)));
    REQUIRE(empty.at(id(StepMenuItem::duplicateLinked)));
    REQUIRE_FALSE(empty.at(id(StepMenuItem::paste)));
    REQUIRE_FALSE(empty.at(id(StepMenuItem::pasteLinked)));
    REQUIRE_FALSE(empty.at(id(StepMenuItem::pasteToAllSlices)));
    REQUIRE_FALSE(empty.at(id(StepMenuItem::pasteLinkedToAllSlices)));
    REQUIRE(empty.count(id(StepMenuItem::makeUnique)) == 0);
    REQUIRE_FALSE(empty.at(id(StepMenuItem::moveUp)));
    REQUIRE(empty.at(id(StepMenuItem::moveDown)));

    page.copyStep(PreStage::source, 1);   // DC Remove
    REQUIRE_FALSE(menuItems(page.stepMenu(PreStage::slice, 0)).at(id(StepMenuItem::paste)));
    REQUIRE(menuItems(page.stepMenu(PreStage::source, 0)).at(id(StepMenuItem::paste)));

    page.duplicateStep(PreStage::slice, 0, true);
    REQUIRE(menuItems(page.stepMenu(PreStage::slice, 0)).count(id(StepMenuItem::makeUnique)) == 1);
}

TEST_CASE("running the step menu performs the operation")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& source = chainOf(editor, "source-chain");
    page.runStepMenu(PreStage::source, 0, (int) StepMenuItem::duplicate);
    REQUIRE(source.size() == 3);
    page.runStepMenu(PreStage::source, 2, (int) StepMenuItem::moveUp);
    REQUIRE(source.step(1).op == PreOp::dcRemove);
    page.runStepMenu(PreStage::source, 1, (int) StepMenuItem::remove);
    REQUIRE(source.size() == 2);
    REQUIRE(source.step(1).op == PreOp::normalize);
    page.runStepMenu(PreStage::source, 0, (int) StepMenuItem::copy);
    page.runStepMenu(PreStage::slice, 0, (int) StepMenuItem::pasteLinked);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.size() == 2);
    REQUIRE(slice.step(1).link == source.step(0).link);
    REQUIRE(slice.step(1).link != 0);
    page.runStepMenu(PreStage::slice, 1, (int) StepMenuItem::makeUnique);
    REQUIRE(slice.step(1).link == 0);
}

TEST_CASE("selecting a process takes the PRE keys, and other keys are left for the host")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& panel = chainPanel(editor, "source-chain");
    REQUIRE_FALSE(page.isTakingKeys());
    panel.select(0);
    panel.onSelect(0);
    REQUIRE(page.isTakingKeys());
    REQUIRE(page.getWantsKeyboardFocus());

    const auto ctrl = juce::ModifierKeys::ctrlModifier;
    REQUIRE(page.keyPressed(juce::KeyPress('d', ctrl, 0)));
    REQUIRE(chainOf(editor, "source-chain").size() == 3);
    REQUIRE_FALSE(page.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE_FALSE(page.keyPressed(juce::KeyPress('z', ctrl, 0)));

    REQUIRE(page.keyPressed(juce::KeyPress('c', ctrl, 0)));
    REQUIRE(page.keyPressed(juce::KeyPress('v', juce::ModifierKeys(ctrl | juce::ModifierKeys::shiftModifier), 0)));
    auto& source = chainOf(editor, "source-chain");
    REQUIRE(source.size() == 4);
    const int pasted = panel.getSelected();
    REQUIRE(source.step(pasted).link != 0);
    REQUIRE(page.keyPressed(juce::KeyPress('v', ctrl, 0)));
    REQUIRE(source.size() == 5);
    REQUIRE(source.step(panel.getSelected()).link == 0);
}

TEST_CASE("the PRE keys are given back on Escape, on leaving the page and on a click elsewhere")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);

    page.takeKeys();
    REQUIRE(page.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE_FALSE(page.isTakingKeys());
    REQUIRE_FALSE(page.getWantsKeyboardFocus());

    page.takeKeys();
    editor.showPage(0);
    REQUIRE_FALSE(page.isTakingKeys());
    editor.showPage(1);

    auto& panel = chainPanel(editor, "source-chain");
    page.takeKeys();
    page.releaseKeysIfOutside(mouseAt(panel, panel.rowBounds(0).getCentre()));
    REQUIRE(page.isTakingKeys());
    page.releaseKeysIfOutside(mouseAt(editor, { 4, 4 }));
    REQUIRE_FALSE(page.isTakingKeys());

    // PROCESS：帯の見出しでは保ち、中身（つまみ）では返す
    auto& stack = page.getProcessStack();
    auto* strip = stack.stripComponent(2);   // スライスの Pitch Flatten
    page.takeKeys();
    page.releaseKeysIfOutside(mouseAt(*strip, { strip->getWidth() / 2, layout::pad + layout::row / 2 }));
    REQUIRE(page.isTakingKeys());
    auto* knob = findChildOfType<Knob>(*strip);
    REQUIRE(knob != nullptr);
    page.releaseKeysIfOutside(mouseAt(*knob, knob->getLocalBounds().getCentre()));
    REQUIRE_FALSE(page.isTakingKeys());
}

TEST_CASE("dragging a chain row by its name reorders it after a small move")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& chain = chainPanel(editor, "source-chain");
    const auto press = chain.rowBounds(0).getCentre();   // ≡ の右、名前の上
    chain.mouseDown(mouseAt(chain, press, juce::ModifierKeys::leftButtonModifier));
    chain.mouseDrag(mouseAt(chain, press.translated(0, 3), juce::ModifierKeys::leftButtonModifier, press));
    REQUIRE_FALSE(chain.getGhost().isVisible());   // 小さな動きはクリックのうち
    const auto to = press.translated(0, layout::layerRow + layout::space + 20);
    chain.mouseDrag(mouseAt(chain, to, juce::ModifierKeys::leftButtonModifier, press));
    REQUIRE(chain.getGhost().isVisible());
    chain.mouseUp(mouseAt(chain, to, {}, press));
    REQUIRE(chain.getChain()->step(0).op == PreOp::dcRemove);
}

TEST_CASE("dragging a strip by its header title reorders it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& stack = prePageOf(editor).getProcessStack();
    auto* strip = stack.stripComponent(0);
    const juce::Point<int> press { strip->getWidth() / 2, layout::pad + layout::row / 2 };
    strip->mouseDown(mouseAt(*strip, press, juce::ModifierKeys::leftButtonModifier));
    strip->mouseDrag(mouseAt(*strip, press.translated(0, 3), juce::ModifierKeys::leftButtonModifier, press));
    REQUIRE(stack.getDropIndex() == -1);
    const juce::Point<int> to { press.x, stack.stripBounds(1).getBottom() - 2 - strip->getY() };
    strip->mouseDrag(mouseAt(*strip, to, juce::ModifierKeys::leftButtonModifier, press));
    REQUIRE(stack.getDropIndex() == 2);
    REQUIRE(stack.getGhost().isVisible());
}

TEST_CASE("ENV and SLICE knobs are centred in their panels")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    for (auto id : { "env", "slice" })
    {
        INFO(id);
        auto* panel = findById(editor, id);
        REQUIRE(panel != nullptr);
        int left = panel->getWidth(), right = 0, count = 0;
        for (auto* c : panel->getChildren())
            if (dynamic_cast<Knob*>(c) != nullptr)
            {
                left = juce::jmin(left, c->getX());
                right = juce::jmax(right, c->getRight());
                ++count;
            }
        REQUIRE(count == 4);
        const int gapLeft = left - layout::pad, gapRight = panel->getWidth() - layout::pad - right;
        REQUIRE(gapLeft > 0);
        REQUIRE(std::abs(gapLeft - gapRight) <= 1);
    }
}

TEST_CASE("Alt-dragging a modulated knob changes the amount, not the value")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& matrix = editor.getModulationHub().matrix;
    auto* shift = findKnob(editor, "layer1.vol");
    REQUIRE(shift != nullptr);
    dropSource(*shift, "ENV 2");
    const double before = matrix.find("ENV 2", "layer1.vol")->amount;
    auto& slider = shift->getSlider();
    const double value = slider.getValue();
    const auto alt = juce::ModifierKeys(juce::ModifierKeys::altModifier | juce::ModifierKeys::leftButtonModifier);
    const auto press = slider.getLocalBounds().getCentre();
    slider.mouseDown(mouseAt(slider, press, alt));
    slider.mouseDrag(mouseAt(slider, press.translated(0, 60), alt, press));
    slider.mouseUp(mouseAt(slider, press.translated(0, 60), juce::ModifierKeys::altModifier, press));
    REQUIRE(matrix.find("ENV 2", "layer1.vol")->amount == Catch::Approx(before - 0.5));
    REQUIRE(slider.getValue() == Catch::Approx(value));
}

TEST_CASE("the modulation ring can be grabbed anywhere outside the dial")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto* shift = findKnob(editor, "layer1.vol");
    REQUIRE(shift != nullptr);
    const auto corner = shift->getSlider().getBounds().getTopLeft().translated(1, 1);   // 本体の四角の角：輪の外
    REQUIRE(shift->getComponentAt(corner) == &shift->getSlider());   // つないでいなければ本体
    dropSource(*shift, "ENV 2");
    auto* hit = shift->getComponentAt(corner);
    REQUIRE(hit != &shift->getSlider());
    REQUIRE(hit != shift);
}

// ---- 最終レビューの指摘（2026-12-09） ----
TEST_CASE("paste linked does not join a different process that took the removed source's number")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::slice, 0);   // Pitch Flatten（番号が一番大きい）
    chainPanel(editor, "slice-chain").removeStep(0);
    chainPanel(editor, "slice-chain").addOp(PreOp::harmonicEq);
    page.pasteStep(PreStage::slice, -1, true);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.size() == 2);
    REQUIRE(slice.step(0).op == PreOp::harmonicEq);
    REQUIRE(slice.step(0).link == 0);
    REQUIRE(slice.step(0).uid != slice.step(1).uid);
}

TEST_CASE("two paste linked after the source is gone link the pasted steps together")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::slice, 0);
    chainPanel(editor, "slice-chain").removeStep(0);
    page.pasteStep(PreStage::slice, -1, true);
    page.pasteStep(PreStage::slice, -1, true);
    auto& slice = chainOf(editor, "slice-chain");
    REQUIRE(slice.size() == 2);
    REQUIRE(slice.step(0).link != 0);
    REQUIRE(slice.step(0).link == slice.step(1).link);
}

TEST_CASE("paste linked takes the group's current settings")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    page.copyStep(PreStage::slice, 0);
    auto& slice = chainOf(editor, "slice-chain");
    pitchflatten::Params p;
    p.center = 0.3f;
    slice.step(0).params = p.toVar();   // コピーのあとに元を変える
    page.pasteStep(PreStage::slice, 0, true);
    pitchflatten::Params q;
    q.fromVar(slice.step(1).params);
    REQUIRE(q.center == Catch::Approx(0.3f));
}

TEST_CASE("copy from the menu keeps the PRE keys for the next paste")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    chainPanel(editor, "source-chain").select(0);
    page.releaseKeys();   // メニューの項目のクリックで返ったのと同じ状態
    page.runStepMenu(PreStage::source, 0, (int) StepMenuItem::copy);
    REQUIRE(page.isTakingKeys());
}

TEST_CASE("stepping the slice with a slice row selected gives the keys back")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& panel = chainPanel(editor, "slice-chain");
    panel.select(0);
    panel.onSelect(0);
    REQUIRE(page.isTakingKeys());
    page.stepSlice(+1);
    REQUIRE_FALSE(page.isTakingKeys());
}

TEST_CASE("step menus open at the mouse, not beside the whole panel")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    const auto options = menuAtMouse(editor);
    REQUIRE(options.getTargetComponent() == &editor);
    REQUIRE(options.getTargetScreenArea().getWidth() <= 1);
    REQUIRE(options.getTargetScreenArea().getHeight() <= 1);
}

// ---- ほかのスライスへの適用（2026-12-09 朝の要望） ----
TEST_CASE("apply linked to other slices adds one linked copy to every other slice")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& model = mainPageOf(editor).getModel();
    const int current = model.getSelected();
    REQUIRE(page.canApplyToOtherSlices(0));
    page.applyToOtherSlices(0, true);
    page.applyToOtherSlices(0, true);   // 2 回目は何も足さない
    const int link = chainOf(editor, "slice-chain").step(0).link;
    REQUIRE(link != 0);
    REQUIRE(chainOf(editor, "slice-chain").size() == 1);   // 元のスライスには足さない
    for (int i = 0; i < model.size(); ++i)
    {
        page.selectSlice(i);
        auto& chain = chainOf(editor, "slice-chain");
        REQUIRE(chain.size() == 1);
        REQUIRE(chain.step(0).op == PreOp::pitchFlatten);
        REQUIRE(chain.step(0).link == link);
    }
    page.selectSlice(current);
    REQUIRE(page.getClipboard().has == false);   // クリップボードは変えない
}

TEST_CASE("apply to other slices adds independent copies")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    auto& model = mainPageOf(editor).getModel();
    page.applyToOtherSlices(0, false);
    REQUIRE(chainOf(editor, "slice-chain").step(0).link == 0);
    page.selectSlice(0);
    REQUIRE(chainOf(editor, "slice-chain").size() == 1);
    REQUIRE(chainOf(editor, "slice-chain").step(0).link == 0);
    REQUIRE(model.size() > 1);
}

TEST_CASE("apply is greyed out and does nothing without slices")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(0);
    mainPageOf(editor).getModel().reslice(SampleModel::none);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    chainPanel(editor, "slice-chain").addOp(PreOp::pitchFlatten);
    REQUIRE_FALSE(page.canApplyToOtherSlices(0));
    const auto items = menuItems(page.stepMenu(PreStage::slice, 0));
    REQUIRE_FALSE(items.at((int) StepMenuItem::applyLinkedToOtherSlices));
    REQUIRE_FALSE(items.at((int) StepMenuItem::applyToOtherSlices));
    page.applyToOtherSlices(0, true);
    REQUIRE(chainOf(editor, "slice-chain").size() == 1);
    REQUIRE(chainOf(editor, "slice-chain").step(0).link == 0);
}

TEST_CASE("the source menu has no apply items")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(1);
    auto& page = prePageOf(editor);
    const auto source = menuItems(page.stepMenu(PreStage::source, 0));
    REQUIRE(source.count((int) StepMenuItem::applyToOtherSlices) == 0);
    const auto slice = menuItems(page.stepMenu(PreStage::slice, 0));
    REQUIRE(slice.at((int) StepMenuItem::applyLinkedToOtherSlices));
    page.runStepMenu(PreStage::slice, 0, (int) StepMenuItem::applyLinkedToOtherSlices);
    REQUIRE(chainOf(editor, "slice-chain").step(0).link != 0);
}

// ---- SAMPLE の範囲の伸び縮み（D-076） ----
namespace
{
madizer::gui::WaveformView& waveformOf(juce::Component& editor)
{
    auto* w = dynamic_cast<madizer::gui::WaveformView*>(findById(editor, "waveform"));
    REQUIRE(w != nullptr);
    return *w;
}
} // namespace

TEST_CASE("dragging across the waveform selects a range across slices")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    const auto& r = model.region(model.getSelected());
    const int y = wave.getHeight() * 2 / 5;
    const juce::Point<int> press { wave.xOf((r.start + r.end) * 0.5f), y };
    const juce::Point<int> to { wave.xOf(0.9f), y };   // スライスの外まで（スライスの区切りは関係しない）
    wave.mouseDown(mouseAt(wave, press, juce::ModifierKeys::leftButtonModifier));
    wave.mouseDrag(mouseAt(wave, press.translated(2, 0), juce::ModifierKeys::leftButtonModifier, press));
    REQUIRE_FALSE(wave.hasSelection());   // 小さな動きはクリックのうち
    wave.mouseDrag(mouseAt(wave, to, juce::ModifierKeys::leftButtonModifier, press));
    wave.mouseUp(mouseAt(wave, to, {}, press));
    REQUIRE(wave.hasSelection());
    REQUIRE(wave.getSelectionStart() == Catch::Approx((r.start + r.end) * 0.5f).margin(0.01));
    REQUIRE(wave.getSelectionEnd() == Catch::Approx(0.9f).margin(0.01));
}

TEST_CASE("a click without moving clears the selection")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    const auto& r = model.region(model.getSelected());
    wave.setSelection(r.start, (r.start + r.end) * 0.5f);
    REQUIRE(wave.hasSelection());
    const juce::Point<int> p { wave.xOf((r.start + r.end) * 0.5f), wave.getHeight() * 2 / 5 };
    wave.mouseDown(mouseAt(wave, p, juce::ModifierKeys::leftButtonModifier));
    wave.mouseUp(mouseAt(wave, p, {}, p));
    REQUIRE_FALSE(wave.hasSelection());
}

TEST_CASE("clicking another slice clears the selection")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    REQUIRE(model.size() > 1);
    const int first = model.getSelected();
    const int other = first == 0 ? 1 : 0;
    const auto& r = model.region(first);
    wave.setSelection(r.start, (r.start + r.end) * 0.5f);
    REQUIRE(wave.hasSelection());
    const auto& o = model.region(other);
    const juce::Point<int> p { wave.xOf((o.start + o.end) * 0.5f), wave.getHeight() * 2 / 5 };
    wave.mouseDown(mouseAt(wave, p, juce::ModifierKeys::leftButtonModifier));
    wave.mouseUp(mouseAt(wave, p, {}, p));
    REQUIRE(model.getSelected() == other);
    REQUIRE_FALSE(wave.hasSelection());
}

TEST_CASE("the range menu only adds stretch markers at both ends")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    wave.setSelection(0.25f, 0.55f);   // スライスをまたいでよい
    const int x = wave.xOf(0.4f);
    const auto items = menuItems(wave.stretchMenu(x));
    // Find Loop in Selection（2026-12-12）、Set Grain Zone（2026-12-12 夜）、伸び縮みの項目 1 つ、Add Slice Here（M1）、Crop Sample...（段階 2）
    REQUIRE(items.size() == 5);
    REQUIRE(items.at((int) StretchMenuItem::findLoop));   // 範囲の中で開いたので押せる
    REQUIRE(items.at((int) StretchMenuItem::setGrainZone));
    REQUIRE(items.at((int) StretchMenuItem::addMarkers));
    REQUIRE(items.count((int) StretchMenuItem::addSlice) == 1);
    REQUIRE(items.count((int) StretchMenuItem::cropSample) == 1);
    wave.runStretchMenu(x, (int) StretchMenuItem::addMarkers);
    const auto& list = model.getStretchMarkers();
    REQUIRE(list.size() == 2);
    REQUIRE(list[0].source == Catch::Approx(0.25f));
    REQUIRE(list[1].source == Catch::Approx(0.55f));
    REQUIRE_FALSE(wave.hasSelection());
    // 印の上の右クリックは消すだけ。ほかの所は、その位置に 1 つ付ける
    const auto onMarker = menuItems(wave.stretchMenu(wave.stretchMarkerX(0)));
    REQUIRE(onMarker.size() == 5);   // Find Loop in Selection・Set Grain Zone（範囲がないので灰色）を含む
    REQUIRE_FALSE(onMarker.at((int) StretchMenuItem::findLoop));
    REQUIRE_FALSE(onMarker.at((int) StretchMenuItem::setGrainZone));
    REQUIRE(onMarker.count((int) StretchMenuItem::removeMarker) == 1);
    const int elsewhere = wave.xOf(0.8f);
    REQUIRE(menuItems(wave.stretchMenu(elsewhere)).at((int) StretchMenuItem::addMarker));
    wave.runStretchMenu(elsewhere, (int) StretchMenuItem::addMarker);
    REQUIRE(model.getStretchMarkers().size() == 3);
    wave.runStretchMenu(wave.stretchMarkerX(0), (int) StretchMenuItem::removeMarker);
    REQUIRE(model.getStretchMarkers().size() == 2);
}

TEST_CASE("dragging a stretch marker pushes the rest of the sample and moves the slice lines")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    const int selected = model.getSelected();
    model.addStretchMarkers(0.2f, 0.4f);
    const int y = wave.getHeight() * 2 / 5;
    const juce::Point<int> grab { wave.stretchMarkerX(1), y };
    const int sliceLine = wave.xOf(model.region(4).start);
    const int width = wave.xOf(0.4f) - wave.xOf(0.2f);
    const int rightEdge = wave.xOf(1.0f);   // 全体を見ているとき、素材の終わりは波形の欄の右端
    const juce::Point<int> to = grab.translated(width, 0);   // 0.2〜0.4 を 2 倍に
    wave.mouseDown(mouseAt(wave, grab, juce::ModifierKeys::leftButtonModifier));
    wave.mouseDrag(mouseAt(wave, to, juce::ModifierKeys::leftButtonModifier, grab));
    // ドラッグしている間は目盛りが変わらない：印はカーソルについてきて、うしろのスライスの区切りも同じだけ押される
    REQUIRE(std::abs(wave.stretchMarkerX(1) - to.x) <= 1);
    REQUIRE(std::abs(wave.xOf(model.region(4).start) - (sliceLine + width)) <= 1);
    wave.mouseUp(mouseAt(wave, to, {}, grab));
    REQUIRE(model.stretchRate(1) == Catch::Approx(2.0f).margin(0.05));
    REQUIRE(model.stretchedLength() == Catch::Approx(1.2f).margin(0.01));
    REQUIRE(model.getSelected() == selected);   // 印はスライスと関係しないので、選択は変わらない
    REQUIRE_FALSE(wave.hasSelection());
    // 離すと、伸びた素材全体が画面に収まる
    REQUIRE(wave.getViewLength() == Catch::Approx(1.0f));
    REQUIRE(std::abs(wave.xOf(1.0f) - rightEdge) <= 1);
}

TEST_CASE("dragging the left marker of a range to the left stretches the range and pushes the head to the left")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    model.addStretchMarkers(0.3f, 0.4f);
    wave.setView(0.2f, 0.4f);   // 拡大して、範囲の右の印のうしろの時間を見ておく
    const float after = 0.5f;
    const int afterX = wave.xOf(after);
    const int rightMarkerX = wave.stretchMarkerX(1);
    const int y = wave.getHeight() * 2 / 5;
    const auto left = juce::ModifierKeys::leftButtonModifier;
    REQUIRE(model.stretchSegmentFor(0) == 1);   // 範囲の左の印は右の区間（範囲）
    REQUIRE(model.stretchSegmentFor(1) == 1);   // 範囲の右の印は左の区間（範囲）

    const juce::Point<int> grab { wave.stretchMarkerX(0), y };
    const int width = rightMarkerX - grab.x;
    const juce::Point<int> to = grab.translated(-width, 0);   // 範囲を 2 倍に
    wave.mouseDown(mouseAt(wave, grab, left));
    wave.mouseDrag(mouseAt(wave, to, left, grab));
    // ドラッグの間：左の印はカーソルについてきて、右の印とうしろは動かない
    REQUIRE(std::abs(wave.stretchMarkerX(0) - to.x) <= 1);
    REQUIRE(std::abs(wave.stretchMarkerX(1) - rightMarkerX) <= 1);
    REQUIRE(std::abs(wave.xOf(after) - afterX) <= 1);
    wave.mouseUp(mouseAt(wave, to, {}, grab));
    // 範囲の中が伸び、範囲の外の頭の区間は伸び縮みしない
    REQUIRE(model.stretchRate(0) == Catch::Approx(1.0f).margin(1e-4));
    REQUIRE(model.stretchRate(1) == Catch::Approx(2.0f).margin(0.05));
    REQUIRE(model.stretchedLength() == Catch::Approx(1.1f).margin(0.01));
    // 離したあとも、同じ時間の所は同じ x のまま
    REQUIRE(std::abs(wave.stretchMarkerX(0) - to.x) <= 1);
    REQUIRE(std::abs(wave.xOf(after) - afterX) <= 1);
}

TEST_CASE("while zoomed in, changing the sample length keeps the same time in place")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = mainPageOf(editor);
    auto& wave = waveformOf(editor);
    auto& model = page.getModel();
    const auto unstretched = page.saveState();
    model.addStretchMarkers(0.2f, 0.4f);
    wave.setView(0.1f, 0.5f);
    const float anchor = 0.15f;   // 印より前の時間：伸び縮みで動かない
    const int anchorX = wave.xOf(anchor);
    const int y = wave.getHeight() * 2 / 5;
    const auto left = juce::ModifierKeys::leftButtonModifier;

    // 拡大中に右の印を右へドラッグして離す：素材は長くなるが、同じ時間の所は同じ x のまま
    const juce::Point<int> grab { wave.stretchMarkerX(1), y };
    const juce::Point<int> to = grab.translated(40, 0);
    wave.mouseDown(mouseAt(wave, grab, left));
    wave.mouseDrag(mouseAt(wave, to, left, grab));
    wave.mouseUp(mouseAt(wave, to, {}, grab));
    REQUIRE(model.stretchedLength() > 1.01f);
    REQUIRE(wave.getViewLength() < 0.499f);
    REQUIRE(std::abs(wave.xOf(anchor) - anchorX) <= 1);

    // 右の印をダブルクリックで消す：その範囲の伸びは 1 倍に戻って長さは 1 に、表示も収め直す
    const juce::Point<int> marker { wave.stretchMarkerX(1), y };
    wave.mouseDoubleClick(mouseAt(wave, marker, left));
    REQUIRE(model.getStretchMarkers().size() == 1);
    REQUIRE(model.stretchedLength() == Catch::Approx(1.0f).margin(1e-5));
    REQUIRE(wave.getViewLength() == Catch::Approx(0.5f).margin(1e-4));
    REQUIRE(std::abs(wave.xOf(anchor) - anchorX) <= 1);

    // 印を足して範囲にし、伸ばしてから A/B で伸ばす前の設定に戻す：表示を収め直す
    model.addStretchMarker(0.35f);
    const juce::Point<int> again { wave.stretchMarkerX(1), y };
    wave.mouseDown(mouseAt(wave, again, left));
    wave.mouseDrag(mouseAt(wave, again.translated(40, 0), left, again));
    wave.mouseUp(mouseAt(wave, again.translated(40, 0), {}, again));
    REQUIRE(model.stretchedLength() > 1.01f);
    wave.setSelection(0.3f, 0.35f);
    page.loadState(unstretched);
    REQUIRE(model.stretchedLength() == Catch::Approx(1.0f).margin(1e-5));
    REQUIRE(wave.getViewLength() == Catch::Approx(0.5f).margin(1e-4));
    REQUIRE_FALSE(wave.hasSelection());   // A/B では範囲を消す
}

TEST_CASE("a lone stretch marker only moves, and removing a marker resets its range")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    const int y = wave.getHeight() * 2 / 5;
    const auto left = juce::ModifierKeys::leftButtonModifier;

    // 範囲を伸ばしてから左の印を消す：範囲の伸びは残らない
    model.addStretchMarkers(0.3f, 0.5f);
    const juce::Point<int> grab { wave.stretchMarkerX(1), y };
    wave.mouseDown(mouseAt(wave, grab, left));
    wave.mouseDrag(mouseAt(wave, grab.translated(60, 0), left, grab));
    wave.mouseUp(mouseAt(wave, grab.translated(60, 0), {}, grab));
    REQUIRE(model.stretchedLength() > 1.01f);
    wave.mouseDoubleClick(mouseAt(wave, { wave.stretchMarkerX(0), y }, left));
    REQUIRE(model.getStretchMarkers().size() == 1);
    REQUIRE(model.stretchedLength() == Catch::Approx(1.0f).margin(1e-5));

    // 残った 1 つの印をドラッグ：印が動くだけで、伸び縮みはしない
    const juce::Point<int> lone { wave.stretchMarkerX(0), y };
    const juce::Point<int> to = lone.translated(-50, 0);
    wave.mouseDown(mouseAt(wave, lone, left));
    wave.mouseDrag(mouseAt(wave, to, left, lone));
    REQUIRE(std::abs(wave.stretchMarkerX(0) - to.x) <= 1);
    wave.mouseUp(mouseAt(wave, to, {}, lone));
    REQUIRE(model.stretchedLength() == Catch::Approx(1.0f).margin(1e-5));
    REQUIRE(model.stretchRate(0) == Catch::Approx(1.0f).margin(1e-5));
    REQUIRE(model.getStretchMarkers()[0].source < 0.5f);

    // ドラッグの途中で右クリックのメニューから消しても、伸びは残らず、つかむのもやめる
    model.addStretchMarker(0.7f);
    const juce::Point<int> right { wave.stretchMarkerX(1), y };
    wave.mouseDown(mouseAt(wave, right, left));
    wave.mouseDrag(mouseAt(wave, right.translated(40, 0), left, right));
    REQUIRE(model.stretchRate(1) > 1.01f);
    wave.runStretchMenu(wave.stretchMarkerX(1), (int) StretchMenuItem::removeMarker);
    wave.mouseDrag(mouseAt(wave, right.translated(80, 0), left, right));
    wave.mouseUp(mouseAt(wave, right.translated(80, 0), {}, right));
    REQUIRE(model.getStretchMarkers().size() == 1);
    REQUIRE(model.stretchedLength() == Catch::Approx(1.0f).margin(1e-5));
}

TEST_CASE("the selection stays when the waveform refreshes (loop candidates, SLICE panel edits)")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    wave.setSelection(0.25f, 0.55f);   // スライスをまたぐ範囲
    wave.refresh();                    // 候補の切り替え・SLICE の欄・AUTO LOOP ALL が通る道
    REQUIRE(wave.hasSelection());
}

TEST_CASE("the loop FADE knob belongs to the selected slice and only works on forward loops (2026-12-13)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto* waveform = dynamic_cast<madizer::gui::WaveformView*>(findById(editor, "waveform"));
    REQUIRE(waveform != nullptr);
    auto& model = editor.getMainPage().getModel();
    const int sel = model.getSelected();
    REQUIRE_FALSE(waveform->getLoopFade().isEnabled());   // ループがなければ効かない
    const auto& region = model.region(sel);
    waveform->setSearchRange(region.start, region.end);
    waveform->refresh();
    REQUIRE(waveform->getLoopFade().isEnabled());
    waveform->getLoopFade().getSlider().setValue(40.0, juce::sendNotificationSync);
    REQUIRE(model.region(sel).settings.loopFade == Catch::Approx(0.4f));
    // A/B の写しと保存はスライスの設定で行う
    const auto saved = model.toVar();
    madizer::gui::SampleModel copy;
    copy.fromVar(saved);
    REQUIRE(copy.region(sel).settings.loopFade == Catch::Approx(0.4f));
    // 波形の上のつまみ（D-108）をドラッグしてフェードの長さを変えると、FADE のつまみも同じ値になる
    const auto handle = waveform->loopFadeHandle().roundToInt();
    REQUIRE(handle.x >= 0);
    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto& s = model.region(sel).settings;
    const int target = waveform->xOf(s.loopEnd - 0.1f * (s.loopEnd - s.loopStart));
    waveform->mouseDown(mouseAt(*waveform, handle, left));
    waveform->mouseDrag(mouseAt(*waveform, { target, handle.y }, left, handle));
    waveform->mouseUp(mouseAt(*waveform, { target, handle.y }, {}, handle));
    REQUIRE(s.loopFade == Catch::Approx(0.1f).margin(0.03f));
    REQUIRE(waveform->getLoopFade().getSlider().getValue() == Catch::Approx(100.0 * s.loopFade).margin(0.5));
    // 往復のループでは効かない
    model.region(sel).settings.loopDir = 1;
    waveform->refresh();
    REQUIRE_FALSE(waveform->getLoopFade().isEnabled());
}

TEST_CASE("slice boundaries: drag the line or the number tag, remove by double-click or the right-click menu on the tag (2026-12-13)")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    model.reslice(SampleModel::equal);
    wave.refresh();
    const int count = model.size();
    REQUIRE(count > 3);
    const auto left = juce::ModifierKeys::leftButtonModifier;
    // 札をつかんで右へドラッグすると、区切りが動く
    const float before = model.region(2).start;
    const auto tag = wave.sliceTag(2).getCentre().roundToInt();
    REQUIRE(wave.boundaryAtPoint(tag) == 2);
    wave.mouseDown(mouseAt(wave, tag, left));
    wave.mouseDrag(mouseAt(wave, tag.translated(30, 0), left, tag));
    wave.mouseUp(mouseAt(wave, tag.translated(30, 0), {}, tag));
    REQUIRE(model.region(2).start > before + 0.005f);
    REQUIRE(model.region(1).end == Catch::Approx(model.region(2).start));
    // 線の上でも同じ
    const juce::Point<int> line { wave.xOf(model.region(3).start), wave.getHeight() / 2 };
    const float lineBefore = model.region(3).start;
    wave.mouseDown(mouseAt(wave, line, left));
    wave.mouseDrag(mouseAt(wave, line.translated(-20, 0), left, line));
    wave.mouseUp(mouseAt(wave, line.translated(-20, 0), {}, line));
    REQUIRE(model.region(3).start < lineBefore - 0.005f);
    // カーソルを乗せると光る
    wave.mouseMove(mouseAt(wave, wave.sliceTag(3).getCentre().roundToInt(), {}));
    REQUIRE(wave.getHoveredBoundary() == 3);
    // 札の上の右クリックのメニューに Remove Slice Boundary があり、選ぶと消える
    const auto tag3 = wave.sliceTag(3).getCentre().roundToInt();
    auto menu = wave.stretchMenu(tag3.x, tag3.y);
    bool hasRemove = false;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        hasRemove = hasRemove || it.getItem().text == "Remove Slice Boundary";
    REQUIRE(hasRemove);
    // ダブルクリックで消える
    wave.mouseDoubleClick(mouseAt(wave, wave.sliceTag(2).getCentre().roundToInt(), left));
    REQUIRE(model.size() == count - 1);
}

TEST_CASE("double-clicking a stretch marker removes it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    model.addStretchMarker(0.5f);
    const juce::Point<int> p { wave.stretchMarkerX(0), wave.getHeight() * 2 / 5 };
    wave.mouseDoubleClick(mouseAt(wave, p, juce::ModifierKeys::leftButtonModifier));
    REQUIRE(model.getStretchMarkers().empty());
}

TEST_CASE("a double-click with a little jitter removes one marker and leaves the next one alone")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    model.addStretchMarkers(0.3f, 0.6f);
    const float kept = model.getStretchMarkers()[1].position;
    const juce::Point<int> p { wave.stretchMarkerX(0), wave.getHeight() * 2 / 5 };
    const auto left = juce::ModifierKeys::leftButtonModifier;
    wave.mouseDown(mouseAt(wave, p, left));
    wave.mouseUp(mouseAt(wave, p, {}, p));
    wave.mouseDown(mouseAt(wave, p, left));
    wave.mouseDoubleClick(mouseAt(wave, p, left));
    wave.mouseDrag(mouseAt(wave, p.translated(30, 0), left, p));   // 2 回目の押下のあとの動き
    wave.mouseUp(mouseAt(wave, p.translated(30, 0), {}, p));
    REQUIRE(model.getStretchMarkers().size() == 1);
    REQUIRE(model.getStretchMarkers()[0].position == Catch::Approx(kept));
}

TEST_CASE("clicking a stretch marker with a tiny wobble does not move it")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = waveformOf(editor);
    auto& model = mainPageOf(editor).getModel();
    model.addStretchMarker(0.5f);
    const float before = model.getStretchMarkers()[0].position;
    // 印の線から 4 px 横を押し、2 px だけ動かす：印は跳ばず、動かない
    const juce::Point<int> p { wave.stretchMarkerX(0) + 4, wave.getHeight() * 2 / 5 };
    const auto left = juce::ModifierKeys::leftButtonModifier;
    wave.mouseDown(mouseAt(wave, p, left));
    wave.mouseDrag(mouseAt(wave, p.translated(2, 0), left, p));
    wave.mouseUp(mouseAt(wave, p.translated(2, 0), {}, p));
    REQUIRE(model.getStretchMarkers()[0].position == Catch::Approx(before));
    // 大きく動かすと、つかんだ位置との差を保って動く（線の 4 px 右を押したので、印は押した先の 4 px 左）
    wave.mouseDown(mouseAt(wave, p, left));
    wave.mouseDrag(mouseAt(wave, p.translated(20, 0), left, p));
    REQUIRE(std::abs(wave.stretchMarkerX(0) - (p.x + 20 - 4)) <= 1);
    wave.mouseUp(mouseAt(wave, p.translated(20, 0), {}, p));
}

TEST_CASE("dragging the round handle of an ENV segment bends its curve, and A/B keeps it (D-077)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto* graph = dynamic_cast<madizer::gui::EnvGraph*>(findById(editor, "env-graph"));
    REQUIRE(graph != nullptr);
    const auto left = juce::ModifierKeys::leftButtonModifier;

    // DECAY の区間（1 → SUSTAIN へ下がる）の丸を上へ：丸が上へ動く向き（区間の真ん中が直線より高い）に曲がる
    const auto handle = graph->curveHandle(1);
    REQUIRE(handle.has_value());
    const auto grab = handle->roundToInt();
    graph->mouseDown(mouseAt(*graph, grab, left));
    graph->mouseDrag(mouseAt(*graph, grab.translated(0, -24), left, grab));
    graph->mouseUp(mouseAt(*graph, grab.translated(0, -24), {}, grab));
    const double bent = graph->getEnvelope().decayCurve;
    REQUIRE(bent == Catch::Approx(2.0));
    REQUIRE(graph->curveHandle(1)->y < handle->y);
    REQUIRE(graph->getEnvelope().attackCurve == 0.0);

    // つまみを回してもカーブは残る
    auto* decay = findKnob(editor, "env1.decay");
    REQUIRE(decay != nullptr);
    decay->getSlider().setValue(500.0, juce::sendNotificationSync);
    REQUIRE(graph->getEnvelope().decayCurve == Catch::Approx(bent));

    // B で直線に戻す（Shift ＋ダブルクリック）。A に戻すと曲がったまま
    editor.switchAb(1);
    REQUIRE(graph->getEnvelope().decayCurve == Catch::Approx(bent));
    const auto again = graph->curveHandle(1)->roundToInt();
    graph->mouseDoubleClick(mouseAt(*graph, again, left | juce::ModifierKeys::shiftModifier));
    REQUIRE(graph->getEnvelope().decayCurve == 0.0);
    editor.switchAb(0);
    REQUIRE(graph->getEnvelope().decayCurve == Catch::Approx(bent));
    editor.switchAb(1);
    REQUIRE(graph->getEnvelope().decayCurve == 0.0);

    // SUSTAIN が 1 なら DECAY は平らなので丸を出さない
    auto* sustain = findKnob(editor, "env1.sustain");
    REQUIRE(sustain != nullptr);
    sustain->getSlider().setValue(1.0, juce::sendNotificationSync);
    REQUIRE_FALSE(graph->curveHandle(1).has_value());
}

namespace
{
madizer::gui::ModPage& modPageOf(MadizerAudioProcessorEditor& editor)
{
    auto* page = dynamic_cast<madizer::gui::ModPage*>(findById(editor, "page-mod"));
    REQUIRE(page != nullptr);
    return *page;
}

madizer::gui::Segmented& firstSegmented(juce::Component& root)
{
    juce::Array<juce::Component*> all;
    collectAll(root, all);
    for (auto* c : all)
        if (auto* s = dynamic_cast<madizer::gui::Segmented*>(c))
            return *s;
    FAIL("no Segmented");
    throw std::runtime_error("unreachable");
}
} // namespace

TEST_CASE("MOD page: SOURCES on the left, MATRIX and the large LFO on the right, in multiples of 8 (10 section 3.5.1)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(2);

    const juce::StringArray ids { "mod-sources", "mod-matrix", "mod-lfo" };
    juce::Array<juce::Rectangle<int>> rects;
    auto& page = modPageOf(editor);
    for (auto& id : ids)
    {
        auto* c = findById(page, id);
        REQUIRE(c != nullptr);
        const auto r = c->getBounds();
        INFO(id << " " << r.toString());
        REQUIRE(page.getLocalBounds().contains(r));
        REQUIRE(r.getX() % 8 == 0);
        REQUIRE(r.getY() % 8 == 0);
        REQUIRE(r.getWidth() % 8 == 0);
        REQUIRE(r.getHeight() % 8 == 0);
        rects.add(r);
    }
    for (int i = 0; i < rects.size(); ++i)
        for (int j = i + 1; j < rects.size(); ++j)
            REQUIRE_FALSE(rects[i].intersects(rects[j]));
    REQUIRE(rects[0].getWidth() == madizer::gui::layout::leftColumn);
    REQUIRE(rects[2].getHeight() == madizer::gui::layout::lowerRow);

    // すべてのソースの札が欄の中に収まり、重ならない
    juce::Array<juce::Rectangle<int>> chips;
    for (auto& s : madizer::gui::modcatalog::allSources())
    {
        auto* chip = page.getSources().chipFor(s);
        REQUIRE(chip != nullptr);
        INFO(s);
        REQUIRE(page.getSources().getLocalBounds().reduced(madizer::gui::layout::pad).contains(chip->getBounds()));
        for (auto& other : chips)
            REQUIRE_FALSE(other.intersects(chip->getBounds()));
        chips.add(chip->getBounds());
    }

    // MOD ページの取っ手は、MAIN・下段の取っ手と別の ID（ID で探すと MAIN・下段のものが見つかる）
    auto* macroHandle = findById(editor, "mod-handle-macro1");
    REQUIRE(macroHandle != nullptr);
    REQUIRE_FALSE(page.isParentOf(macroHandle));
    auto* lfoHandle = findById(editor, "mod-handle-lfo1");
    REQUIRE(lfoHandle != nullptr);
    REQUIRE_FALSE(page.isParentOf(lfoHandle));
}

TEST_CASE("the destination list of the MATRIX matches the knobs that can be modulated")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);

    juce::StringArray catalog;
    for (auto& g : madizer::gui::modcatalog::targetGroups())
        for (auto& t : g.items)
            catalog.add(t.id);

    // レイヤー・ENV・LFO の番号を切り替えながら、つなげるつまみをすべて集める
    juce::StringArray knobs;
    const auto collect = [&] {
        juce::Array<juce::Component*> all;
        collectAll(editor, all);
        for (auto* c : all)
            if (auto* k = dynamic_cast<madizer::gui::Knob*>(c); k != nullptr && k->getModTarget().isNotEmpty()
                && !madizer::gui::fxparams::isFxTarget(k->getModTarget()))   // FX のつまみは一覧の外（D-079）
                knobs.addIfNotAlreadyThere(k->getModTarget());
    };
    auto* layers = dynamic_cast<madizer::gui::LayerList*>(findById(editor, "layers"));
    REQUIRE(layers != nullptr);
    for (int i = 0; i < 4; ++i)
    {
        layers->onSelect(i);
        for (auto method : { 0, 1, 2, 3 })   // 再生方式ごとのつまみ（SPEED・SCAN・FRAME）
        {
            juce::Array<juce::Component*> all;
            collectAll(*findById(editor, "layer"), all);
            for (auto* c : all)
                if (auto* box = dynamic_cast<juce::ComboBox*>(c))
                    box->setSelectedItemIndex(method, juce::sendNotificationSync);
            collect();
        }
    }
    for (auto [panel, n] : { std::pair { "env", 4 }, { "lfo", 6 } })
        for (int i = 0; i < n; ++i)
        {
            firstSegmented(*findById(editor, panel)).setSelected(i, true);
            collect();
        }

    for (auto& k : knobs)
    {
        INFO(k);
        REQUIRE(catalog.contains(k));
    }
    for (auto& t : catalog)
    {
        INFO(t);
        REQUIRE(knobs.contains(t));
    }
}

TEST_CASE("the MATRIX lists the connections and edits them (09 section 3.4)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& hub = editor.getModulationHub();
    auto& page = modPageOf(editor);
    auto& matrix = page.getMatrix();

    // つまみに落とした接続が行になる
    dropSource(*findKnob(editor, "layer1.vol"), "ENV 2");
    dropSource(*findKnob(editor, "master.volume"), "LFO 1");
    editor.showPage(2);
    REQUIRE(matrix.numRows() == 2);
    REQUIRE(matrix.rowAt(0)->source.getText() == "ENV 2");
    REQUIRE(matrix.rowAt(0)->target.getText() == "LAYER 1 VOL");
    REQUIRE(matrix.rowAt(1)->target.getText() == "MASTER VOL");

    // 量・両側・バイパス
    auto& row = *matrix.rowAt(0);
    row.amount.onChange(-0.25);
    REQUIRE(hub.matrix.at(0)->amount == Catch::Approx(-0.25));
    row.mode.setSelected(1, true);
    REQUIRE(hub.matrix.at(0)->bipolar);
    row.power.setToggleState(false, juce::sendNotificationSync);
    REQUIRE(hub.matrix.at(0)->bypass);

    // つなぐ先を変える。自分を動かす組とほかの行と同じ組は断り、行は元に戻る
    row.onRelink("ENV 2", "layer1.pan");
    REQUIRE(hub.matrix.at(0)->target == "layer1.pan");
    REQUIRE(row.target.getText() == "LAYER 1 PAN");
    row.onRelink("LFO 1", "master.volume");
    REQUIRE(hub.matrix.at(0)->source == "ENV 2");
    REQUIRE(row.source.getText() == "ENV 2");
    row.onRelink("ENV 2", "env2.attack");
    REQUIRE(hub.matrix.at(0)->target == "layer1.pan");

    // + ADD と落とした先のメニュー：つなぐ先を選ぶとつながる。つないである先は選べない
    page.getSources().select("MACRO 4");
    REQUIRE(matrix.pendingSource() == "MACRO 4");
    int glideId = 0, id = 1;
    for (auto& g : madizer::gui::modcatalog::targetGroups())
        for (auto& t : g.items)
        {
            if (t.id == "glide")
                glideId = id;
            ++id;
        }
    REQUIRE(matrix.connectFromMenu("MACRO 4", glideId));
    REQUIRE_FALSE(matrix.connectFromMenu("MACRO 4", glideId));
    REQUIRE(matrix.numRows() == 3);
    REQUIRE(hub.matrix.find("MACRO 4", "glide") != nullptr);
    REQUIRE(matrix.isInterestedInDragSource({ juce::var("mod:VELOCITY"), nullptr, {} }));
    REQUIRE_FALSE(matrix.isInterestedInDragSource({ juce::var("other"), nullptr, {} }));

    // 消す：行の × のあと、通知で行が減る
    matrix.rowAt(1)->onRemove();
    matrix.sync();   // 本番では通知（非同期）で呼ばれる
    REQUIRE(hub.matrix.size() == 2);
    REQUIRE(matrix.numRows() == 2);
    REQUIRE(matrix.rowAt(1)->source.getText() == "MACRO 4");

    // A/B のあとも一覧が追いつく
    editor.switchAb(1);
    hub.matrix.clear();
    hub.changed();
    editor.switchAb(0);
    REQUIRE(matrix.numRows() == 2);

    // あとから作った行の部品もキー入力を受け取らない（D-016）
    juce::Array<juce::Component*> all;
    collectAll(page, all);
    for (auto* c : all)
    {
        INFO(c->getComponentID() << " " << typeid(*c).name());
        REQUIRE_FALSE(c->getWantsKeyboardFocus());
    }
}

TEST_CASE("the large LFO on the MOD page edits the same shape as the LFO on MAIN")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& page = modPageOf(editor);
    editor.showPage(2);
    auto* mainLfo = dynamic_cast<madizer::gui::LfoPanel*>(findById(editor, "lfo"));
    REQUIRE(mainLfo != nullptr);
    auto& big = page.getLfo().getEditor();
    REQUIRE(big.getWidth() > 400);

    // LFO 3 を選んで、大きな表示で点を足す → MAIN の LFO 3 の形も変わる
    page.getLfo().selectLfo(2);
    const int before = mainLfo->shapeOf(2).numPoints();
    big.mouseDoubleClick(mouseAt(big, { big.getWidth() / 3, big.getHeight() / 5 }, juce::ModifierKeys::leftButtonModifier));
    REQUIRE(mainLfo->shapeOf(2).numPoints() == before + 1);
    REQUIRE(mainLfo->presetOf(2) == -1);
    REQUIRE(mainLfo->shapeOf(0).numPoints() == madizer::gui::LfoShape().numPoints());

    // A/B：B で LFO 3 を直してから A に戻すと、MOD の表示も A の形
    editor.switchAb(1);
    mainLfo->loadPreset(2, madizer::gui::LfoShape::square);
    page.refresh();
    REQUIRE(mainLfo->presetOf(2) == madizer::gui::LfoShape::square);
    editor.switchAb(0);
    REQUIRE(mainLfo->shapeOf(2).numPoints() == before + 1);
    big.mouseDoubleClick(mouseAt(big, { big.getWidth() * 2 / 3, big.getHeight() / 2 }, juce::ModifierKeys::leftButtonModifier));
    REQUIRE(mainLfo->shapeOf(2).numPoints() == before + 2);
}

TEST_CASE("a small move right after a double-click does not undo it (ENV curve and LFO point)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    const auto left = juce::ModifierKeys::leftButtonModifier;
    const auto shiftLeft = left | juce::ModifierKeys::shiftModifier;

    // ENV：曲げてから Shift ＋ダブルクリックで直線に戻し、そのまま 3 px 動く
    auto* graph = dynamic_cast<madizer::gui::EnvGraph*>(findById(editor, "env-graph"));
    REQUIRE(graph != nullptr);
    auto p = graph->curveHandle(1)->roundToInt();
    graph->mouseDown(mouseAt(*graph, p, left));
    graph->mouseDrag(mouseAt(*graph, p.translated(0, -24), left, p));
    graph->mouseUp(mouseAt(*graph, p.translated(0, -24), {}, p));
    REQUIRE(graph->getEnvelope().decayCurve != 0.0);
    p = graph->curveHandle(1)->roundToInt();
    graph->mouseDown(mouseAt(*graph, p, shiftLeft));
    graph->mouseUp(mouseAt(*graph, p, {}, p));
    graph->mouseDown(mouseAt(*graph, p, shiftLeft));
    graph->mouseDoubleClick(mouseAt(*graph, p, shiftLeft));
    graph->mouseDrag(mouseAt(*graph, p.translated(0, 3), shiftLeft, p));
    graph->mouseUp(mouseAt(*graph, p.translated(0, 3), {}, p));
    REQUIRE(graph->getEnvelope().decayCurve == 0.0);

    // LFO：点をダブルクリックで消し、そのまま 20 px 動いても、残りの点は動かない
    auto* lfo = dynamic_cast<madizer::gui::LfoEditor*>(findById(editor, "lfo-graph"));
    auto* panel = dynamic_cast<madizer::gui::LfoPanel*>(findById(editor, "lfo"));
    REQUIRE(lfo != nullptr);
    REQUIRE(panel != nullptr);
    auto& shape = panel->shapeOf(0);
    const int before = shape.numPoints();
    const auto plot = lfo->getLocalBounds().toFloat().reduced(8.0f);
    const auto at = [&](int i) {
        return juce::Point<float>(plot.getX() + (float) shape.point(i).x * plot.getWidth(),
                                  plot.getBottom() - (float) shape.point(i).y * plot.getHeight()).roundToInt();
    };
    const auto q = at(1);
    lfo->mouseDown(mouseAt(*lfo, q, left));
    lfo->mouseUp(mouseAt(*lfo, q, {}, q));
    lfo->mouseDown(mouseAt(*lfo, q, left));
    lfo->mouseDoubleClick(mouseAt(*lfo, q, left));
    REQUIRE(shape.numPoints() == before - 1);
    std::vector<std::pair<double, double>> kept;
    for (int i = 0; i < shape.numPoints(); ++i)
        kept.push_back({ shape.point(i).x, shape.point(i).y });
    lfo->mouseDrag(mouseAt(*lfo, q.translated(20, 20), left, q));
    lfo->mouseUp(mouseAt(*lfo, q.translated(20, 20), {}, q));
    for (int i = 0; i < shape.numPoints(); ++i)
    {
        REQUIRE(shape.point(i).x == kept[(size_t) i].first);
        REQUIRE(shape.point(i).y == kept[(size_t) i].second);
    }
}

namespace
{
madizer::gui::FxPage& fxPageOf(juce::Component& editor)
{
    auto* page = dynamic_cast<madizer::gui::FxPage*>(findById(editor, "page-fx"));
    REQUIRE(page != nullptr);
    return *page;
}
} // namespace

TEST_CASE("FX page: VOICE FX on the left, MASTER FX on the right, settings in the middle (D-079)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    editor.showPage(3);
    auto& page = fxPageOf(editor);

    juce::Array<juce::Rectangle<int>> rects;
    for (auto id : { "voice-fx", "fx-process", "master-fx" })
    {
        auto* c = findById(page, id);
        REQUIRE(c != nullptr);
        const auto r = c->getBounds();
        INFO(id << " " << r.toString());
        REQUIRE(page.getLocalBounds().contains(r));
        for (int v : { r.getX(), r.getY(), r.getWidth(), r.getHeight() })
            REQUIRE(v % 8 == 0);
        for (auto& other : rects)
            REQUIRE_FALSE(other.intersects(r));
        rects.add(r);
    }
    REQUIRE(rects[0].getRight() < rects[1].getX());
    REQUIRE(rects[1].getRight() < rects[2].getX());

    // 初めの見本：ボイスFX 1 つ、マスターFX 2 つ。設定の欄に 3 つの帯
    REQUIRE(page.getVoiceChain().size() == 1);
    REQUIRE(page.getMasterChain().size() == 2);
    REQUIRE(page.getStack().stripCount() == 3);
    REQUIRE(page.getStack().stripStage(0) == madizer::gui::PreStage::voiceFx);
    REQUIRE(page.getStack().stripStage(2) == madizer::gui::PreStage::masterFx);

    // 置ける FX だけをメニューに出す（PRE の処理は置けない）
    REQUIRE(madizer::gui::isAllowed(madizer::gui::PreOp::reverb, madizer::gui::PreStage::voiceFx));
    REQUIRE_FALSE(madizer::gui::isAllowed(madizer::gui::PreOp::normalize, madizer::gui::PreStage::masterFx));
    REQUIRE_FALSE(madizer::gui::isAllowed(madizer::gui::PreOp::eq, madizer::gui::PreStage::source));
}

TEST_CASE("FX knobs store their values, can be modulated, and A/B keeps the chains (D-079)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& hub = editor.getModulationHub();
    auto& page = fxPageOf(editor);
    editor.showPage(3);

    // ボイスFX に Filter を足す：帯ができ、つまみに FX ごとのつなぐ先が付く
    page.getVoicePanel().addOp(madizer::gui::PreOp::filter);
    REQUIRE(page.getVoiceChain().size() == 2);
    const int uid = page.getVoiceChain().step(1).uid;
    REQUIRE(uid > 0);
    const auto cutoffTarget = "voicefx" + juce::String(uid) + ".cutoff";
    auto* cutoff = findKnob(page, cutoffTarget);
    REQUIRE(cutoff != nullptr);

    // 値は params に入る
    cutoff->getSlider().setValue(1200.0, juce::sendNotificationSync);
    REQUIRE((double) page.getVoiceChain().step(1).params["cutoff"] == Catch::Approx(1200.0));

    // つないで、MATRIX の行に名前が出る
    dropSource(*cutoff, "LFO 2");
    REQUIRE(hub.matrix.find("LFO 2", cutoffTarget) != nullptr);
    REQUIRE(madizer::gui::modcatalog::targetName(cutoffTarget) == "VOICE FX " + juce::String(uid) + " CUTOFF");
    editor.showPage(2);
    auto& matrix = modPageOf(editor).getMatrix();
    matrix.sync();
    REQUIRE(matrix.rowAt(0)->target.getText() == "VOICE FX " + juce::String(uid) + " CUTOFF");
    // 行のソースを変えても、先（一覧にない FX のつまみ）はそのまま
    matrix.rowAt(0)->source.setSelectedId(madizer::gui::modcatalog::allSources().indexOf("MACRO 3") + 1, juce::sendNotificationSync);
    REQUIRE(hub.matrix.find("MACRO 3", cutoffTarget) != nullptr);
    matrix.rowAt(0)->source.setSelectedId(madizer::gui::modcatalog::allSources().indexOf("LFO 2") + 1, juce::sendNotificationSync);
    REQUIRE(hub.matrix.find("LFO 2", cutoffTarget) != nullptr);
    editor.showPage(3);

    // A/B：B で Filter を消すと、その FX へのつなぎも外れる。A に戻すと Filter もつなぎも戻る
    editor.switchAb(1);
    REQUIRE(page.getVoiceChain().size() == 2);
    page.getVoicePanel().removeStep(1);
    REQUIRE(page.getVoiceChain().size() == 1);
    REQUIRE(hub.matrix.find("LFO 2", cutoffTarget) == nullptr);
    editor.switchAb(0);
    REQUIRE(page.getVoiceChain().size() == 2);
    REQUIRE((double) page.getVoiceChain().step(1).params["cutoff"] == Catch::Approx(1200.0));
    REQUIRE(hub.matrix.find("LFO 2", cutoffTarget) != nullptr);
    REQUIRE(findKnob(page, cutoffTarget) != nullptr);

    // 新しく足した FX は、消した FX の番号を使い回さない
    editor.switchAb(1);
    page.getVoicePanel().addOp(madizer::gui::PreOp::delay);
    REQUIRE(page.getVoiceChain().step(1).uid != uid);

    // あとから作った帯のつまみもキー入力を受け取らない（D-016）
    juce::Array<juce::Component*> all;
    collectAll(page, all);
    for (auto* c : all)
        REQUIRE_FALSE(c->getWantsKeyboardFocus());
}

// ---- 切り取り窓（段階 2 Task 5。D-009、D-048） ----
#include "TestHelpers.h"
#include "gui/CropWindow.h"

namespace
{
madizer::gui::CropWindow::Source cropSource(int* snaps = nullptr)
{
    madizer::gui::CropWindow::Source s;
    s.name = "voice.wav";
    s.peaks = std::vector<float>(100, 0.5f);
    s.length = 48000;
    s.sampleRate = 48000.0;
    s.snap = [snaps](juce::int64 p) {
        if (snaps != nullptr)
            ++*snaps;
        return p;
    };
    s.trim = [](juce::Range<juce::int64> r) { return juce::Range<juce::int64>(r.getStart() + 100, r.getEnd() - 100); };
    return s;
}

void clickButton(juce::Component& root, const juce::String& id)
{
    auto* b = dynamic_cast<juce::Button*>(findById(root, id));
    REQUIRE(b != nullptr);
    b->onClick();
}
} // namespace

TEST_CASE("crop window selects a range by dragging")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    CropWindow w;
    w.setBounds(0, 0, 1280, 840);
    int snaps = 0;
    w.open(cropSource(&snaps), {});
    REQUIRE(w.isVisible());
    REQUIRE(w.getRange() == juce::Range<juce::int64>(0, 48000));

    auto* wave = findById(w, "crop-wave");
    REQUIRE(wave != nullptr);
    const int width = wave->getWidth();
    const auto onePixel = 48000 / width + 1;
    wave->mouseDown(mouseAt(*wave, { width / 4, 10 }));
    wave->mouseDrag(mouseAt(*wave, { 3 * width / 4, 10 }, {}, { width / 4, 10 }));
    REQUIRE(std::abs(w.getRange().getStart() - 12000) <= onePixel);
    REQUIRE(std::abs(w.getRange().getEnd() - 36000) <= onePixel);
    REQUIRE(snaps > 0);

    // 終わりの端をつかんで動かす：始まりはそのまま
    const auto start = w.getRange().getStart();
    const int endX = (int) (w.getRange().getEnd() * width / 48000);
    wave->mouseDown(mouseAt(*wave, { endX, 10 }));
    wave->mouseDrag(mouseAt(*wave, { 7 * width / 8, 10 }, {}, { endX, 10 }));
    REQUIRE(w.getRange().getStart() == start);
    REQUIRE(std::abs(w.getRange().getEnd() - 42000) <= onePixel);
}

TEST_CASE("crop window whole, trim, ok and cancel")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    CropWindow w;
    w.setBounds(0, 0, 1280, 840);
    juce::Range<juce::int64> applied;
    int applies = 0, cancels = 0;
    w.onApply = [&](juce::Range<juce::int64> r) {
        applied = r;
        ++applies;
    };
    w.onCancel = [&] { ++cancels; };

    w.open(cropSource(), { 1000, 2000 });
    REQUIRE(w.getRange() == juce::Range<juce::int64>(1000, 2000));
    clickButton(w, "crop-whole");
    REQUIRE(w.getRange() == juce::Range<juce::int64>(0, 48000));
    clickButton(w, "crop-trim");
    REQUIRE(w.getRange() == juce::Range<juce::int64>(100, 47900));
    clickButton(w, "crop-ok");
    REQUIRE_FALSE(w.isVisible());
    REQUIRE(applies == 1);
    REQUIRE(applied == juce::Range<juce::int64>(100, 47900));

    w.open(cropSource(), { 1000, 2000 });
    clickButton(w, "crop-cancel");
    REQUIRE_FALSE(w.isVisible());
    REQUIRE(cancels == 1);
    REQUIRE(applies == 1);

    // 開いている間のキー（D-086）：スペースで試聴の再生・停止、Esc で CANCEL、Enter で OK。ほかのキーは受け取らない
    auto source = cropSource();
    juce::Range<juce::int64> previewed;
    bool playing = false;
    source.preview = [&](juce::Range<juce::int64> r) {
        previewed = r;
        playing = true;
    };
    source.stopPreview = [&] { playing = false; };
    source.isPreviewing = [&] { return playing; };
    w.open(source, { 1000, 2000 });
    REQUIRE(w.getWantsKeyboardFocus());
    REQUIRE(w.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE(playing);
    REQUIRE(previewed == juce::Range<juce::int64>(1000, 2000));
    REQUIRE(w.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    REQUIRE_FALSE(playing);
    REQUIRE_FALSE(w.keyPressed(juce::KeyPress('a')));
    w.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
    REQUIRE(w.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    REQUIRE(cancels == 2);
    REQUIRE_FALSE(playing);   // 閉じたら試聴を止める
    w.open(source, { 1000, 2000 });
    REQUIRE(w.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    REQUIRE(applies == 2);

    // キーは受け取らない（D-016）
    juce::Array<juce::Component*> all;
    collectAll(w, all);
    for (auto* c : all)
    {
        INFO(c->getComponentID());
        REQUIRE_FALSE(c->getWantsKeyboardFocus());
    }
}

TEST_CASE("loading a file opens the crop window and analyses when it closes")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& waveform = editor.getMainPage().getWaveform();
    REQUIRE_FALSE(waveform.stretchMenu(100).getNumItems() == 0);

    auto file = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    waveform.onFileChosen(file);
    auto& crop = editor.getCropWindow();
    REQUIRE(crop.isVisible());
    REQUIRE_FALSE(processor.isAnalysing());
    REQUIRE(crop.getRange() == juce::Range<juce::int64>(0, 48000));

    auto* wave = findById(crop, "crop-wave");
    const int width = wave->getWidth();
    wave->mouseDown(mouseAt(*wave, { width / 2, 10 }));
    wave->mouseDrag(mouseAt(*wave, { width, 10 }, {}, { width / 2, 10 }));
    clickButton(crop, "crop-ok");
    REQUIRE(processor.isAnalysing());
    REQUIRE(std::abs(processor.getMaterialCrop().getStart() - 24000) <= 48000 / width + 240);   // 0 への寄せは 5 ms まで
    REQUIRE(processor.getMaterialCrop().getEnd() == 48000);

    // 開き直すと、今の範囲から始まる
    editor.openCropWindow();
    REQUIRE(crop.getRange() == processor.getMaterialCrop());
    clickButton(crop, "crop-cancel");
    file.deleteFile();
}

TEST_CASE("Crop Sample is disabled without a sample")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto menu = editor.getMainPage().getWaveform().stretchMenu(100);
    bool found = false;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == "Crop Sample...")
        {
            found = true;
            REQUIRE_FALSE(it.getItem().isEnabled);
        }
    REQUIRE(found);
    editor.openCropWindow();
    REQUIRE_FALSE(editor.getCropWindow().isVisible());
}

// ---- 解析を見本の画面に出す（段階 2 Task 6） ----
#include "NativePump.h"
#include "TestSignals.h"

#if JUCE_WINDOWS
namespace
{
juce::File sawtoothWav()
{
    const auto x = testsignals::sawtooth(220.0, 1.0, 48000.0);
    juce::AudioBuffer<float> b(1, (int) x.size());
    b.copyFrom(0, 0, x.data(), (int) x.size());
    return madizer::test::writeTempWav(b, 48000.0);
}
} // namespace

TEST_CASE("real loop candidates and the sample title follow the analysis")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& model = editor.getMainPage().getModel();
    auto file = sawtoothWav();
    REQUIRE(processor.loadMaterialFile(file));
    REQUIRE(model.sourceName.contains("ANALYZING"));
    REQUIRE(model.loopCandidates(model.getSelected()).empty());   // 解析中は見本の候補を出さない

    REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();
    REQUIRE_FALSE(processor.isAnalysing());
    INFO(model.sourceName);
    REQUIRE(model.sourceName.contains("A2"));
    REQUIRE_FALSE(model.sourceName.contains("REFINING"));

    const int sel = model.getSelected();
    REQUIRE(model.loopCandidates(sel).empty());   // 解析が終わっても、範囲を引くまでは候補がない（D-067）
    REQUIRE(model.region(sel).settings.loop == madizer::gui::SliceSettings::loopOff);
    editor.getMainPage().getWaveform().setSearchRange(model.region(sel).start, model.region(sel).end);
    const auto list = model.loopCandidates(sel);
    REQUIRE_FALSE(list.empty());
    const double period = 48000.0 / 220.0;
    for (const auto& c : list)
    {
        const double length = (double) (c.end - c.start) * 48000.0;
        REQUIRE(c.cycles >= 1);
        REQUIRE(std::abs(length - c.cycles * period) <= 4.0 + 0.005 * c.cycles * period);
    }
    // 自動のループは一番よい候補
    REQUIRE(model.region(sel).settings.loopStart == list.front().start);
    REQUIRE(editor.getPrePage().getAnalysisView().hasPitchSource());
    file.deleteFile();
}
#endif

TEST_CASE("loop candidates are cached until the source changes")
{
    using namespace madizer::gui;
    SampleModel model;
    int calls = 0;
    const auto source = [&calls](float from, float to) {
        ++calls;
        return std::vector<LoopCandidate> { { from, from + (to - from) * 0.5f, 4, 0.9f } };
    };
    model.setCandidateSource(source, 1);
    REQUIRE(calls == 0);   // 範囲を引いたスライスがないので、何も計算しない
    model.setSearchRange(1, model.region(1).start, model.region(1).end);
    model.setSearchRange(0, model.region(0).start, model.region(0).end);
    const int afterSet = calls;
    REQUIRE(afterSet == 2);
    model.loopCandidates(0);
    model.loopCandidates(0);
    REQUIRE(calls == afterSet);
    model.setSearchRange(0, model.region(0).start, (model.region(0).start + model.region(0).end) * 0.5f);
    REQUIRE(calls == afterSet + 1);
    model.setCandidateSource(source, 2);
    REQUIRE(calls == afterSet + 1 + 2);   // 範囲を引いた 2 つのスライスだけ選び直す
}

TEST_CASE("the ANALYSIS pitch line is drawn from the pitch source")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& view = editor.getPrePage().getAnalysisView();
    REQUIRE_FALSE(view.hasPitchSource());   // 素材がないときは見本の式
    int calls = 0;
    view.setPitchSource([&calls](float, float, int points, float, float) {
        ++calls;
        return std::vector<float>((size_t) points, 0.5f);
    });
    view.setBounds(0, 0, 800, 200);
    juce::Image image(juce::Image::ARGB, 800, 200, true);
    juce::Graphics g(image);
    view.paintEntireComponent(g, true);
    REQUIRE(calls == 1);
}

#if JUCE_WINDOWS
TEST_CASE("a file loaded from the screen is sliced from its analysis and its slices sound on their keys")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    const double fs = 48000.0;
    const auto x = testsignals::join({ testsignals::silence(0.3, fs), testsignals::sawtooth(220.0, 0.3, fs),
                                       testsignals::silence(0.3, fs), testsignals::sawtooth(330.0, 0.3, fs) });
    juce::AudioBuffer<float> b(1, (int) x.size());
    b.copyFrom(0, 0, x.data(), (int) x.size());
    auto file = madizer::test::writeTempWav(b, fs);
    auto& waveform = editor.getMainPage().getWaveform();
    waveform.onFileChosen(file);
    clickButton(editor.getCropWindow(), "crop-ok");
    REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();

    auto& model = editor.getMainPage().getModel();
    REQUIRE(model.getMethod() == madizer::gui::SampleModel::transient);
    REQUIRE(model.size() >= 2);
    REQUIRE(std::abs(model.region(1).start - 0.25f) < 0.02f);   // 0.3 秒 / 1.2 秒（5 ms 前に寄せる）
    for (int i = 0; i < model.size(); ++i)
        REQUIRE(model.region(i).settings.loop == madizer::gui::SliceSettings::loopOff);

    editor.pushRegionMap();
    const auto map = processor.getRegionMap();
    REQUIRE(map != nullptr);
    REQUIRE(map->sliced);
    REQUIRE((int) map->regions.size() == model.size());
    REQUIRE(map->regions[1].key == 61);
    file.deleteFile();
}
#endif

TEST_CASE("restoring the editor state or switching A/B does not re-slice")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    auto file = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    REQUIRE(processor.loadMaterialFile(file));
    juce::String before;
    {
        MadizerAudioProcessorEditor editor(processor);
        REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
        madizer::test::pumpMessages();
        auto& waveform = editor.getMainPage().getWaveform();
        auto& model = editor.getMainPage().getModel();
        auto* method = dynamic_cast<juce::ComboBox*>(findById(waveform, "slice-method"));
        REQUIRE(method != nullptr);
        method->setSelectedItemIndex(madizer::gui::SampleModel::equal, juce::sendNotificationSync);
        REQUIRE(model.size() > 1);
        model.moveBoundary(1, model.region(1).start + 0.01f);
        waveform.setSearchRange(model.region(1).start, model.region(1).end);
        before = juce::JSON::toString(model.toVar());

        // A/B：B で別の分け方にして、A に戻すと区切りは元のまま
        editor.switchAb(1);
        auto* sens = dynamic_cast<juce::Slider*>(findById(waveform, "slice-sens"));
        REQUIRE(sens != nullptr);
        sens->setValue(0.0, juce::sendNotificationSync);   // B では SENS も変える（2 等分）
        REQUIRE(model.size() == 2);
        method->setSelectedItemIndex(madizer::gui::SampleModel::none, juce::sendNotificationSync);
        editor.switchAb(0);
        REQUIRE(juce::JSON::toString(model.toVar()) == before);
        editor.pushRegionMap();
    }
    const auto savedMap = processor.getRegionMap();
    MadizerAudioProcessorEditor reopened(processor);
    REQUIRE(juce::JSON::toString(reopened.getMainPage().getModel().toVar()) == before);
    reopened.pushRegionMap();
    REQUIRE(*processor.getRegionMap() == *savedMap);
    file.deleteFile();
}

TEST_CASE("the MODE panel edits the step list and sends the mode")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    auto file = madizer::test::writeTempWav(madizer::test::sine(220.0, 48000.0, 48000), 48000.0);
    REQUIRE(processor.loadMaterialFile(file, false));
    MadizerAudioProcessorEditor editor(processor);
    auto& panel = editor.getMainPage().getSequencePanel();
    auto& model = editor.getMainPage().getModel();
    REQUIRE(panel.getMode() == 0);   // 初期は Key Map
    auto* mode = dynamic_cast<juce::ComboBox*>(findById(panel, "play-mode"));
    mode->setSelectedItemIndex(1, juce::sendNotificationSync);
    REQUIRE(model.steps.empty());

    auto findButton = [&](const juce::String& text) -> juce::Button* {
        for (auto* c : panel.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*>(c); b != nullptr && b->getButtonText() == text)
                return b;
        return nullptr;
    };
    findButton("AUTO")->onClick();
    REQUIRE((int) model.steps.size() == model.size());
    model.select(1);
    findButton("+ STEP")->onClick();
    REQUIRE(model.steps.back() == std::vector<madizer::StepSlice> { 1 });
    model.select(2);
    panel.runStepMenu(0, (int) madizer::gui::StepMenuChoice::addSelected);
    REQUIRE(model.steps[0] == std::vector<madizer::StepSlice> { 0, 2 });
    panel.runStepMenu(0, (int) madizer::gui::StepMenuChoice::moveDown);
    REQUIRE(model.steps[1] == std::vector<madizer::StepSlice> { 0, 2 });
    const auto count = model.steps.size();
    panel.runStepMenu(1, (int) madizer::gui::StepMenuChoice::remove);
    REQUIRE(model.steps.size() == count - 1);

    editor.pushModMap();   // モードとステップ列は全体で 1 つ（M6c）
    const auto map = processor.getModMap();
    REQUIRE(map->hasPlayMode);
    REQUIRE(map->mode == madizer::PlayMode::sequence);
    REQUIRE(map->steps == model.steps);

    // 位置の表示はエンジンの位置に合わせ、行のクリックでエンジンの位置を変える
    processor.setSequencePosition(2);
    panel.setPosition(processor.getSequencePosition());
    REQUIRE(panel.getPosition() == 2);
    panel.onPositionChosen(0);
    REQUIRE(processor.getSequencePosition() == 0);
    file.deleteFile();
}

TEST_CASE("the SAMPLE view shows what the playback method uses (2026-12-12)")
{
    using Overlay = madizer::gui::WaveformView::PlaybackOverlay;
    juce::ScopedJuceInitialiser_GUI juceInit;
    MadizerAudioProcessor processor;
    MadizerAudioProcessorEditor editor(processor);
    auto& wave = editor.getMainPage().getWaveform();
    auto file = sawtoothWav();
    REQUIRE(processor.loadMaterialFile(file));
    REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();
    auto& panel = editor.getMainPage().getLayerPanel();

    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::none);   // Resample

    panel.getPlayback().setSelectedItemIndex(1, juce::sendNotificationSync);   // PSOLA
    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::psola);
    REQUIRE(wave.getPlaybackOverlay().marks.size() > 150);   // 1 秒の 220 Hz
    REQUIRE(! wave.getPlaybackOverlay().pitchHz.empty());

    panel.getPlayback().setSelectedItemIndex(3, juce::sendNotificationSync);   // Wavetable（素材から）
    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::wavetable);
    REQUIRE(wave.getPlaybackOverlay().frames.size() == 64);

    // Wavetable のまま別の素材（高さが違う）を読み直すと、フレームの位置も替わる（数が同じでも古い線を残さない）
    const auto before = wave.getPlaybackOverlay().frames;
    const auto other = testsignals::sawtooth(330.0, 1.0, 48000.0);
    juce::AudioBuffer<float> otherBuffer(1, (int) other.size());
    otherBuffer.copyFrom(0, 0, other.data(), (int) other.size());
    auto otherFile = madizer::test::writeTempWav(otherBuffer, 48000.0);
    REQUIRE(processor.loadMaterialFile(otherFile));
    REQUIRE(processor.getAnalysisWorker().waitUntilIdle(60000));
    madizer::test::pumpMessages();
    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::wavetable);
    REQUIRE(wave.getPlaybackOverlay().frames != before);
    otherFile.deleteFile();

    panel.getPlayback().setSelectedItemIndex(0, juce::sendNotificationSync);
    panel.getGrain().setToggleState(true, juce::sendNotificationSync);
    // PERIOD（初期値）：ゾーン。決めていなければ一番長い有声の区間（のこぎり波なので、ほぼ全体）
    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::grainZone);
    REQUIRE(wave.getPlaybackOverlay().zoneAuto);
    REQUIRE(wave.getPlaybackOverlay().zoneEnd - wave.getPlaybackOverlay().zoneStart > 0.8f);
    // 範囲を選んで Set Grain Zone にすると、その範囲になる
    wave.setSelection(0.3f, 0.5f);
    wave.runStretchMenu(wave.xOf(0.4f), (int) madizer::gui::StretchMenuItem::setGrainZone);
    editor.updatePlaybackOverlay();
    REQUIRE_FALSE(wave.getPlaybackOverlay().zoneAuto);
    REQUIRE(wave.getPlaybackOverlay().zoneStart == Catch::Approx(0.3f).margin(0.001f));
    REQUIRE(wave.getPlaybackOverlay().zoneEnd == Catch::Approx(0.5f).margin(0.001f));
    // CLOUD：SPRAY の帯
    panel.getGrainPeriod().setToggleState(false, juce::sendNotificationSync);
    editor.updatePlaybackOverlay();
    REQUIRE(wave.getPlaybackOverlay().mode == Overlay::grain);
    REQUIRE(wave.getPlaybackOverlay().spray == Catch::Approx(0.01).margin(0.002));   // SPRAY 10 ms ÷ 1 秒
    REQUIRE(editor.createComponentSnapshot(editor.getLocalBounds()).isValid());
    file.deleteFile();
}
