#include "LabHarmor.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>

namespace lab::harmor
{
namespace
{
constexpr double twoPi = 6.283185307179586;

double wrapHalf(double x)   // [-0.5, 0.5) へ
{
    return x - std::floor(x + 0.5);
}

double besselI0(double x)
{
    double sum = 1.0, term = 1.0;
    const double q = 0.25 * x * x;
    for (int k = 1; k < 200; ++k)
    {
        term *= q / ((double) k * (double) k);
        sum += term;
        if (term < sum * 1e-16)
            break;
    }
    return sum;
}

// 和が 1 の Kaiser 窓
std::vector<double> kaiser(int n, double beta)
{
    std::vector<double> w((size_t) n);
    const double d = besselI0(beta);
    double sum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double x = 2.0 * i / (n - 1) - 1.0;
        w[(size_t) i] = besselI0(beta * std::sqrt(juce::jmax(0.0, 1.0 - x * x))) / d;
        sum += w[(size_t) i];
    }
    for (auto& v : w)
        v /= sum;
    return w;
}

// 順方向の FFT の向き（e^{-j} なら +1。HarmonicModel.cpp と同じ測り方）
double forwardSign(juce::dsp::FFT& fft)
{
    const int n = fft.getSize();
    std::vector<float> d((size_t) n * 2, 0.0f);
    for (int i = 0; i < n; ++i)
        d[(size_t) i] = (float) std::cos(twoPi * i / n + 0.5);
    fft.performRealOnlyForwardTransform(d.data());
    return std::atan2(d[3], d[2]) > 0.0 ? 1.0 : -1.0;
}
} // namespace

Image analyse(const juce::AudioBuffer<float>& audio, double sampleRate, double from, double to, const AnalysisSettings& s,
              const std::atomic<bool>& cancel)
{
    Image im;
    const int n = 1 << s.fftOrder;
    const int keep = juce::jmax(1, s.keepEvery);
    im.sampleRate = sampleRate;
    im.hop = juce::jmax(1.0, std::round(s.hopSeconds * sampleRate));
    im.start = from;
    im.rows = n / 2 / keep - 1;
    im.rowHz = sampleRate * keep / n;
    im.columns = juce::jmax(2, (int) std::floor((to - from) / im.hop) + 2);
    const size_t cells = (size_t) im.rows * (size_t) im.columns;
    im.amp.assign(cells, 0.0f);
    im.phase.assign(cells, 0.0f);
    im.deviation.assign(cells, 0.0f);
    im.mark.assign(cells, -1);
    im.onsetCount.assign((size_t) im.columns, 0);

    // 左右を混ぜた音（D-084）
    const int total = audio.getNumSamples();
    const int channels = audio.getNumChannels();
    const auto sampleAt = [&](int i) {
        if (i < 0 || i >= total || channels == 0)
            return 0.0f;
        float v = 0.0f;
        for (int c = 0; c < channels; ++c)
            v += audio.getSample(c, i);
        return v / (float) channels;
    };

    juce::dsp::FFT fft(s.fftOrder);
    const double sign = forwardSign(fft);
    const auto mainWindow = kaiser(n, s.kaiserBeta), lowWindow = kaiser(n, s.lowKaiserBeta);
    // 振幅にそろえる係数：正弦波は窓の主な山に入る行に分かれて入り、位相がそろって足されるので、行の振幅の和が元の振幅になるようにする
    // （行の間隔での窓の周波数特性の和 = 行の数で割った窓の真ん中の値。窓の外側の重なりは小さいので無視する）
    const double rowsPerFft = (double) n / keep;
    const double mainScale = 2.0 / (rowsPerFft * mainWindow[(size_t) (n / 2)]);
    const double lowScale = 2.0 / (rowsPerFft * lowWindow[(size_t) (n / 2)]);
    const int lowRows = juce::jlimit(0, im.rows, (int) std::floor(s.lowFraction * (n / 2) / keep));

    std::vector<float> buf((size_t) n * 2);
    std::vector<float> frame((size_t) n);
    const auto transform = [&](const std::vector<double>& w) {
        std::fill(buf.begin(), buf.end(), 0.0f);
        for (int k = 0; k < n; ++k)   // 窓の真ん中を 0 番に置く（位相が刻みの真ん中の値になる）
            buf[(size_t) ((k - n / 2 + n) % n)] = (float) (frame[(size_t) k] * w[(size_t) k]);
        fft.performRealOnlyForwardTransform(buf.data());
    };

    for (int c = 0; c < im.columns; ++c)
    {
        if ((c & 63) == 0 && cancel)
            return {};
        const int centre = (int) std::round(from + c * im.hop);
        for (int k = 0; k < n; ++k)
            frame[(size_t) k] = sampleAt(centre - n / 2 + k);
        for (int pass = 0; pass < 2; ++pass)
        {
            if (pass == 1 && lowRows == 0)
                break;
            transform(pass == 0 ? mainWindow : lowWindow);
            const double scale = pass == 0 ? mainScale : lowScale;
            const int rowEnd = pass == 0 ? im.rows : lowRows;
            for (int r = 0; r < rowEnd; ++r)
            {
                const int b = keep * (r + 1);
                const double re = buf[(size_t) (2 * b)], imag = sign * buf[(size_t) (2 * b + 1)];
                const size_t at = (size_t) c * (size_t) im.rows + (size_t) r;
                im.amp[at] = (float) (std::sqrt(re * re + imag * imag) * scale);
                double ph = std::atan2(imag, re) / twoPi;
                im.phase[at] = (float) (ph - std::floor(ph));
            }
        }
    }

    // 瞬時周波数：隣の刻みとの位相の差から行の決まった進みを引き、±半周に包む（行の間隔を 1 とした単位）。
    // 小さすぎる行は、前の刻みの位相に決まった進みを足して続ける
    for (int c = 0; c < im.columns; ++c)
        for (int r = 0; r < im.rows; ++r)
        {
            const size_t at = (size_t) c * (size_t) im.rows + (size_t) r;
            const double expected = (r + 1) * (double) keep * im.hop / n;   // 1 刻みの決まった進み（周）
            if (c == 0)
                continue;
            const size_t before = at - (size_t) im.rows;
            if (im.amp[at] < 1e-7f)
            {
                const double ph = im.phase[before] + expected;
                im.phase[at] = (float) (ph - std::floor(ph));
                continue;
            }
            im.deviation[at] = (float) (wrapHalf(im.phase[at] - im.phase[before] - expected) * n / (keep * im.hop));
        }
    for (int r = 0; r < im.rows && im.columns > 1; ++r)
        im.deviation[(size_t) r] = im.deviation[(size_t) im.rows + (size_t) r];

    // 印
    std::vector<float> smooth((size_t) im.rows), previousSmooth((size_t) im.rows, 0.0f);
    std::vector<int> silentRun((size_t) im.rows, 0);
    int cooldown = 0;
    for (int c = 0; c < im.columns; ++c)
    {
        float* a = im.amp.data() + (size_t) c * (size_t) im.rows;
        int* mk = im.mark.data() + (size_t) c * (size_t) im.rows;
        // 山：左右 peakReach 行の中で一番大きい
        std::vector<int> peaks;
        for (int r = 0; r < im.rows; ++r)
        {
            if (a[r] <= 1e-7f)
                continue;
            bool top = true;
            for (int d = -s.peakReach; d <= s.peakReach && top; ++d)
            {
                const int q = r + d;
                if (d != 0 && q >= 0 && q < im.rows && a[q] > a[r])
                    top = false;
            }
            if (top)
                peaks.push_back(r);
        }
        // 山の仲間：隣の山との間の一番小さい行までを、近い方の山に
        for (size_t k = 0; k < peaks.size(); ++k)
        {
            const int p = peaks[k];
            const int left = k == 0 ? 0 : peaks[k - 1] + 1;
            const int right = k + 1 == peaks.size() ? im.rows - 1 : peaks[k + 1] - 1;
            int lo = left;
            if (k > 0)   // 左の山との谷（谷の行は右の山へ）
            {
                lo = p;
                for (int q = p - 1; q >= left; --q)
                    if (a[q] <= a[lo])
                        lo = q;
            }
            int hi = right;
            if (k + 1 < peaks.size())   // 右の山との谷の手前まで
            {
                int valley = p;
                for (int q = p + 1; q <= right; ++q)
                    if (a[q] < a[valley])
                        valley = q;
                hi = valley - 1;
            }
            for (int q = lo; q <= hi; ++q)
                mk[q] = q == p ? Image::peak : p;
        }
        // 立ち上がり：周波数の向きにならした大きさが、前の刻みより onsetRatio 倍以上（最初の刻みは鳴っている行すべて）
        for (int r = 0; r < im.rows; ++r)
        {
            float sum = 0.0f;
            int count = 0;
            for (int q = juce::jmax(0, r - 1); q <= juce::jmin(im.rows - 1, r + 1); ++q)
                sum += a[q], ++count;
            smooth[(size_t) r] = sum / (float) count;
        }
        int onsets = 0;
        for (int r = 0; r < im.rows; ++r)
        {
            const bool rose = c == 0 ? a[r] > 1e-7f
                                     : smooth[(size_t) r] >= s.onsetFloor && smooth[(size_t) r] > s.onsetRatio * previousSmooth[(size_t) r];
            if (rose)
            {
                mk[r] = Image::onset;
                ++onsets;
            }
            // 鳴り直し：2 刻み以上ほぼ無音だった行が鳴り始めたら、最後の無音の刻みに付ける（鳴る前に位相をそろえておく）
            if (a[r] < s.silence)
                ++silentRun[(size_t) r];
            else
            {
                if (silentRun[(size_t) r] >= 2 && c > 0)
                {
                    int& m = im.mark[(size_t) (c - 1) * (size_t) im.rows + (size_t) r];
                    if (m != Image::onset && m != Image::reonset)
                    {
                        m = Image::reonset;
                        ++im.onsetCount[(size_t) (c - 1)];
                    }
                }
                silentRun[(size_t) r] = 0;
            }
        }
        im.onsetCount[(size_t) c] += onsets;
        // 半分以上の行が立ち上がった刻みは、大きさを前の刻みと混ぜてクリックを和らげる（そのあとしばらくはしない）
        if (c > 0 && onsets * 2 >= im.rows && cooldown <= 0)
        {
            const float* b = a - im.rows;
            for (int r = 0; r < im.rows; ++r)
                a[r] = 0.5f * (a[r] + b[r]);
            cooldown = 8;
        }
        --cooldown;
        std::copy(smooth.begin(), smooth.end(), previousSmooth.begin());
    }
    return im;
}

void Player::columnValues(const Image& im, double column, const PlaySettings& s)
{
    const int c0 = juce::jlimit(0, im.columns - 1, (int) std::floor(column));
    const int c1 = juce::jmin(c0 + 1, im.columns - 1);
    const double a = juce::jlimit(0.0, 1.0, column - c0);
    const double rowStep = im.rowHz / im.sampleRate * im.hop;   // 行の間隔ぶんの 1 刻みの進み（周）
    for (int r = 0; r < im.rows; ++r)
    {
        const double amp0 = im.at(im.amp, c0, r), amp1 = im.at(im.amp, c1, r);
        const double dev = im.at(im.deviation, c1, r);   // c0→c1 の間の瞬時周波数
        targetAmp[(size_t) r] = (float) (amp0 + a * (amp1 - amp0));
        // 刻みの間の位相：c0 の位相から、c0→c1 の瞬時周波数で進める（a = 1 でちょうど c1 の位相になる）
        const double ph = im.at(im.phase, c0, r) + a * (r + 1 + dev) * rowStep;
        targetPhase[(size_t) r] = (float) (ph - std::floor(ph));
        baseIncrement[(size_t) r] = s.pitchScale * (r + 1 + dev) * im.rowHz / outRate;
    }
    // フォルマント：行の大きさをならした包絡で、高さを変えた行の大きさを補う
    if (std::abs(s.pitchScale - s.formant) > 1e-9)
    {
        for (int r = 0; r < im.rows; ++r)
        {
            double sum = 0.0;
            int count = 0;
            for (int q = juce::jmax(0, r - 3); q <= juce::jmin(im.rows - 1, r + 3); ++q)
                sum += targetAmp[(size_t) q], ++count;
            envelope[(size_t) r] = (float) (sum / count + 1e-9);
        }
        const double ratio = s.pitchScale / s.formant;
        for (int r = 0; r < im.rows; ++r)
        {
            const double x = (r + 1) * ratio - 1.0;   // 鳴らす周波数に元の包絡で対応する行（フォルマントの倍率で戻す）
            double e;
            if (x <= 0.0)
                e = envelope[0];
            else if (x >= im.rows - 1)
                e = 0.0;   // 包絡の外（いちばん上の行より上）は鳴らさない
            else
            {
                const int i = (int) x;
                e = envelope[(size_t) i] + (x - i) * (envelope[(size_t) i + 1] - envelope[(size_t) i]);
            }
            targetAmp[(size_t) r] *= (float) juce::jmin(8.0, e / envelope[(size_t) r]);
        }
    }
    for (int r = 0; r < im.rows; ++r)
        if (baseIncrement[(size_t) r] >= 0.48 || baseIncrement[(size_t) r] <= 0.0)
            targetAmp[(size_t) r] = 0.0f;
}

void Player::start(const Image& im, double position, double rate, const PlaySettings& s)
{
    outRate = rate;
    const size_t k = (size_t) im.rows;
    phase.assign(k, 0.0);
    increment.assign(k, 0.0);
    baseIncrement.assign(k, 0.0);
    amp.assign(k, 0.0f);
    ampStep.assign(k, 0.0f);
    rotRe.assign(k, 1.0);
    rotIm.assign(k, 0.0);
    zRe.assign(k, 1.0);
    zIm.assign(k, 0.0);
    targetAmp.assign(k, 0.0f);
    targetPhase.assign(k, 0.0f);
    envelope.assign(k, 0.0f);
    onsetApplied.assign(k, -1);
    counter = 0;
    offset = 0.0;
    // 鳴らし始め：発振器の位相を画像の位相にそのまま合わせ、大きさも画像の値から始める
    columnValues(im, (position - im.start) / im.hop, s);
    for (size_t r = 0; r < k; ++r)
    {
        phase[r] = targetPhase[r];
        amp[r] = targetAmp[r];
    }
    started = true;
}

void Player::update(const Image& im, double position, double advance, const PlaySettings& s)
{
    const int u = juce::jmax(1, s.updateSamples);
    const double natural = im.sampleRate / outRate;
    const double speed = std::abs(advance) / natural;
    const double next = position + offset + advance * u;   // 次の直しの時の読む位置
    const double column = (next - im.start) / im.hop;
    columnValues(im, column, s);
    if (s.blendWeight > 0.0f)
    {
        mixAmp = targetAmp;
        mixPhase = targetPhase;
        mixIncrement = baseIncrement;
        columnValues(im, (s.blendPosition + advance * u - im.start) / im.hop, s);
        const float w = juce::jlimit(0.0f, 1.0f, s.blendWeight);
        for (size_t r = 0; r < targetAmp.size(); ++r)
        {
            targetAmp[r] = (1.0f - w) * mixAmp[r] + w * targetAmp[r];
            baseIncrement[r] = (1.0 - w) * mixIncrement[r] + w * baseIncrement[r];
            targetPhase[r] = mixPhase[r];
        }
    }
    const int col = juce::jlimit(0, im.columns - 1, (int) std::floor(column));
    const int* mk = im.mark.data() + (size_t) col * (size_t) im.rows;

    // 重み：sharp の 2 乗 × 速さ（2/3 以上で最大、止めると 0）× ループ（範囲の中で 1 → 0）
    double loopWeight = 1.0;
    if (s.loop && s.loopEnd > s.loopStart && next >= s.loopStart)
        loopWeight = juce::jlimit(0.0, 1.0, 1.0 - (next - s.loopStart) / (s.loopEnd - s.loopStart));
    const double w = s.sharp * s.sharp * juce::jmin(1.0, 1.5 * speed) * loopWeight;
    const double onsetWeight = juce::jmin(1.0, 2.0 * w);
    const bool lockToPeaks = s.sharp > 0.0;

    const size_t k = (size_t) im.rows;
    // 直す前の予測（山の仲間は、山の予測の位相を使う）
    for (size_t r = 0; r < k; ++r)
        increment[r] = baseIncrement[r];
    if (w > 0.0)
    {
        for (size_t r = 0; r < k; ++r)
        {
            const int m = mk[r];
            const double predicted = phase[r] + increment[r] * u;
            double target = 0.0, weight = 0.0;
            if (m == Image::onset || m == Image::reonset)
            {
                // 高さを変えているときは、画像の位相は元の高さで進むので、刻みの間ずっと追うとその間だけ元の高さで鳴る。
                // そのときは刻みごとに 1 回だけ合わせる（私の判断。Harmor の高さを変えたときの扱いは読んでいない）
                if (std::abs(s.pitchScale - 1.0) > 1e-9 && onsetApplied[r] == col)
                    continue;
                onsetApplied[r] = col;
                target = targetPhase[r];
                weight = onsetWeight;
            }
            else if (lockToPeaks && m >= 0 && (size_t) m < k)
            {
                const double peakPredicted = phase[(size_t) m] + baseIncrement[(size_t) m] * u;
                target = peakPredicted + ((double) targetPhase[r] - targetPhase[(size_t) m]);
                weight = w * juce::jmin(1.0, (double) targetAmp[r] / s.lockReference);
            }
            else
                continue;
            increment[r] += weight * wrapHalf(target - predicted) / u;
        }
    }

    // 立ち上がりの時間の保ち：立ち上がりの行が 4 分の 1 以上の刻みでは、読む位置を元の速さで進める（±4 刻みまで）。
    // それ以外は少しずつ戻す
    if (s.transientLock && w >= 0.5 && im.onsetCount[(size_t) col] * 4 >= im.rows)
        offset = juce::jlimit(-4.0 * im.hop, 4.0 * im.hop, offset + (natural - advance) * u);
    else if (offset != 0.0)
    {
        const double step = 0.25 * natural * u;
        offset = std::abs(offset) <= step ? 0.0 : offset - std::copysign(step, offset);
    }

    for (size_t r = 0; r < k; ++r)
    {
        ampStep[r] = (targetAmp[r] - amp[r]) / (float) u;
        zRe[r] = std::cos(twoPi * phase[r]);
        zIm[r] = std::sin(twoPi * phase[r]);
        rotRe[r] = std::cos(twoPi * increment[r]);
        rotIm[r] = std::sin(twoPi * increment[r]);
        const double ph = phase[r] + increment[r] * u;   // この区間の終わりの位相（次の直しの基準）
        phase[r] = ph - std::floor(ph);
    }
}

float Player::next(const Image& im, double position, double advance, const PlaySettings& s)
{
    if (! started || im.rows == 0)
        return 0.0f;
    if (counter == 0)
        update(im, position, advance, s);
    counter = (counter + 1) % juce::jmax(1, s.updateSamples);
    double sum = 0.0;
    const size_t k = (size_t) im.rows;
    for (size_t r = 0; r < k; ++r)
    {
        sum += amp[r] * zRe[r];   // 解析の位相は cos の位相（窓の真ん中で cos(2π·位相)）
        const double re = zRe[r] * rotRe[r] - zIm[r] * rotIm[r];
        zIm[r] = zRe[r] * rotIm[r] + zIm[r] * rotRe[r];
        zRe[r] = re;
        amp[r] += ampStep[r];
    }
    return (float) sum;
}

juce::AudioBuffer<float> render(const Image& image, int length, const std::function<void(int, double&, double&, float&)>& at, double outRate,
                                PlaySettings s, const std::atomic<bool>& cancel)
{
    juce::AudioBuffer<float> out(2, juce::jmax(1, length));
    out.clear();
    if (image.rows == 0 || length <= 0)
        return out;
    Player player;
    double pos = 0.0, nextPos = 0.0, nextBlend = 0.0;
    float nextWeight = 0.0f;
    at(0, pos, s.blendPosition, s.blendWeight);
    player.start(image, pos, outRate, s);
    double advance = image.sampleRate / outRate;
    for (int i = 0; i < length; ++i)
    {
        if ((i & 4095) == 0 && cancel)
            return {};
        at(i + 1, nextPos, nextBlend, nextWeight);
        const double step = nextPos - pos;
        if (step >= 0.0 && step < 64.0)   // ループの折り返しでは前の進みを使う
            advance = step;
        const float v = player.next(image, pos, advance, s);
        pos = nextPos;
        s.blendPosition = nextBlend;
        s.blendWeight = nextWeight;
        out.setSample(0, i, v);
        out.setSample(1, i, v);
    }
    return out;
}
} // namespace lab::harmor
