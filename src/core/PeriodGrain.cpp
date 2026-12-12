#include "core/PeriodGrain.h"

#include <algorithm>
#include <cmath>
#include <tuple>

namespace madizer
{
namespace
{
constexpr double pi = 3.141592653589793;

// 4 点のエルミート補間（範囲の外は 0。Resample と同じ）
float hermiteAt(const float* data, int n, double pos)
{
    const int i = (int) std::floor(pos);
    const float t = (float) (pos - (double) i);
    const auto at = [data, n](int k) { return k >= 0 && k < n ? data[k] : 0.0f; };
    const float y0 = at(i - 1), y1 = at(i), y2 = at(i + 1), y3 = at(i + 2);
    const float c1 = 0.5f * (y2 - y0);
    const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
    return ((c3 * t + c2) * t + c1) * t + y1;
}

double markTime(const Analysis& a, size_t i)
{
    return a.pitchMarkTimes.size() == a.pitchMarks.size() ? a.pitchMarkTimes[i] : (double) a.pitchMarks[i];
}

// HUMAN の揺れの大きさ（自分で決めた値。歌い手の声の揺れの目安：ゆっくりした漂いは数十セント、震えは十数セント、
// 周期ごとの揺らぎ（ジッター）は 1% 前後、音量の揺らぎ（シマー）は数 %）
constexpr double driftMaxCents = 25.0, tremorMaxCents = 12.0, jitterMax = 0.01, shimmerMax = 0.08;
} // namespace

void PeriodGrain::prepare()
{
    for (auto* t : { &current, &held, &fresh })
        for (auto& c : *t)
            c.assign((size_t) tableSize, 0.0f);
    harmonicTable.assign((size_t) HarmonicTableBuilder::tableSize, 0.0f);
    harmonicWave.assign((size_t) tableSize, 0.0f);
    partialAmps.assign((size_t) HarmonicTableBuilder::tableSize / 2, 0.0f);
    partialPhases.assign((size_t) HarmonicTableBuilder::tableSize / 2, 0.0f);
    breathWindow.resize((size_t) breathLength);
    for (int i = 0; i < breathLength; ++i)
        breathWindow[(size_t) i] = 0.5f - 0.5f * (float) std::cos(2.0 * pi * i / breathLength);
}

double PeriodGrain::randomUniform()
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (double) (rng >> 8) / 16777216.0;
}

std::pair<double, double> PeriodGrain::defaultZone(const Analysis& a)
{
    const size_t n = a.pitchMarks.size();
    if (n < 3)
        return { 0.0, 0.0 };
    size_t bestFrom = 0, bestTo = 0, runFrom = 0;
    double bestLength = 0.0;
    for (size_t i = 1; i <= n; ++i)
    {
        bool continues = false;
        if (i < n && i >= 2)
        {
            const double gap = markTime(a, i) - markTime(a, i - 1), previous = markTime(a, i - 1) - markTime(a, i - 2);
            continues = gap <= 1.5 * previous && gap * 1.5 >= previous;
        }
        else if (i == 1)
            continues = true;
        if (! continues)
        {
            const size_t runTo = i - 1;   // [runFrom, runTo] の印が続いている
            if (runTo > runFrom && markTime(a, runTo) - markTime(a, runFrom) > bestLength)
            {
                bestLength = markTime(a, runTo) - markTime(a, runFrom);
                bestFrom = runFrom;
                bestTo = runTo;
            }
            runFrom = i - 1;
        }
    }
    if (bestTo <= bestFrom)
        return { 0.0, 0.0 };
    const double half = 0.5 * (markTime(a, bestFrom + 1) - markTime(a, bestFrom));
    return { juce::jmax(0.0, markTime(a, bestFrom) - half), juce::jmin((double) a.numSamples, markTime(a, bestTo) + half) };
}

bool PeriodGrain::start(const Source& source, double startPosition, std::uint32_t seed)
{
    ready = false;
    first = true;
    rng = seed != 0 ? seed : 0x9e3779b9u;
    if (source.analysis == nullptr || source.audio == nullptr || source.analysis->pitchMarks.size() < 2)
        return false;
    const auto& a = *source.analysis;
    double from = source.zoneStart, to = source.zoneEnd;
    if (to <= from)
        std::tie(from, to) = defaultZone(a);
    const size_t n = a.pitchMarks.size();
    const auto firstAtOrAfter = [&](double t) {
        size_t lo = 0, hi = n;
        while (lo < hi)
        {
            const size_t mid = (lo + hi) / 2;
            if (markTime(a, mid) < t)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo;
    };
    markFrom = (int) firstAtOrAfter(from);
    markTo = (int) firstAtOrAfter(to);
    if (markTo - markFrom < 2)
        return false;

    // 元の高さ：ゾーンの周期の間隔の中央値（声の途切れの大きな間隔に引っぱられない）。多ければ間引いて最大 255 個
    std::array<double, 255> gaps {};
    const int count = markTo - markFrom - 1;
    const int take = juce::jmin(count, (int) gaps.size());
    for (int k = 0; k < take; ++k)
    {
        const size_t i = (size_t) (markFrom + (int) ((long long) k * count / take));
        gaps[(size_t) k] = markTime(a, i + 1) - markTime(a, i);
    }
    std::nth_element(gaps.begin(), gaps.begin() + take / 2, gaps.begin() + take);
    medianGap = gaps[(size_t) (take / 2)];
    if (medianGap <= 1.0)
        return false;
    baseHz = a.sampleRate / medianGap;
    // 粒は印の前後を読むので、素材の端から 2 周期より近い印は使わない（素材の外の 0 を読むと、粒の中に段差ができる）
    const double margin = 2.0 * medianGap, lastUsable = (double) source.audio->getNumSamples() - margin;
    while (markFrom < markTo && markTime(a, (size_t) markFrom) < margin)
        ++markFrom;
    while (markTo > markFrom && markTime(a, (size_t) markTo - 1) > lastUsable)
        --markTo;
    if (markTo - markFrom < 2)
        return false;
    zoneFrom = markTime(a, (size_t) markFrom);
    zoneTo = markTime(a, (size_t) markTo - 1);

    // HUMAN でならす音量の基準：粒の RMS の中央値（多ければ間引いて最大 63 個）
    std::array<double, 63> levels {};
    const int takeLevels = juce::jmin(markTo - markFrom, (int) levels.size());
    const float* data = source.audio->getReadPointer(0);
    const int length = source.audio->getNumSamples();
    for (int k = 0; k < takeLevels; ++k)
    {
        const double centre = markTime(a, (size_t) (markFrom + (int) ((long long) k * (markTo - markFrom) / takeLevels)));
        double power = 0.0;
        const int lo = juce::jmax(0, (int) (centre)), hi = juce::jmin(length, (int) (centre + medianGap));
        for (int i = lo; i < hi; ++i)
            power += (double) data[i] * data[i];
        levels[(size_t) k] = std::sqrt(power / juce::jmax(1, hi - lo));
    }
    std::nth_element(levels.begin(), levels.begin() + takeLevels / 2, levels.begin() + takeLevels);
    medianRms = levels[(size_t) (takeLevels / 2)];

    // 流れの最初の粒：1 本目は START に一番近い印（RANDOM 0 のときはこの粒だけ）、ほかはゾーンの中の乱数
    int nearest = (int) firstAtOrAfter(startPosition);
    nearest = juce::jlimit(markFrom, markTo - 1, nearest);
    if (nearest > markFrom && std::abs(markTime(a, (size_t) nearest - 1) - startPosition) < std::abs(markTime(a, (size_t) nearest) - startPosition))
        --nearest;
    streamIndex[0] = nearest;
    for (int s = 1; s < maxLayers; ++s)
        streamIndex[(size_t) s] = markFrom + juce::jmin(markTo - markFrom - 1, (int) (randomUniform() * (markTo - markFrom)));

    phaseSamples = 0.0;
    meltGain = 1.0;
    driftCents = driftTarget = tremorCents = tremorTarget = 0.0;
    driftLeft = tremorLeft = 0.0;
    shimmer = 1.0f;
    for (auto& g : breathGrains)
        g.age = -1;
    untilBreath = 0;
    ready = true;
    return true;
}

int PeriodGrain::walk(int index, float random)
{
    const int n = markTo - markFrom;
    if (n <= 1 || random <= 0.0f)
        return index;
    const double reach = juce::jmax(1.0, (double) random * n);
    int step = (int) std::lround((randomUniform() * 2.0 - 1.0) * reach);
    if (step == 0)
        step = randomUniform() < 0.5 ? -1 : 1;   // 同じ粒を続けない
    // 端で折り返す（往復の並びの長さ 2n − 2）
    const int span = 2 * n - 2;
    int m = (index - markFrom + step) % span;
    if (m < 0)
        m += span;
    if (m >= n)
        m = span - m;
    return markFrom + m;
}

float PeriodGrain::readTable(const std::vector<float>& t, double phase) const
{
    // phase -1〜1 を点 0〜2 × half に
    const double pos = juce::jlimit(0.0, (double) (2 * half), (phase + 1.0) * half);
    return hermiteAt(t.data(), 2 * half + 1, pos);
}

void PeriodGrain::buildNext(const Source& source, const Settings& s, double pitchScale, double formant)
{
    const auto& a = *source.analysis;
    const double hostRate = source.hostRate;
    const double sourcePerHost = a.sampleRate / hostRate;
    const double human = juce::jlimit(-1.0, 1.0, (double) s.human);

    // 周期の長さ（出力のサンプル数）と HUMAN の揺れ
    double length = hostRate / juce::jmax(1.0, baseHz * pitchScale);
    shimmer = 1.0f;
    if (human > 0.0)
    {
        driftLeft -= length;
        if (driftLeft <= 0.0)
        {
            driftTarget = (randomUniform() * 2.0 - 1.0) * driftMaxCents * human;
            driftLeft = (0.3 + 0.5 * randomUniform()) * hostRate;
        }
        driftCents += (driftTarget - driftCents) * (1.0 - std::exp(-length / (0.2 * hostRate)));
        tremorLeft -= length;
        if (tremorLeft <= 0.0)
        {
            tremorTarget = (randomUniform() * 2.0 - 1.0) * tremorMaxCents * human;
            tremorLeft = (0.06 + 0.08 * randomUniform()) * hostRate;
        }
        tremorCents += (tremorTarget - tremorCents) * (1.0 - std::exp(-length / (0.03 * hostRate)));
        length *= std::pow(2.0, -(driftCents + tremorCents) / 1200.0) * (1.0 + (randomUniform() * 2.0 - 1.0) * jitterMax * human);
        shimmer = (float) (1.0 + (randomUniform() * 2.0 - 1.0) * shimmerMax * human);
    }
    length = juce::jlimit(hostRate / 2000.0, hostRate / 25.0, length);
    // 表の点の数（1 周期ぶん）：最初の周期の長さの 2 倍（32〜512）。出力の 1 サンプルより細かければ足りるので、高いキーほど少なくて済む
    // （ずっと 512 点だと、2 オクターブ上の 8 音で実時間を超えた。2026-12-12 夜の計測）。1 オクターブより下げると少し粗くなる
    if (first)
        half = juce::jlimit(32, tableHalf, (int) std::ceil(2.0 * length));
    // SEAM オンは表の後半（印から次の印まで）しか使わないので、前半は作らない（補間の分だけ少し前から）
    const int from = s.seam ? half - 3 : 0, to = 2 * half;

    // 粒を読む幅（素材のサンプル。表の 1 周期ぶん）：出力の周期 × 読む速さ。formant 1 で元の速さ（フォルマントを保つ）
    const double span = length * sourcePerHost * juce::jlimit(0.125, 8.0, formant);
    const auto& audio = *source.audio;
    const int length0 = audio.getNumSamples();
    const int channels = juce::jmin(2, audio.getNumChannels());
    const HarmonicModel* model = a.harmonic.get();
    // 声と息を分けるのは、BREATH の値によらずモデルがあるときいつも（100% だけ分けないと、元の音の息と残りの粒の息が二重になった）
    const bool split = model != nullptr && model->residual.getNumSamples() == length0;
    const int streams = juce::jlimit(1, maxLayers, s.layers);
    for (auto& c : fresh)
        std::fill(c.begin() + from, c.begin() + to + 1, 0.0f);

    double singlePower = 0.0;
    for (int st = 0; st < streams; ++st)
    {
        auto& index = streamIndex[(size_t) st];
        if (! first)
            index = walk(index, s.random);
        const double centre = markTime(a, (size_t) index);
        if (st == 0)
            nextMark = centre;
        // この粒の元の周期（次の印までの間隔。飛んでいれば中央値）
        double own = index + 1 < (int) a.pitchMarks.size() ? markTime(a, (size_t) index + 1) - centre : medianGap;
        if (own < 0.5 * medianGap || own > 2.0 * medianGap)
            own = medianGap;
        // 下げて、1 出力周期で元の 1 周期より長く読むとき（span > own）は、印から元の 1 周期を越えた所に次の声門のパルスがあり、
        // そのままだとパルスの間隔が元のまま並んで高さが下がって聞こえない。PSOLA と同じく、印のまわり ±1 周期をハンの窓で切り、
        // その外は 0 にする（粒の間はすき間）。±0 で変えないよう、越えた量（25% まで）に応じてなめらかに効かせる
        const double excess = juce::jlimit(0.0, 1.0, (span / own - 1.0) / 0.25);
        // 左右：流れを WIDTH で広げる（真ん中で 1 の等パワー）
        double gl = 1.0, gr = 1.0;
        if (streams > 1 && s.width > 0.0f)
        {
            const double p = (double) s.width * (2.0 * st / (streams - 1) - 1.0);
            gl = std::cos((p + 1.0) * pi / 4.0) * std::sqrt(2.0);
            gr = std::sin((p + 1.0) * pi / 4.0) * std::sqrt(2.0);
        }
        // Resynth の GRAIN（2026-12-13）：1 周期を倍音の表から作る。印に一番近い刻みの表を、印の基本波の位相 Φ から 1 周期ぶん読む
        // （表は Φ で並んでいるので、隣の粒どうしも同じ形の所でつながる）。高さは出す周期、フォルマントは包絡で動かす
        if (source.harmonic && model != nullptr && model->frames() > 0)
        {
            double alpha = 0.0;
            int frame = model->frameFor(centre, alpha);
            if (alpha >= 0.5 && frame + 1 < model->frames())
                ++frame;
            const float hz = frame >= 0 && frame < model->frames() && model->count(frame) > 0 ? model->f0[(size_t) frame] : 0.0f;
            if (hz > 0.0f)
            {
                HarmonicTableBuilder::Params p;
                p.pitchScale = hostRate / (length * (double) hz);
                p.formant = juce::jlimit(0.125, 8.0, formant);
                p.harmonics = source.harmonics;
                p.nyquistHz = 0.5 * hostRate;
                p.align = true;   // 表の頭（位相 0）を印の波形に（倍音ごとに、借りる元の倍音の印での位相）
                p.alignPhase = model->phaseAt(centre);
                const int count = HarmonicTableBuilder::partials(*model, frame, p, partialAmps.data(), partialPhases.data(),
                                                                 (int) partialAmps.size());
                if (count > 0)
                {
                    // 点 i の位相 x = 2π(i − half) / half（印が 0）。倍音の数 × 点の数が逆 FFT（2048 点）より軽ければ直接足す
                    // （高い音は倍音が少なく、周期が短いので表を作る回数が多い。2 オクターブ上の 16 音で逆 FFT だと実時間を超えた）
                    const double twoPi = 2.0 * pi;
                    auto* wave = harmonicWave.data();
                    if ((long long) count * (to - from + 1) <= 24000)
                    {
                        std::fill(wave + from, wave + to + 1, 0.0f);
                        const double dx = twoPi / half;
                        for (int k = 1; k <= count; ++k)
                        {
                            // 1 点ずつ e^{j·k·dx} を掛けて回す（cos を点ごとに呼ばない）
                            const double a = partialAmps[(size_t) k - 1];
                            const double start = partialPhases[(size_t) k - 1] + k * dx * (from - half);
                            double re = a * std::cos(start), im = a * std::sin(start);
                            const double c = std::cos(k * dx), s = std::sin(k * dx);
                            for (int i = from; i <= to; ++i)
                            {
                                wave[i] += (float) re;
                                const double r2 = re * c - im * s;
                                im = re * s + im * c;
                                re = r2;
                            }
                        }
                    }
                    else
                    {
                        harmonicBuilder.build(*model, frame, p, harmonicTable.data());
                        for (int i = from; i <= to; ++i)
                            wave[i] = HarmonicTableBuilder::read(harmonicTable.data(), twoPi * (double) (i - half) / half);
                    }
                    double hp = 0.0;
                    int hn = 0;
                    for (int i = half; i < 2 * half; i += 4, ++hn)
                        hp += (double) wave[i] * wave[i];
                    const double hrms = std::sqrt(hp / juce::jmax(1, hn));
                    double w = 1.0 / streams;
                    if (human < 0.0 && hrms > 1e-9 && medianRms > 1e-9)
                        w *= juce::jlimit(0.25, 4.0, std::pow(medianRms / hrms, -human));
                    singlePower += w * w * streams * hrms * hrms;
                    const float gLeft = (float) (w * gl), gRight = (float) (w * gr);
                    float* left = fresh[0].data();
                    float* right = fresh[1].data();
                    for (int i = from; i <= to; ++i)
                    {
                        left[i] += gLeft * wave[i];
                        right[i] += gRight * wave[i];
                    }
                    continue;
                }
            }
        }
        // 粒の大きさ（印から次の印までを間引いて測る）。HUMAN が負なら中央値にならす
        double power = 0.0;
        int measured = 0;
        const float* d0 = audio.getReadPointer(0);
        for (int i = 0; i < half; i += 4, ++measured)
        {
            const float v = hermiteAt(d0, length0, centre + (double) i / half * span);
            power += (double) v * v;
        }
        const double rms = std::sqrt(power / juce::jmax(1, measured));
        double weight = 1.0 / streams;
        if (human < 0.0 && rms > 1e-9 && medianRms > 1e-9)
            weight *= juce::jlimit(0.25, 4.0, std::pow(medianRms / rms, -human));
        singlePower += weight * weight * streams * rms * rms;   // Σ (weight × 本数 × rms)² ÷ 本数＝1 本だけのときの大きさの平均
        // 素材がモノラルなら 1 点を 1 回だけ読み、左右に振り分ける
        const int readChannels = channels == 1 ? 1 : 2;
        for (int c = 0; c < readChannels; ++c)
        {
            const float* data = audio.getReadPointer(c);
            const float* residual = split ? model->residual.getReadPointer(juce::jmin(c, model->residual.getNumChannels() - 1)) : nullptr;
            const float gLeft = (float) (weight * gl), gRight = (float) (weight * gr);
            float* left = fresh[0].data();
            float* right = fresh[1].data();
            for (int i = from; i <= to; ++i)
            {
                const double d = (double) (i - half) / half * span;   // 印からの距離（素材のサンプル）
                const double x = centre + d;
                float v = hermiteAt(data, length0, x);
                if (residual != nullptr)
                    v -= hermiteAt(residual, length0, x);   // 声だけ（息は BREATH で別に足す）
                if (excess > 0.0)
                {
                    const double ad = std::abs(d);
                    const double window = ad < own ? 0.5 * (1.0 + std::cos(pi * ad / own)) : 0.0;
                    v *= (float) ((1.0 - excess) + excess * window);
                }
                if (readChannels == 1)
                {
                    left[i] += gLeft * v;
                    right[i] += gRight * v;
                }
                else if (c == 0)
                    left[i] += gLeft * v;
                else
                    right[i] += gRight * v;
            }
        }
    }
    // LAYERS：違う粒を混ぜると打ち消し合って小さくなるので、1 本ぶんの大きさに戻す（上げすぎない：√本数まで）
    const int points = half;
    const auto meanPower = [points](const Table& t) {
        double p = 0.0;
        for (const auto& c : t)
            for (int i = points; i < 2 * points; ++i)
                p += (double) c[(size_t) i] * c[(size_t) i];
        return p / (2.0 * points);
    };
    double freshNow = meanPower(fresh);
    if (streams > 1 && freshNow > 1e-18)
    {
        const double target = singlePower;
        const float lift = (float) juce::jlimit(1.0, std::sqrt((double) streams), std::sqrt(target / freshNow));
        for (auto& c : fresh)
            for (int i = from; i <= to; ++i)
                c[(size_t) i] *= lift;
        freshNow *= (double) lift * lift;
    }

    // MELT：前の表へ α ずつ寄せる。平均で下がる音量は、作った表と溶かした表の RMS の比で戻す（0.5〜2 倍）
    const double alpha = s.meltMs > 0.0f ? 1.0 - std::exp(-length / ((double) s.meltMs * 0.001 * hostRate)) : 1.0;
    if (first)
    {
        for (int c = 0; c < 2; ++c)
            held[(size_t) c] = fresh[(size_t) c];
        freshPower = heldPower = freshNow;
    }
    else
    {
        for (int c = 0; c < 2; ++c)
        {
            auto& h = held[(size_t) c];
            const auto& f = fresh[(size_t) c];
            for (int i = from; i <= to; ++i)
                h[(size_t) i] += (float) alpha * (f[(size_t) i] - h[(size_t) i]);
        }
        const double smooth = juce::jmax(alpha, 1.0 - std::exp(-length / (0.05 * hostRate)));
        freshPower += (freshNow - freshPower) * smooth;
        heldPower += (meanPower(held) - heldPower) * smooth;
    }
    pendingGain = alpha >= 1.0 ? 1.0 : juce::jlimit(0.5, 2.0, std::sqrt(freshPower / juce::jmax(1e-18, heldPower)));
    periodNext = length;
}

void PeriodGrain::next(const Source& source, const Settings& s, double pitchScale, double formant, float& left, float& right)
{
    left = right = 0.0f;
    if (! ready)
        return;
    const auto startPeriod = [&] {
        // 周期の変わり目：次の表を今の表にし、その次の表を作る。SEAM の曲げは周期の頭で決める
        for (int c = 0; c < 2; ++c)
            std::copy(held[(size_t) c].begin(), held[(size_t) c].begin() + 2 * half + 1, current[(size_t) c].begin());
        periodNow = periodNext;
        currentMark = nextMark;
        meltGain = pendingGain;
        currentShimmer = shimmer;
        buildNext(source, s, pitchScale, formant);
        // SEAM：今の表の終わり（位相 1）を、次の表の頭（位相 0）の値と傾き（出力 1 サンプルあたり）に合わせる
        const double width = juce::jlimit(0.02, 1.0, (double) s.seamWidth) * periodNow;
        for (int c = 0; c < 2; ++c)
        {
            const auto& cur = current[(size_t) c];
            const auto& nxt = held[(size_t) c];
            const double endValue = readTable(cur, 1.0), startValue = readTable(nxt, 0.0);
            const double endSlope = endValue - readTable(cur, 1.0 - 1.0 / periodNow);
            const double startSlope = readTable(nxt, 1.0 / periodNext) - startValue;
            double slopeTerm = (startSlope - endSlope) * width;
            // 傾きの補正が大きすぎると、曲げた所が波形より大きく膨らむ。表の山の半分までに抑える（4/27 は t³ − t² の大きさの最大）
            double peak = 0.0;
            for (int i = half; i <= 2 * half; i += 4)
                peak = juce::jmax(peak, (double) std::abs(cur[(size_t) i]));
            const double limit = 0.5 * peak / (4.0 / 27.0);
            slopeTerm = juce::jlimit(-limit, limit, slopeTerm);
            seamValue[(size_t) c] = startValue - endValue;
            seamSlope[(size_t) c] = slopeTerm;
        }
        seamFrom = 1.0 - width / periodNow;
    };
    if (first)
    {
        buildNext(source, s, pitchScale, formant);
        first = false;
        startPeriod();
        phaseSamples = 0.0;
    }

    const double u = phaseSamples / periodNow;
    float out[2] {};
    for (int c = 0; c < 2; ++c)
    {
        if (s.seam)
        {
            double v = readTable(current[(size_t) c], u);
            if (u > seamFrom)
            {
                const double w = (u - seamFrom) / (1.0 - seamFrom);
                v += seamValue[(size_t) c] * w * w * (3.0 - 2.0 * w) + seamSlope[(size_t) c] * (w * w * w - w * w);
            }
            out[c] = (float) v;
        }
        else
        {
            // 窓で重ねる：今の表の後半を立ち下がり、次の表の前半を立ち上がりで
            const double fall = 0.5 * (1.0 + std::cos(pi * u));
            out[c] = (float) (fall * readTable(current[(size_t) c], u) + (1.0 - fall) * readTable(held[(size_t) c], u - 1.0));
        }
    }
    const float gain = (float) meltGain * currentShimmer;
    left = out[0] * gain;
    right = out[1] * gain;

    // BREATH：残り（息・子音）を、ゾーンの中の乱数の位置から元の速さで、短い粒（4 重のハン窓）で足す。溶かさない
    const HarmonicModel* model = source.analysis->harmonic.get();
    if (s.breath > 0.0f && model != nullptr && model->residual.getNumSamples() > breathLength)
    {
        const double sourcePerHost = source.analysis->sampleRate / source.hostRate;
        const double zoneFrom = markTime(*source.analysis, (size_t) markFrom), zoneTo = markTime(*source.analysis, (size_t) markTo - 1);
        if (--untilBreath <= 0)
        {
            for (auto& g : breathGrains)
                if (g.age < 0)
                {
                    const double room = juce::jmax(0.0, zoneTo - zoneFrom - breathLength * sourcePerHost);
                    g = { zoneFrom + randomUniform() * room, 0 };
                    break;
                }
            untilBreath = breathHop;
        }
        const auto& res = model->residual;
        const int n = res.getNumSamples();
        float bl = 0.0f, br = 0.0f;
        for (auto& g : breathGrains)
        {
            if (g.age < 0)
                continue;
            const double x = g.from + g.age * sourcePerHost;
            const float w = breathWindow[(size_t) g.age];
            bl += w * hermiteAt(res.getReadPointer(0), n, x);
            br += w * hermiteAt(res.getReadPointer(juce::jmin(1, res.getNumChannels() - 1)), n, x);
            if (++g.age >= breathLength)
                g.age = -1;
        }
        // 粒どうしは無関係なので、4 重のハン窓の 2 乗の和（1.5）の平方根で割る
        const float k = 0.8164966f * s.breath;
        left += bl * k;
        right += br * k;
    }

    phaseSamples += 1.0;
    if (phaseSamples >= periodNow)
    {
        phaseSamples -= periodNow;
        startPeriod();
    }
}
} // namespace madizer
