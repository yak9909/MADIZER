#pragma once

// 画面の見本の中身（スライス・波形・ループ候補・レイヤーの名前・ENV のセット B・PRE のスライスの処理）を出すか（M7）。
// 製品では出さない（素材なし・分けない・レイヤー 1 つ・ステップ列なし・ENV は初期値で始まる）。
// スクリーンショット（[snapshot]）と、見本の中身を前提に書いた画面のテストでは出す（テストの起動時に true にする）
namespace madizer::gui::demo
{
inline bool& enabled()
{
    static bool on = false;
    return on;
}
} // namespace madizer::gui::demo
