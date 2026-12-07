#include <catch2/catch_test_macros.hpp>

#include "gui/Palette.h"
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

    auto* shift = findKnob(editor, "layer1.shift");
    REQUIRE(shift != nullptr);
    dropSource(*shift, "ENV 2");
    dropSource(*shift, "MACRO 3");
    REQUIRE(matrix.linksTo("layer1.shift").size() == 2);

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
    waveform->stepCandidate(+1);
    waveform->stepCandidate(+1);
    const auto b = editor.captureState();
    REQUIRE_FALSE(juce::JSON::toString(a) == juce::JSON::toString(b));

    editor.switchAb(0);
    REQUIRE(juce::JSON::toString(editor.captureState()) == juce::JSON::toString(a));
    editor.switchAb(1);
    REQUIRE(juce::JSON::toString(editor.captureState()) == juce::JSON::toString(b));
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
    REQUIRE(macros.getY() - bottom.getY() == 16);    // 上に見出しの行を置かない
    REQUIRE(macros.getHeight() == 96);
    REQUIRE(findById(editor, "keyboard")->getWidth() >= 720);
}

TEST_CASE("palette matches the values taken from reference image 1 (D-060)")
{
    using namespace madizer::gui;
    REQUIRE(palette::background == juce::Colour(0xff0d0e11));
    REQUIRE(palette::panel == juce::Colour(0xff1d1e21));
    REQUIRE(palette::raised == juce::Colour(0xff222329));
    REQUIRE(palette::outline == juce::Colour(0xff35353b));
    REQUIRE(palette::text == juce::Colour(0xffd0d0d0));
    REQUIRE(palette::selection == juce::Colour(0xff3b2f5f));
    REQUIRE(palette::tabSelected == juce::Colour(0xff382372));
    REQUIRE(palette::accent == juce::Colour(0xff9170ee));
    REQUIRE(palette::line == juce::Colour(0xffa17ffb));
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

    // パネルどうしの間は 16
    const auto waveform = boundsInEditor(editor, *findById(editor, "waveform"));
    const auto slice = boundsInEditor(editor, *findById(editor, "slice"));
    const auto env = boundsInEditor(editor, *findById(editor, "env"));
    const auto layers = boundsInEditor(editor, *findById(editor, "layers"));
    REQUIRE(slice.getX() - waveform.getRight() == 16);
    REQUIRE(env.getY() - waveform.getBottom() == 16);
    REQUIRE(waveform.getX() - layers.getRight() == 16);

    // ENV と LFO は横に並び、間は 16（LFO は ENV の窓を短くして詰め込む）
    const auto lfo = boundsInEditor(editor, *findById(editor, "lfo"));
    REQUIRE(lfo.getX() - env.getRight() == 16);
    REQUIRE(lfo.getY() == env.getY());
    REQUIRE(lfo.getRight() == waveform.getRight());
}
