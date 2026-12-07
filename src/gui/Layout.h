#pragma once

// 余白と大きさ（10 §3.6、D-063）。すべて 8 の倍数。ほかの場所に余白の数字を書かない。
namespace madizer::gui::layout
{
inline constexpr int margin = 16;   // 窓の端とパネルの間
inline constexpr int gap = 16;      // パネルどうしの間
inline constexpr int pad = 16;      // パネルの内側の余白
inline constexpr int space = 8;     // 部品どうしの間
inline constexpr int row = 32;      // ボタン・ドロップダウンの高さ
inline constexpr int titleBar = 40; // パネルの見出しの行（上の余白を含む）
inline constexpr int label = 16;    // 小さな見出し・つまみの名前と値の行
inline constexpr int knobW = 56;    // つまみの欄の幅
inline constexpr int knobH = 72;    // つまみの欄の高さ（本体 40 ＋ 名前 16 ＋ 値 16）
inline constexpr int smallKnobW = 48;

inline constexpr int windowW = 1280;
inline constexpr int windowH = 840;
inline constexpr int header = 56;
inline constexpr int bottom = 128;

// MAIN ページ（案 1）
inline constexpr int leftColumn = 248;
inline constexpr int rightColumn = 288;
inline constexpr int layersPanel = titleBar + space + 4 * row + 3 * space + pad; // 216
inline constexpr int lowerRow = 232;
inline constexpr int envKnobs = 2 * knobW + space;                       // A・D・S・R を 2 行 2 列
inline constexpr int envPanel = 368;   // ENV の欄の幅。残りの幅に LFO を置く（10 §3.5.1）
inline constexpr int ruler = 24;
} // namespace madizer::gui::layout
