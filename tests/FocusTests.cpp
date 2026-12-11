// D-016：キーを受け取ったあと、Windows のフォーカスを DAW の窓に返すか（10 §3.1、§3.3 の④）。
// 本物の窓を 2 つ作る：DAW の代わりの窓と、その中に入れるプラグインの窓（DAW がプラグインの画面を入れるのと同じ形）。
// 確かめられるのは「Windows のフォーカスが戻ること」まで。DAW がスペースを受け取るかは DAW で確かめる。
#include <catch2/catch_test_macros.hpp>

#include "gui/HostFocus.h"
#include "gui/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>

namespace
{
HWND hwndOf(juce::Component& c)
{
    return static_cast<HWND>(c.getPeer()->getNativeHandle());
}

// JUCE の非同期の呼び出し（TextEditor の Enter・Esc、callAsync）は Windows のメッセージで届くので、自分で回す
void pumpMessages()
{
    for (int i = 0; i < 20; ++i)
    {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        Sleep(5);
    }
}

juce::Label* editableLabel(juce::Component& root)
{
    for (auto* c : root.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(c); label != nullptr && label->isEditableOnDoubleClick())
            return label;
    return nullptr;
}

// DAW の窓の代わり
struct HostWindow : juce::Component
{
    HostWindow()
    {
        setWantsKeyboardFocus(true);
        setBounds(200, 200, 400, 300);
        addToDesktop(juce::ComponentPeer::windowHasTitleBar);
        setVisible(true);
    }
    ~HostWindow() override { removeFromDesktop(); }
};

// プラグインの窓：DAW の窓の子の窓として入れる。中の部品はクリックでキーを取らない（エディタと同じ）
struct PluginWindow : juce::Component
{
    explicit PluginWindow(HostWindow& host)
    {
        addAndMakeVisible(knob);
        setBounds(0, 0, 200, 150);
        knob.setBounds(10, 10, 80, 100);
        madizer::gui::disableKeyboardFocus(*this);
        addToDesktop(0, hwndOf(host));
        setVisible(true);
    }
    ~PluginWindow() override { removeFromDesktop(); }
    madizer::gui::Knob knob { "VOL", 0.0, 10.0, 1.0 };
};
} // namespace

TEST_CASE("after a typed value is entered or cancelled, Windows focus goes back to the host window (D-016)")
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    HostWindow host;
    PluginWindow plugin(host);
    pumpMessages();
    SetFocus(hwndOf(host));
    REQUIRE(GetFocus() == hwndOf(host));

    auto* label = editableLabel(plugin.knob);
    REQUIRE(label != nullptr);

    SECTION("Enter")
    {
        label->showEditor();
        REQUIRE(GetFocus() == hwndOf(plugin));   // 入力中はプラグインの窓がキーを受け取る
        auto* editor = label->getCurrentTextEditor();
        REQUIRE(editor != nullptr);
        editor->setText("5");
        editor->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        pumpMessages();
        REQUIRE(label->getCurrentTextEditor() == nullptr);
        REQUIRE(plugin.knob.getSlider().getValue() == 5.0);
        REQUIRE(GetFocus() == hwndOf(host));
    }
    SECTION("Escape")
    {
        label->showEditor();
        REQUIRE(GetFocus() == hwndOf(plugin));
        label->getCurrentTextEditor()->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        pumpMessages();
        REQUIRE(label->getCurrentTextEditor() == nullptr);
        REQUIRE(plugin.knob.getSlider().getValue() == 1.0);
        REQUIRE(GetFocus() == hwndOf(host));
    }
}

TEST_CASE("the remembered host window is kept while the plugin already has focus, and a gone window falls back to the root")
{
    using namespace madizer::gui;
    juce::ScopedJuceInitialiser_GUI juceInit;
    HostWindow host;
    PluginWindow plugin(host);
    pumpMessages();

    // PRE の選択中（プラグインがすでにフォーカスを持つ）に数値を入力しても、DAW の窓を忘れない
    SetFocus(hwndOf(host));
    rememberHostFocus(plugin);
    SetFocus(hwndOf(plugin));
    rememberHostFocus(plugin);
    giveBackHostFocus(plugin);
    REQUIRE(GetFocus() == hwndOf(host));

    // フォーカスがプラグインの外にあるときは動かさない
    {
        HostWindow other;
        pumpMessages();
        SetFocus(hwndOf(other));
        giveBackHostFocus(plugin);
        REQUIRE(GetFocus() == hwndOf(other));

        // 覚えた窓が消えたら、DAW のいちばん外の窓に返す
        rememberHostFocus(plugin);
    }
    pumpMessages();
    SetFocus(hwndOf(plugin));
    giveBackHostFocus(plugin);
    REQUIRE(GetFocus() == hwndOf(host));
}
#endif
