#include "core/PreProcess.h"

#include "core/Analysis.h"
#include "core/Psola.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
bool PreSpec::empty() const
{
    if (! source.empty())
        return false;
    for (const auto& [index, steps] : slices)
        if (! steps.empty())
            return false;
    return true;
}

juce::var PreSpec::toVar() const
{
    const auto list = [](const std::vector<PreStepSpec>& steps) {
        juce::Array<juce::var> out;
        for (const auto& s : steps)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty("op", s.op);
            o->setProperty("params", s.params);
            out.add(juce::var(o));
        }
        return out;
    };
    auto* o = new juce::DynamicObject();
    o->setProperty("source", list(source));
    juce::Array<juce::var> sliceList;
    for (const auto& [index, steps] : slices)
        if (! steps.empty())
        {
            auto* item = new juce::DynamicObject();
            item->setProperty("slice", index);
            item->setProperty("steps", list(steps));
            sliceList.add(juce::var(item));
        }
    o->setProperty("slices", sliceList);
    return juce::var(o);
}

PreSpec PreSpec::fromVar(const juce::var& v)
{
    const auto steps = [](const juce::var& list) {
        std::vector<PreStepSpec> out;
        if (const auto* a = list.getArray())
            for (const auto& item : *a)
                out.push_back({ (int) item["op"], item["params"] });
        return out;
    };
    PreSpec spec;
    spec.source = steps(v["source"]);
    if (const auto* a = v["slices"].getArray())
        for (const auto& item : *a)
            spec.slices[(int) item["slice"]] = steps(item["steps"]);
    return spec;
}

bool PreSpec::operator==(const PreSpec& o) const
{
    return juce::JSON::toString(toVar(), true) == juce::JSON::toString(o.toVar(), true);
}

double preParam(const juce::var& params, const char* id, double initial)
{
    return params.hasProperty(id) ? (double) params[id] : initial;
}

namespace
{
// Normalize（03 §3.3）：範囲のピーク（全チャンネル）を TARGET dBFS に
void normalize(juce::AudioBuffer<float>& audio, const juce::var& params, int from, int to)
{
    const double target = juce::Decibels::decibelsToGain(juce::jlimit(-24.0, 0.0, preParam(params, "target", -1.0)));
    float peak = 0.0f;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        peak = std::max(peak, audio.getMagnitude(c, from, to - from));
    if (peak < 1.0e-6f)
        return;   // 無音は上げない
    const float gain = (float) (target / peak);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        audio.applyGain(c, from, to - from, gain);
}

void reverse(juce::AudioBuffer<float>& audio, int from, int to)
{
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        std::reverse(d + from, d + to);
    }
}

// DC Remove：4 Hz の 1 次の高域通過を前向き・後ろ向きにかける（位相を動かさない。端の立ち上がりは前後で打ち消し合う）
void dcRemove(juce::AudioBuffer<float>& audio, double sampleRate, int from, int to)
{
    const double r = std::exp(-2.0 * juce::MathConstants<double>::pi * 4.0 / sampleRate);
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        // 範囲の平均を先に引き、残りのゆっくりした動きを高域通過で取る（頭の過渡を小さくする）
        double mean = 0.0;
        for (int i = from; i < to; ++i)
            mean += d[i];
        mean /= std::max(1, to - from);
        const auto pass = [&](int start, int end, int step) {
            double x1 = d[start] - mean, y1 = 0.0;
            for (int i = start; i != end; i += step)
            {
                const double x = d[i] - mean;
                const double y = x - x1 + r * y1;
                x1 = x;
                y1 = y;
                d[i] = (float) (y + mean);
            }
        };
        pass(from, to, 1);
        pass(to - 1, from - 1, -1);
        for (int i = from; i < to; ++i)
            d[i] = (float) (d[i] - mean);
    }
}

// Fade：頭を IN、終わりを OUT の長さで。CURVE は −1〜1（0 で直線、正で始めがゆっくり＝指数に近い、負で始めが速い）
void fade(juce::AudioBuffer<float>& audio, double sampleRate, const juce::var& params, int from, int to)
{
    const int length = to - from;
    const int in = std::min(length, (int) std::lround(juce::jlimit(0.0, 2000.0, preParam(params, "in", 10.0)) * 0.001 * sampleRate));
    const int out = std::min(length - in, (int) std::lround(juce::jlimit(0.0, 2000.0, preParam(params, "out", 10.0)) * 0.001 * sampleRate));
    const double curve = juce::jlimit(-1.0, 1.0, preParam(params, "curve", 0.0) / 100.0);
    const double power = std::pow(4.0, curve);   // −1 で 0.25 乗、1 で 4 乗
    const auto shape = [power](double u) { return (float) std::pow(juce::jlimit(0.0, 1.0, u), power); };
    for (int c = 0; c < audio.getNumChannels(); ++c)
    {
        float* d = audio.getWritePointer(c);
        for (int i = 0; i < in; ++i)
            d[from + i] *= shape((double) i / in);
        for (int i = 0; i < out; ++i)
            d[to - 1 - i] *= shape((double) i / out);
    }
}
// Pitch Flatten（D-111、設計書 2026-12-13-pre-processing-design.md §段階 4 の 3）。
// 範囲（前後 50 ms の余りつき）をその場で Harvest で測り、半音の曲線を「ゆっくりした成分＋細かい成分」に分けて代表ピッチへ寄せ、
// PSOLA に刻みごとの比を渡して作り直す。差し替えるのは寄せた有声の所だけ（境目 5 ms で元と混ぜる）
void pitchFlatten(juce::AudioBuffer<float>& audio, double sampleRate, const juce::var& params, int from, int to,
                  const std::function<bool()>& shouldStop)
{
    const double center = juce::jlimit(0.0, 1.0, preParam(params, "center", 0.8));
    const double drift = juce::jlimit(0.0, 1.0, preParam(params, "drift", 0.8));
    if (center <= 0.0 && drift <= 0.0)
        return;   // 量 0 は元のまま（サンプル単位で同じ）
    const int n = audio.getNumSamples();
    const int margin = (int) std::lround(0.05 * sampleRate);
    const int start = std::max(0, from - margin), end = std::min(n, to + margin);
    const int length = end - start;
    juce::AudioBuffer<float> part(audio.getNumChannels(), length);
    for (int c = 0; c < audio.getNumChannels(); ++c)
        part.copyFrom(c, 0, audio, c, start, length);

    AnalysisSettings settings;
    settings.pitch = PitchMethod::harvest;
    const auto analysis = analysePitchMarks(part, sampleRate, settings, shouldStop);
    if (analysis == nullptr || analysis->pitchMarks.empty())
        return;
    const auto& f0 = analysis->f0;
    const int frames = (int) f0.size();
    const double hop = sampleRate * settings.framePeriodSec;

    // 代表ピッチ：範囲の中の有声の刻みの中央値（半音。representativePitch と同じ決まり）
    std::vector<double> semis((size_t) frames, 0.0);
    std::vector<double> inside;
    for (int f = 0; f < frames; ++f)
        if (f0[(size_t) f] > 0.0f)
        {
            semis[(size_t) f] = 12.0 * std::log2(f0[(size_t) f] / 440.0);
            const double pos = f * hop + start;
            if (pos >= from && pos < to)
                inside.push_back(semis[(size_t) f]);
        }
    if (inside.empty())
        return;
    std::nth_element(inside.begin(), inside.begin() + (long) inside.size() / 2, inside.end());
    const double target = inside[inside.size() / 2];

    // 一瞬だけの測り間違い（オクターブの誤り）を除く：有声の刻みに、前後 2 刻みの有声の中央値をかける。
    // （前は代表から 7 半音より離れた刻みを寄せずに元の音へ戻していたが、下がっていく語尾や途切れで元と処理した音が入れ替わり、
    //   高さが行き来して聞こえた。2026-12-13 の指摘「定期的に切り替わったりして変」）
    std::vector<char> moved((size_t) frames, 0);
    for (int f = 0; f < frames; ++f)
        moved[(size_t) f] = f0[(size_t) f] > 0.0f ? 1 : 0;
    {
        std::vector<double> cleaned = semis, window;
        for (int f = 0; f < frames; ++f)
        {
            if (! moved[(size_t) f])
                continue;
            window.clear();
            for (int k = std::max(0, f - 2); k <= std::min(frames - 1, f + 2); ++k)
                if (moved[(size_t) k])
                    window.push_back(semis[(size_t) k]);
            std::nth_element(window.begin(), window.begin() + (long) window.size() / 2, window.end());
            cleaned[(size_t) f] = window[window.size() / 2];
        }
        semis = std::move(cleaned);
    }

    // 平滑化のための曲線：無声の刻みは前後の有声の刻みから直線でつなぐ（端はそのまま延ばす）
    std::vector<double> filled((size_t) frames, target);
    {
        int previous = -1;
        for (int f = 0; f <= frames; ++f)
        {
            if (f < frames && ! moved[(size_t) f])
                continue;
            const double right = f < frames ? semis[(size_t) f] : (previous >= 0 ? semis[(size_t) previous] : target);
            const double left = previous >= 0 ? semis[(size_t) previous] : right;
            for (int g = previous + 1; g < f; ++g)
                filled[(size_t) g] = previous < 0 ? right
                                   : f >= frames ? left
                                                 : left + (right - left) * (double) (g - previous) / (double) (f - previous);
            if (f < frames)
                filled[(size_t) f] = semis[(size_t) f];
            previous = f;
        }
    }

    // ゆっくりした成分：ガウス σ 66 ms（およそ 2 Hz で −3 dB、5 Hz のビブラートは 0.11 倍）。端は重みを割り直す
    const double sigma = 0.066 / settings.framePeriodSec;
    const int radius = (int) std::ceil(3.0 * sigma);
    std::vector<double> kernel((size_t) (2 * radius + 1));
    for (int k = -radius; k <= radius; ++k)
        kernel[(size_t) (k + radius)] = std::exp(-0.5 * (k / sigma) * (k / sigma));
    // 刻みごとの動かす量（半音）。無声の刻みもつないだ曲線で求め、比が途切れずに続くようにする（PSOLA は無声の所では高さを変えない）
    std::vector<double> shift((size_t) frames, 0.0);
    for (int f = 0; f < frames; ++f)
    {
        double sum = 0.0, weight = 0.0;
        for (int k = std::max(-radius, -f); k <= std::min(radius, frames - 1 - f); ++k)
        {
            const double w = kernel[(size_t) (k + radius)];
            sum += w * filled[(size_t) (f + k)];
            weight += w;
        }
        const double slow = sum / weight;
        const double fine = filled[(size_t) f] - slow;
        const double slowMoved = slow + (target - slow) * drift;
        const double goal = (slowMoved + fine) + (target - (slowMoved + fine)) * center;
        shift[(size_t) f] = goal - filled[(size_t) f];
    }

    // PSOLA で書き出す（advance 1、フォルマントは保つ）
    juce::AudioBuffer<float> out(2, length);
    {
        Psola psola;
        psola.prepare();
        psola.reset();
        const Psola::Source source { &part, analysis.get(), 1.0 };
        float* left = out.getWritePointer(0);
        float* right = out.getWritePointer(1);
        for (int i = 0; i < length; ++i)
        {
            if ((i & 4095) == 0 && shouldStop && shouldStop())
                return;
            const double fp = i / hop;
            const int f = juce::jlimit(0, frames - 1, (int) std::floor(fp));
            const int g = std::min(frames - 1, f + 1);
            const double t = juce::jlimit(0.0, 1.0, fp - f);
            const double st = shift[(size_t) f] + (shift[(size_t) g] - shift[(size_t) f]) * t;
            // PSOLA は「周期の位置の間隔 ÷ 比」の間隔で粒を置く。比を F0 から求めると、高さが速く動く所で間隔と F0 が食い違い、
            // 寄せたあとも ±0.8 半音ほど残った。そこで、目標の周期（fs ÷ 目標の F0）になるよう、その所の間隔から比を求める
            double scale = std::pow(2.0, st / 12.0);
            const double goalSemis = filled[(size_t) f] + (filled[(size_t) g] - filled[(size_t) f]) * t + st;
            const double goalPeriod = sampleRate / (440.0 * std::pow(2.0, goalSemis / 12.0));
            const auto& marks = analysis->pitchMarkTimes;
            const auto it = std::upper_bound(marks.begin(), marks.end(), (double) i);
            if (it != marks.begin() && it != marks.end())
            {
                const double interval = *it - *(it - 1);
                const double hz = analysis->f0At(i);
                if (hz > 0.0f && std::abs(interval - sampleRate / hz) < 0.3 * sampleRate / hz)
                    scale = interval / goalPeriod;
            }
            psola.next(source, (double) i, 1.0, scale, 1.0, left[i], right[i]);
        }
    }

    // 範囲の中は全部 PSOLA の音にする（無声の所は高さを変えない粒なので、ほぼ元の音）。範囲の端だけ 5 ms で元と混ぜる
    const int edge = std::max(1, (int) std::lround(0.005 * sampleRate));
    for (int i = from; i < to; ++i)
    {
        const int j = i - start;
        const float w = (float) juce::jlimit(0.0, 1.0, std::min((double) (i - from + 1) / edge, (double) (to - i) / edge));
        for (int c = 0; c < audio.getNumChannels(); ++c)
        {
            const float processed = out.getSample(std::min(c, 1), j);
            float* d = audio.getWritePointer(c);
            d[i] = d[i] + (processed - d[i]) * w;
        }
    }
}
} // namespace

void applyPreStep(juce::AudioBuffer<float>& audio, double sampleRate, const PreStepSpec& step, int from, int to,
                  const std::function<bool()>& shouldStop)
{
    from = juce::jlimit(0, audio.getNumSamples(), from);
    to = juce::jlimit(from, audio.getNumSamples(), to);
    if (to - from < 2)
        return;
    switch ((PreOpId) step.op)
    {
        case PreOpId::normalize: normalize(audio, step.params, from, to); break;
        case PreOpId::reverse:   reverse(audio, from, to); break;
        case PreOpId::dcRemove:  dcRemove(audio, sampleRate, from, to); break;
        case PreOpId::fade:      fade(audio, sampleRate, step.params, from, to); break;
        case PreOpId::pitchFlatten: pitchFlatten(audio, sampleRate, step.params, from, to, shouldStop); break;
        // 段階 4 の 4・5 で作る（今は素通し）
        case PreOpId::harmonicEq:
        case PreOpId::harmonicMorph:
        case PreOpId::breath:    break;
    }
}

bool renderPre(juce::AudioBuffer<float>& audio, double sampleRate, const PreSpec& spec, const std::vector<RegionSpec>& regions,
               const std::function<bool()>& shouldStop)
{
    const auto stop = [&] { return shouldStop && shouldStop(); };
    const int n = audio.getNumSamples();
    for (const auto& step : spec.source)
    {
        if (stop())
            return false;
        applyPreStep(audio, sampleRate, step, 0, n, shouldStop);
    }
    for (const auto& [index, steps] : spec.slices)
    {
        if (index < 0 || index >= (int) regions.size())
            continue;
        const auto& r = regions[(size_t) index];
        const int from = (int) juce::jlimit<juce::int64>(0, n, r.start);
        const int to = (int) (r.end > r.start ? juce::jlimit<juce::int64>(0, n, r.end) : n);
        for (const auto& step : steps)
        {
            if (stop())
                return false;
            applyPreStep(audio, sampleRate, step, from, to, shouldStop);
        }
    }
    return ! stop();   // 最後の処理（Pitch Flatten）の途中で止めたときも捨てる
}
} // namespace madizer
