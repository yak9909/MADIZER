#include <catch2/catch_test_macros.hpp>

#include "core/Analysis.h"
#include "core/Engine.h"
#include "core/MaterialPool.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <iostream>

// 聞き比べ用に、素材をエンジンで鳴らして WAV に書く道具。ふだんは実行しない（[.] のタグ）。
// 使い方：MADIZER_RENDER_IN=<wav> MADIZER_RENDER_OUT=<フォルダ> [MADIZER_RENDER_START=<秒> MADIZER_RENDER_LEN=<秒>] madizer_tests "[render]"
// 書くもの：再生方式ごと × 高さ（-7・+7 半音）× SPEED（100%・50%）。ファイル名は M_<方式>_<高さ>_<SPEED>.wav
namespace
{
juce::String env(const char* name)
{
    return juce::SystemStats::getEnvironmentVariable(name, {});
}
} // namespace

TEST_CASE("render playback methods to wav", "[.][render]")
{
    const juce::File inFile(env("MADIZER_RENDER_IN")), outDir(env("MADIZER_RENDER_OUT"));
    if (! inFile.existsAsFile() || outDir.getFullPathName().isEmpty())
    {
        std::cout << "MADIZER_RENDER_IN / MADIZER_RENDER_OUT を決めてください\n";
        return;
    }
    outDir.createDirectory();
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(inFile));
    REQUIRE(reader != nullptr);
    const double fs = reader->sampleRate;
    const double startSec = env("MADIZER_RENDER_START").getDoubleValue();
    const double lenSec = env("MADIZER_RENDER_LEN").isNotEmpty() ? env("MADIZER_RENDER_LEN").getDoubleValue() : 6.0;
    const int from = (int) (startSec * fs);
    const int length = (int) juce::jmin((juce::int64) (lenSec * fs), reader->lengthInSamples - from);
    juce::AudioBuffer<float> audio((int) juce::jmin(2u, reader->numChannels), length);
    reader->read(&audio, 0, length, from, true, true);

    madizer::MaterialPool pool;
    const auto id = pool.add(inFile.getFileNameWithoutExtension(), {}, fs, audio);
    madizer::AnalysisSettings settings;
    auto analysis = madizer::analyse(pool.get(id)->audio, fs, settings);
    analysis = madizer::refinePitch(*analysis, madizer::PitchMethod::harvest, settings, {}, &pool.get(id)->audio);
    REQUIRE(analysis != nullptr);
    // 有声の刻みだけで、倍音で表せなかった残りの大きさ（モノラルの音に対して。左右の差を含まないよう、残りの左右の平均で）
    {
        const auto& m = *analysis->harmonic;
        double sig = 0.0, res = 0.0;
        int voicedFrames = 0;
        for (int f = 0; f < m.frames(); ++f)
        {
            if (m.f0[(size_t) f] <= 0.0f)
                continue;
            ++voicedFrames;
            const int from = (int) (f * m.hop), to = juce::jmin(m.numSamples, (int) ((f + 1) * m.hop));
            for (int i = from; i < to; ++i)
            {
                float r = 0.0f;
                for (int c = 0; c < m.residual.getNumChannels(); ++c)
                    r += m.residual.getSample(c, i);
                r /= (float) m.residual.getNumChannels();
                sig += (double) analysis->mono[(size_t) i] * analysis->mono[(size_t) i];
                res += (double) r * r;
            }
        }
        // 刻みごとの残りの比（dB）の分布
        std::vector<double> perFrame;
        for (int f = 0; f < m.frames(); ++f)
        {
            if (m.f0[(size_t) f] <= 0.0f)
                continue;
            double fs2 = 0.0, fr2 = 0.0;
            const int from = (int) (f * m.hop), to = juce::jmin(m.numSamples, (int) ((f + 1) * m.hop));
            for (int i = from; i < to; ++i)
            {
                float r = 0.0f;
                for (int c = 0; c < m.residual.getNumChannels(); ++c)
                    r += m.residual.getSample(c, i);
                r /= (float) m.residual.getNumChannels();
                fs2 += (double) analysis->mono[(size_t) i] * analysis->mono[(size_t) i];
                fr2 += (double) r * r;
            }
            perFrame.push_back(10.0 * std::log10(fr2 / juce::jmax(1e-12, fs2)));
        }
        std::sort(perFrame.begin(), perFrame.end());
        if (! perFrame.empty())
            std::cout << "per voiced frame residual dB: 10% " << perFrame[perFrame.size() / 10] << ", median " << perFrame[perFrame.size() / 2]
                      << ", 90% " << perFrame[perFrame.size() * 9 / 10] << "\n";
        std::cout << "voiced frames " << voicedFrames << " / " << m.frames() << ", residual in voiced frames "
                  << 10.0 * std::log10(res / juce::jmax(1e-12, sig)) << " dB\n";
        // 隣の刻みの表を時間の上で半々に混ぜたとき、θ の違いで倍音がどれだけ打ち消し合うか（倍音の番号の帯ごと。0 dB なら落ちない）
        const int bands[] = { 1, 4, 10, 30, 100, 513 };
        double mixed[5] {}, ideal[5] {};
        for (int f = 0; f + 1 < m.frames(); ++f)
        {
            const int n = juce::jmin(m.count(f), m.count(f + 1));
            for (int k = 0; k < n; ++k)
            {
                const double a1 = m.amp[(size_t) (m.first[(size_t) f] + k)], a2 = m.amp[(size_t) (m.first[(size_t) f + 1] + k)];
                const double d = (double) m.rel[(size_t) (m.first[(size_t) f + 1] + k)] - m.rel[(size_t) (m.first[(size_t) f] + k)];
                const double re = 0.5 * a1 + 0.5 * a2 * std::cos(d), im = 0.5 * a2 * std::sin(d);
                for (int b = 0; b < 5; ++b)
                    if (k + 1 >= bands[b] && k + 1 < bands[b + 1])
                    {
                        mixed[b] += re * re + im * im;
                        ideal[b] += 0.25 * (a1 + a2) * (a1 + a2);
                    }
            }
        }
        // 基本波の位相の揺れ：隣の刻みの間の Φ の進みと、F0 から予測した進みの差（ラジアン）。大きいと、高さを変えたとき周期ごとに揺れる
        {
            // 隣の刻みの間の Φ の進み（＝その 5 ms の周波数）が、次の 5 ms でどれだけ変わるか（2 階差分。ラジアン）。
            // F0 のゆっくりした動きは小さく、刻みごとの揺れ（ガラガラ）は大きく出る
            std::vector<double> d;
            for (int f = 1; f + 1 < m.frames(); ++f)
                if (m.f0[(size_t) f + 1] > 0.0f && m.f0[(size_t) f] > 0.0f && m.f0[(size_t) f - 1] > 0.0f)
                    d.push_back(std::abs(m.phase[(size_t) f + 1] - 2.0 * m.phase[(size_t) f] + m.phase[(size_t) f - 1]));
            std::sort(d.begin(), d.end());
            if (! d.empty())
                std::cout << "fundamental phase second difference (rad): median " << d[d.size() / 2] << ", 90% " << d[d.size() * 9 / 10]
                          << ", max " << d.back() << "\n";
        }
        std::cout << "mid-frame loss by crossfading tables (harmonic bands 1-3, 4-9, 10-29, 30-99, 100+):";
        for (int b = 0; b < 5; ++b)
            std::cout << " " << 10.0 * std::log10(mixed[b] / juce::jmax(1e-30, ideal[b])) << " dB";
        std::cout << "\n";
    }

    struct Method { const char* name; madizer::PlaybackMethod method; bool stretch; float keep; float noise = 1.0f; int harmonics = 512; };
    const Method methods[] = { { "resample", madizer::PlaybackMethod::resample, false, 1.0f },
                               { "stretch", madizer::PlaybackMethod::resample, true, 1.0f },
                               { "stretch_keep0", madizer::PlaybackMethod::resample, true, 0.0f },
                               { "psola", madizer::PlaybackMethod::psola, false, 1.0f },
                               { "resynth", madizer::PlaybackMethod::resynth, false, 1.0f },
                               { "resynth_noise0", madizer::PlaybackMethod::resynth, false, 1.0f, 0.0f },
                               { "resynth_harm8", madizer::PlaybackMethod::resynth, false, 1.0f, 1.0f, 8 } };
    for (const auto& m : methods)
        for (const int semis : { 0, -7, 7 })
            for (const float speed : { 1.0f, 0.5f })
            {
                if (m.method == madizer::PlaybackMethod::resample && ! m.stretch && speed != 1.0f)
                    continue;   // リサンプル再生は SPEED を持たない
                madizer::Engine engine;
                engine.prepare(fs, 512);
                engine.setRealtime(false);
                engine.setMaterial(pool.get(id));
                engine.setAnalysis(analysis);
                madizer::PlaybackSettings p;
                p.method = m.method;
                p.stretch = m.stretch;
                p.speed = speed;
                p.formantKeep = m.keep;
                p.noise = m.noise;
                p.harmonics = m.harmonics;
                engine.setPlayback(p);
                const double seconds = (double) length / fs / juce::jmax(0.05f, speed) + 0.5;
                juce::AudioBuffer<float> out(2, (int) (seconds * fs));
                out.clear();
                juce::AudioBuffer<float> block(2, 512);
                for (int at = 0; at < out.getNumSamples(); at += 512)
                {
                    juce::MidiBuffer midi;
                    if (at == 0)
                        midi.addEvent(juce::MidiMessage::noteOn(1, 60 + semis, 1.0f), 0);
                    engine.process(block, midi);
                    const int n = juce::jmin(512, out.getNumSamples() - at);
                    for (int c = 0; c < 2; ++c)
                        out.copyFrom(c, at, block, c, 0, n);
                }
                const auto name = juce::String("M_") + m.name + "_" + (semis > 0 ? "+" : "") + juce::String(semis) + "_speed"
                                  + juce::String(juce::roundToInt(speed * 100)) + ".wav";
                const auto file = outDir.getChildFile(name);
                file.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> writer(
                    wav.createWriterFor(new juce::FileOutputStream(file), fs, 2, 32, {}, 0));
                REQUIRE(writer != nullptr);
                writer->writeFromAudioSampleBuffer(out, 0, out.getNumSamples());
                std::cout << name << "\n";
            }
}
