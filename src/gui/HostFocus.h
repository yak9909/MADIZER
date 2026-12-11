#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace madizer::gui
{
// D-016：キーを受け取るとき（数値の入力欄、PRE の選択中）は、プラグインの窓が Windows のフォーカスを取る。
// JUCE の giveAwayKeyboardFocus() は JUCE の中の印を外すだけで、Windows のフォーカスはプラグインの窓に残る。
// JUCE は受け取らなかったキーをすぐ上の親の窓に PostMessage で送るが、FL Studio・REAPER はそれを読まない（10 §3.2）。
// そこで、取る直前のフォーカスの窓を覚えておき、終わったらそこへ返す。Windows 以外では何もしない。

// キーを取る直前に呼ぶ。フォーカスがすでにプラグインの窓の中にあるとき（PRE の選択中に数値を入力する、など）は、
// 前に覚えた窓をそのまま残す
void rememberHostFocus(juce::Component& inPlugin);

// フォーカスがプラグインの窓の中にあるときだけ、覚えた窓に返す。覚えた窓がもうないときは DAW のいちばん外の窓に返す
void giveBackHostFocus(juce::Component& inPlugin);

// 入力欄が消えたあとに返す（Label の onEditorHide は入力欄を消す前に呼ばれるので、その場では返さない）
void giveBackHostFocusAsync(juce::Component& inPlugin);
} // namespace madizer::gui
