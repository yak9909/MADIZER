#pragma once

// 余白と大きさ（10 §3.6、D-063）。すべて 8 の倍数（4 は線や小さな飾りだけ）。ほかの場所に余白の数字を書かない。
// 2026-12-08：余白が多すぎて入りきらない、という指摘で詰めた（Vital・Serum の詰め方。D-069）
namespace madizer::gui::layout
{
inline constexpr int margin = 8;    // 窓の端とパネルの間
inline constexpr int gap = 8;       // パネルどうしの間
inline constexpr int pad = 8;       // パネルの内側の余白
inline constexpr int space = 8;     // 部品どうしの間
inline constexpr int dragStart = 4; // 行・帯の見出しを押してから、並べ替えを始めるまでの縦の動き（それより小さければクリック）
inline constexpr int row = 24;      // ボタン・ドロップダウンの高さ
inline constexpr int titleBar = 32; // パネルの見出しの行（上の余白を含む）
inline constexpr int label = 16;    // 小さな見出し・つまみの名前と値の行
inline constexpr int knobW = 48;    // つまみの欄の幅
inline constexpr int knobH = 64;    // つまみの欄の高さ（本体 32 ＋ 名前 16 ＋ 値 16）
inline constexpr int smallKnobW = 48;
// つまみ以外の部品（ドロップダウン・ボタン・切り替え）に下に名前を付けたひとまとまり。つまみの段（knobH）の上下の真ん中に置く
inline constexpr int captionedH = row + space + label;   // 48

inline constexpr int windowW = 1280;
inline constexpr int windowH = 840;
inline constexpr int header = 48;
inline constexpr int bottom = 112;

// MAIN ページ（案 1）
inline constexpr int leftColumn = 240;
inline constexpr int rightColumn = 264;
inline constexpr int layerRow = 32;   // LAYERS の 1 行（24 では窮屈だった。2026-12-08）
// 中身は見出しの行の下に space を空けて始まる（Panel::getContentBounds）。以前はこの space を数えておらず、最後の行が下の縁に食い込んでいた
inline constexpr int layersPanel = titleBar + space + 4 * layerRow + 3 * space + pad;   // 200
inline constexpr int layerColumn = 56;     // LAYER の欄のつまみの列（224 = 56 × 4。どの段も同じ列にそろえる）
inline constexpr int lowerRow = 296;
inline constexpr int envPanel = 336;   // ENV の欄の幅。残りの幅に LFO を置く（10 §3.5.1）
inline constexpr int eqPlot = 128;   // PRE の Harmonic EQ の棒の欄の高さ（番号の行 label は別）
// PRE ページ：左の列の上から下までが PROCESS（2026-12-09 のユーザーの図。幅は図の比で約 3 割）。
// 右の残りの上に SOURCE CHAIN と SLICE CHAIN を半分ずつ、下に ANALYSIS（高さ lowerRow）
inline constexpr int preProcessColumn = 384;
// MOD ページ：左の列の上から下までが SOURCES（幅 leftColumn）、右の上に MATRIX、右の下に LFO（高さ lowerRow）。
// MATRIX の 1 行（高さ layerRow）の列の幅
inline constexpr int matrixSource = 144;
inline constexpr int matrixTarget = 200;
inline constexpr int matrixMode = 80;
// FX ページ：左に VOICE FX、右に MASTER FX のチェーン（幅は MAIN の右の列と同じ）、中央に設定の欄
inline constexpr int fxChainColumn = 264;
inline constexpr int ruler = 24;   // ENV の時間の目盛り（16 では数字の下が切れていた。2026-12-08）
} // namespace madizer::gui::layout
