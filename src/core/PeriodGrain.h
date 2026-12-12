#pragma once

#include "core/Analysis.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace madizer
{
// GRAIN の PERIOD（1 周期の粒。2026-12-12 夜。ユーザーの指摘「GRAIN が全然違う。選択範囲に GRAIN ゾーンを作り、その中を範囲に。
// MELT・BREATH・SEAM などを実装。Spinal を参考に」。考え方は Spinal の GRAIN の解析（リポジトリの外のメモ）に学び、値と作りは自分で決めた。05 §3.5）。
// ゾーン（GRAIN IN〜OUT）の中の周期の位置から粒を選び、キーの高さの周期ごとに 1 つずつ並べる。キーを押している間ずっと鳴る。
// - 粒は印のまわり ±1 周期（出力の周期の長さに、フォルマントの倍率をかけた幅）を、1 周期 tableHalf 点の表に読む。
// - MELT：前の表へ周期ごとに α ずつ寄せる（指数の平均。α = 1 − exp(−周期 ÷ MELT の時間)）。平均で下がる音量は RMS の比で戻す。
// - SEAM オン：表の後半（印から次の印まで）を端から端に並べ、終わりの SEAM WIDTH の分を次の表の頭の値と傾きにエルミート曲線で合わせる。
//   オフ：表の全体を左右非対称のハン窓で重ねる（隣の窓が補い合う）。
// - BREATH：声は「元の音 − 残り（HarmonicModel）」から読み、残り（息・子音）はゾーンの中の乱数の位置から短い粒で、溶かさずに足す。
// - RANDOM：次の粒の歩幅（ゾーンの粒の数に対する割合）。端で折り返す。0 なら START に一番近い粒だけ。
// - LAYERS：違う粒の流れを 1〜4 本、混ぜる。WIDTH：流れを左右に広げる。
// - HUMAN：負で粒ごとの音量をならす。正で歌い手のような揺れ（ゆっくりした漂い・速い震え・周期ごとの揺らぎと音量の揺らぎ）を足す。
// 確保は prepare だけ（オーディオスレッドで確保しない）
class PeriodGrain
{
public:
    struct Settings
    {
        float random = 0.5f;      // 0〜1
        float meltMs = 0.0f;      // 0〜1000
        float breath = 1.0f;      // 0〜1
        float human = 0.0f;       // -1〜1
        bool seam = true;
        float seamWidth = 0.25f;  // 0.02〜1（周期に対する割合）
        int layers = 1;           // 1〜4
        float width = 0.0f;       // 0〜1
    };
    struct Source
    {
        const juce::AudioBuffer<float>* audio = nullptr;
        const Analysis* analysis = nullptr;   // 周期の位置（pitchMarkTimes）と、あれば残り（harmonic）
        double hostRate = 44100.0;
        double zoneStart = 0.0, zoneEnd = 0.0;   // 素材のサンプル
        // Resynth の GRAIN（2026-12-13）：粒の 1 周期を、素材から切り出す代わりに倍音の表（HarmonicModel）から作る。
        // フォルマントは包絡で動かし（読む速さは変えない）、倍音は harmonics まで。表がない刻み（無声）は素材から切り出す
        bool harmonic = false;
        int harmonics = HarmonicModel::maxHarmonics;
    };

    void prepare();
    // 鳴らし始め。ゾーンの中の周期を数え、元の高さ（周期の中央値）を決める。startPosition は RANDOM 0 のときの粒（一番近い印）
    // 鳴らせる周期がなければ false（無音）
    bool start(const Source& source, double startPosition, std::uint32_t seed);
    // 1 サンプル。pitchScale は元の高さに対する倍率、formant は粒を読む速さの倍率（1 でフォルマントを保つ、pitchScale で高さと一緒に動く）
    void next(const Source& source, const Settings& s, double pitchScale, double formant, float& left, float& right);
    bool isReady() const { return ready; }
    double zoneHz() const { return baseHz; }
    double zoneFirstMark() const { return zoneFrom; }   // ゾーンの最初の印（素材のサンプル。ここに着いたら粒に切り替える）
    double zoneLastMark() const { return zoneTo; }
    double playingPosition() const { return currentMark; }   // 今の周期の粒の印（1 本目の流れ。カーソル用）

    // ゾーンを決めていないときの初期値：一番長く続く有声の区間（周期の間隔が前の間隔の 1.5 倍を超えずに続く所）。素材のサンプル。
    // 有声がなければ {0, 0}
    static std::pair<double, double> defaultZone(const Analysis& analysis);

    static constexpr int tableHalf = 512;   // 1 周期の点の数（表は印の前後 1 周期ずつで 2 × tableHalf + 1 点）
    static constexpr int maxLayers = 4;

private:
    static constexpr int tableSize = 2 * tableHalf + 4;   // 端の補間のぶん
    using Table = std::array<std::vector<float>, 2>;
    void buildNext(const Source& source, const Settings& s, double pitchScale, double formant);
    float readTable(const std::vector<float>& t, double phase) const;   // phase は -1〜1（0 が印）
    double randomUniform();   // 0〜1
    int walk(int index, float random);

    Table current, held, fresh;   // 今の周期の表、MELT の状態（次の周期の表）、作ったばかりの表
    bool ready = false, first = true;
    int markFrom = 0, markTo = 0;    // ゾーンの印の番号 [markFrom, markTo)
    double baseHz = 0.0;             // ゾーンの元の高さ
    double medianGap = 100.0;        // ゾーンの周期の間隔の中央値（素材のサンプル）
    int half = tableHalf;            // このノートの表の 1 周期の点の数（最初の周期の長さで決める）
    double zoneFrom = 0.0, zoneTo = 0.0, currentMark = 0.0, nextMark = 0.0;
    std::array<int, maxLayers> streamIndex {};
    double periodNow = 100.0, periodNext = 100.0;   // 出力のサンプル数
    double phaseSamples = 0.0;       // 今の周期の頭からのサンプル数
    double meltGain = 1.0, pendingGain = 1.0, freshPower = 0.0, heldPower = 0.0;
    float currentShimmer = 1.0f;
    std::array<double, 2> seamValue {}, seamSlope {};   // 今の周期の終わりを曲げる量（値の差、傾きの差 × 曲げる長さ）
    double seamFrom = 1.0;                              // 曲げ始める位相
    double medianRms = 0.0;
    // HUMAN の揺れ（セント）と、その目標・残り時間（出力のサンプル数）
    double driftCents = 0.0, driftTarget = 0.0, driftLeft = 0.0;
    double tremorCents = 0.0, tremorTarget = 0.0, tremorLeft = 0.0;
    float shimmer = 1.0f;
    // BREATH の粒
    struct BreathGrain
    {
        double from = 0.0;
        int age = -1;
    };
    static constexpr int breathLength = 1024, breathHop = breathLength / 4;
    std::array<BreathGrain, 4> breathGrains;
    int untilBreath = 0;
    std::vector<float> breathWindow;
    std::uint32_t rng = 1;
    // Resynth の GRAIN：流れごとの倍音の表と、作ったときの刻みと設定（同じなら作り直さない）
    HarmonicTableBuilder harmonicBuilder;
    std::array<std::vector<float>, maxLayers> harmonicTables;
    std::array<int, maxLayers> harmonicFrame {};
    std::array<HarmonicTableBuilder::Params, maxLayers> harmonicParams {};
    std::array<bool, maxLayers> harmonicVoiced {};
};
} // namespace madizer
