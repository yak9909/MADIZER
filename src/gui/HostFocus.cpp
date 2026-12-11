#include "gui/HostFocus.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace madizer::gui
{
#if JUCE_WINDOWS
namespace
{
// 覚えておく窓は 1 つだけ（つまみごと・ページごとに持つと、PRE の選択中に数値を入力したときに食い違う）
HWND rememberedFocus = nullptr;

HWND pluginWindow(juce::Component& c)
{
    if (auto* peer = c.getPeer())
        return static_cast<HWND>(peer->getNativeHandle());
    return nullptr;
}

bool isInside(HWND plugin, HWND window)
{
    return window != nullptr && (window == plugin || IsChild(plugin, window));
}
} // namespace

void rememberHostFocus(juce::Component& inPlugin)
{
    const auto plugin = pluginWindow(inPlugin);
    const auto focus = GetFocus();
    if (plugin == nullptr || isInside(plugin, focus))
        return;
    rememberedFocus = focus;
}

void giveBackHostFocus(juce::Component& inPlugin)
{
    const auto plugin = pluginWindow(inPlugin);
    if (plugin == nullptr || ! isInside(plugin, GetFocus()))
        return;   // もう DAW などがフォーカスを持っている
    auto target = rememberedFocus;
    // すぐ上の親の窓には返さない：JUCE がキーを送っても読まない窓なので、返しても直らない
    if (target == nullptr || ! IsWindow(target) || isInside(plugin, target))
        target = GetAncestor(plugin, GA_ROOT);
    if (target != nullptr && target != plugin)
        SetFocus(target);
}
#else
void rememberHostFocus(juce::Component&) {}
void giveBackHostFocus(juce::Component&) {}
#endif

void giveBackHostFocusAsync(juce::Component& inPlugin)
{
    juce::Component::SafePointer<juce::Component> safe(&inPlugin);
    juce::MessageManager::callAsync([safe] {
        if (safe != nullptr)
            giveBackHostFocus(*safe);
    });
}
} // namespace madizer::gui
