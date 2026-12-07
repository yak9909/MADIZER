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
} // namespace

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
                     "layers", "layer", "waveform", "slice", "env", "env-graph", "sequence", "macros", "bottom" })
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

    const juce::StringArray ids { "header", "layers", "layer", "waveform", "slice", "env", "sequence", "bottom" };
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

    for (auto id : { "header", "tabs", "layers", "layer", "waveform", "slice", "env", "env-graph", "sequence", "macros", "bottom" })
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
}
