// MADIZER Lab：再生方式の聞き比べプレーヤー（設計書 docs/superpowers/specs/2026-12-15-method-lab-design.md）。
// 素材を読み、方式ごとに範囲全体を裏で書き出して、数字キーで切り替えながらループで鳴らす。試験用なので画面の文字は日本語
#include "LabLoop.h"
#include "LabRender.h"
#include "LabWaveform.h"

#include "core/AdditiveSynth.h"
#include "core/Analysis.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <memory>

namespace lab
{
namespace
{
const juce::String fontName = "Meiryo UI";

// 日本語の文字列は UTF-8 として読む（juce::String は const char* を ASCII として扱う）
juce::String U8(const char* s)
{
    return juce::String::fromUTF8(s);
}

juce::String methodName(Method m)
{
    switch (m)
    {
        case Method::resample: return U8("1  Resample（元）");
        case Method::stretch: return U8("2  STRETCH（Signalsmith）");
        case Method::psola: return "3  PSOLA";
        case Method::resynth: return U8("4  Resynth（今）");
        case Method::additive: return U8("5  Additive（案：加算合成）");
        case Method::harmor: return U8("6  Harmor 式（案）");
        default: return "";
    }
}

const char* methodFileName(Method m)
{
    switch (m)
    {
        case Method::resample: return "1_resample";
        case Method::stretch: return "2_stretch";
        case Method::psola: return "3_psola";
        case Method::resynth: return "4_resynth";
        case Method::additive: return "5_additive";
        case Method::harmor: return "6_harmor";
        default: return "";
    }
}
} // namespace

// 書き出した音をループで鳴らす。方式を切り替えても、範囲の中の同じ割合の所から続ける
class Player : public juce::AudioSource
{
public:
    void prepareToPlay(int, double rate) override
    {
        edge = juce::jmax(1, (int) (0.004 * rate));   // 端と切り替えのフェード 4 ms
        gapLength = (int) (0.25 * rate);              // ループで頭へ戻る前の無音（端のプチッと継ぎ目を方式の音と間違えないように）
    }
    void releaseResources() override {}

    void setBuffer(std::shared_ptr<const juce::AudioBuffer<float>> b, float g)
    {
        const juce::ScopedLock sl(lock);
        buffer = std::move(b);
        gain = g;
        sinceSwitch = 0;   // 切り替えた所はフェードインで入る
    }
    void setGain(float g)
    {
        const juce::ScopedLock sl(lock);
        gain = g;
    }
    void setPlaying(bool p)
    {
        const juce::ScopedLock sl(lock);
        playing = p;
    }
    bool isPlaying() const { return playing; }
    void setLoop(bool l) { loop = l; }
    void rewind() { setFraction(0.0); }
    // 範囲の中の割合の所へ飛ぶ（飛んだ所はフェードインで入る）
    void setFraction(double f)
    {
        const juce::ScopedLock sl(lock);
        fraction = juce::jlimit(0.0, 1.0, f);
        gapLeft = 0;
        sinceSwitch = 0;
    }
    double getFraction() const { return fraction; }

    void getNextAudioBlock(const juce::AudioSourceChannelInfo& info) override
    {
        info.clearActiveBufferRegion();
        const juce::ScopedLock sl(lock);
        if (! playing || buffer == nullptr || buffer->getNumSamples() == 0)
            return;
        const int len = buffer->getNumSamples();
        int index = juce::jlimit(0, len - 1, (int) (fraction * len));
        for (int i = 0; i < info.numSamples; ++i)
        {
            if (gapLeft > 0)   // 頭へ戻る前の無音
            {
                --gapLeft;
                continue;
            }
            // 端（頭と終わり）と切り替えた所は 4 ms のフェード
            const float ramp = juce::jmin(1.0f, (float) juce::jmin(index, len - 1 - index, sinceSwitch) / (float) edge);
            ++sinceSwitch;
            for (int c = 0; c < info.buffer->getNumChannels(); ++c)
                info.buffer->setSample(c, info.startSample + i,
                                       buffer->getSample(juce::jmin(c, buffer->getNumChannels() - 1), index) * gain * ramp);
            if (++index >= len)
            {
                if (! loop)
                {
                    playing = false;
                    index = 0;
                    break;
                }
                index = 0;
                gapLeft = gapLength;
            }
        }
        fraction = (double) index / len;
    }

private:
    juce::CriticalSection lock;
    std::shared_ptr<const juce::AudioBuffer<float>> buffer;
    float gain = 1.0f;
    int edge = 192, gapLength = 12000, gapLeft = 0, sinceSwitch = 1 << 30;
    std::atomic<bool> playing { false }, loop { true };
    std::atomic<double> fraction { 0.0 };
};

// 切り取った範囲だけを解析する裏のスレッド。Harvest と倍音のモデルは素材 1 秒あたり約 1.4 秒かかる（44 秒の素材で約 73 秒）ので、
// 書き出しのスレッドと分け、範囲を変えたら途中でやめてやり直す
class Analyser : public juce::Thread
{
public:
    std::function<void(const juce::String&)> onStatus;
    std::function<void()> onDone;

    Analyser() : juce::Thread("lab analysis") {}
    ~Analyser() override { stop(); }

    void stop()
    {
        signalThreadShouldExit();
        cancel = true;
        notify();
        stopThread(10000);
    }

    // m を解析する（前の頼みはやめる）
    void request(std::shared_ptr<const Material> m, int id)
    {
        {
            const juce::ScopedLock sl(lock);
            job = std::move(m);
            jobId = id;
            cancel = true;
        }
        notify();
    }

    // 済んだ解析つきの素材（id が合うときだけ）
    std::shared_ptr<const Material> take(int id)
    {
        const juce::ScopedLock sl(lock);
        return doneId == id ? done : nullptr;
    }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            std::shared_ptr<const Material> m;
            int id = 0;
            {
                const juce::ScopedLock sl(lock);
                std::swap(m, job);
                id = jobId;
                cancel = false;
            }
            if (m == nullptr)
            {
                wait(-1);
                continue;
            }
            const auto stopNow = [this] { return threadShouldExit() || cancel.load(); };
            const double seconds = m->audio.getNumSamples() / m->sampleRate;
            const auto range = juce::String(seconds, 2) + U8(" 秒の範囲");
            onStatus(U8("解析中（YIN）… ") + range + U8("。終わるまで Resample・STRETCH だけ鳴らせます（短く切り取ると早く済みます）"));
            madizer::AnalysisSettings settings;
            auto quick = madizer::analyse(m->audio, m->sampleRate, settings, stopNow);
            if (quick == nullptr || stopNow())
                continue;
            onStatus(U8("解析中（Harvest と倍音のモデル。約 ") + juce::String((int) std::ceil(seconds * 1.4)) + U8(" 秒）… ") + range
                     + U8("。終わるまで Resample・STRETCH だけ鳴らせます"));
            auto analysis = madizer::refinePitch(*quick, madizer::PitchMethod::harvest, settings, stopNow, &m->audio);
            if (analysis == nullptr || stopNow())
                continue;
            auto out = std::make_shared<Material>();
            out->audio = m->audio;
            out->sampleRate = m->sampleRate;
            out->analysis = analysis;
            if (analysis->harmonic != nullptr)
                out->bands = madizer::AdditiveSynth::buildNoiseBands(*analysis->harmonic);
            {
                const juce::ScopedLock sl(lock);
                done = out;
                doneId = id;
            }
            onStatus(U8("解析が済みました（") + range + U8("、周期の位置 ") + juce::String((int) analysis->pitchMarks.size())
                     + U8(" 個）。数字キーで方式を選んで鳴らせます"));
            if (onDone)
                onDone();
        }
    }

    juce::CriticalSection lock;
    std::shared_ptr<const Material> job, done;
    int jobId = 0, doneId = -1;
    std::atomic<bool> cancel { false };
};

bool needsAnalysis(Method m)
{
    return m != Method::resample && m != Method::stretch && m != Method::harmor;   // Harmor 式は自分で STFT を作る
}

struct Row
{
    Method method = Method::resample;
    MethodParams params;
    std::shared_ptr<const juce::AudioBuffer<float>> buffer;
    float matchGain = 1.0f;
    std::atomic<int> wanted { 0 };
    int rendered = -1;
    std::atomic<bool> cancel { false };
    double seconds = 0.0;   // 書き出しにかかった時間

    std::unique_ptr<juce::TextButton> play;
    std::unique_ptr<juce::Label> name, status;
    std::vector<std::unique_ptr<juce::Component>> controls;
    std::vector<std::unique_ptr<juce::Label>> controlLabels;
};

class MainComponent : public juce::Component,
                      private juce::Timer,
                      private juce::Thread,
                      public juce::FileDragAndDropTarget
{
public:
    MainComponent() : juce::Thread("lab render")
    {
        formats.registerBasicFormats();
        setWantsKeyboardFocus(true);

        addButton(open, U8("素材を開く…"), [this] { chooseFile(); });
        addButton(save, U8("WAV に書き出す"), [this] { saveWavs(); });
        addAndMakeVisible(fileLabel);
        addAndMakeVisible(statusLabel);
        fileLabel.setText(U8("素材なし（ファイルを窓に落とすか「素材を開く」）"), juce::dontSendNotification);
        levelMatch.setButtonText(U8("音量をそろえる"));
        levelMatch.setToggleState(true, juce::dontSendNotification);
        levelMatch.onClick = [this] { refreshPlayerGain(); };
        levelMatch.setWantsKeyboardFocus(false);
        addAndMakeVisible(levelMatch);
        loopToggle.setButtonText(U8("くり返し再生"));
        loopToggle.setToggleState(true, juce::dontSendNotification);
        loopToggle.onClick = [this] { player.setLoop(loopToggle.getToggleState()); };
        loopToggle.setWantsKeyboardFocus(false);
        addAndMakeVisible(loopToggle);

        addGlobal(U8("KEY（半音）"), -24, 24, 1, 0);
        addGlobal(U8("SPEED（%）"), 10, 200, 1, 100);
        addGlobal(U8("KEEP（%）"), 0, 100, 1, 100);
        addGlobal(U8("SHIFT（半音）"), -12, 12, 0.1, 0);
        addGlobal(U8("FROM（%）"), 0, 100, 0.001, 0);
        addGlobal(U8("TO（%）"), 0, 100, 0.001, 100);

        // 波形：ドラッグで範囲を切り取り、クリックで再生位置
        addAndMakeVisible(waveform);
        waveform.onRangeChanged = [this](double f, double t, bool final) {
            globals[4]->setValue(f * 100.0, juce::dontSendNotification);
            globals[5]->setValue(t * 100.0, juce::dontSendNotification);
            if (final)
            {
                player.rewind();
                changed(-1);
            }
        };
        waveform.onSeek = [this](double p) { seekToSource(p); };
        waveform.getPlayPosition = [this] { return playPositionInSource(); };
        waveform.onLoopChanged = [this](double f, double t, bool final) {
            loopFrom = f;
            loopTo = t;
            if (! loopOn.getToggleState())
                loopOn.setToggleState(true, juce::dontSendNotification);
            if (final)
            {
                currentCandidate = -1;
                refreshLoopView();
                player.rewind();
                changed(-1);
            }
        };
        setupLoopControls();

        for (int i = 0; i < (int) Method::count; ++i)
        {
            auto& row = rows[(size_t) i];
            row.method = (Method) i;
            row.play = std::make_unique<juce::TextButton>(U8("▶"));
            row.play->setWantsKeyboardFocus(false);
            row.play->onClick = [this, i] { select(i, true); };
            addAndMakeVisible(*row.play);
            row.name = std::make_unique<juce::Label>();
            row.name->setText(methodName(row.method), juce::dontSendNotification);
            addAndMakeVisible(*row.name);
            row.status = std::make_unique<juce::Label>();
            row.status->setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(*row.status);
            auto& p = row.params;
            switch (row.method)
            {
                case Method::psola:
                    addCombo(i, U8("無声の所"), { U8("元の高さ（今）"), U8("キーへ移す（STRETCH）") }, 0, [&p](int v) { p.unvoiced = v; });
                    addSlider(i, U8("無声の大きさ dB"), -40, 6, 0.5, 0, [&p](double v) { p.unvoicedGainDb = v; });
                    addSlider(i, U8("有声の届く範囲（周期）"), 1, 6, 0.1, 1, [&p](double v) { p.reach = v; });
                    addSlider(i, U8("混ぜる時間 ms"), 1, 40, 0.5, 5, [&p](double v) { p.fadeMs = v; });
                    break;
                case Method::resynth:
                    addSlider(i, U8("HARM（倍音の数）"), 1, 512, 1, 512, [&p](double v) { p.harmonics = (int) v; });
                    addSlider(i, "NOISE %", 0, 200, 1, 100, [&p](double v) { p.noise = v / 100.0; });
                    addSlider(i, U8("BLUR ms（ならし）"), 0, 300, 1, 0, [&p](double v) { p.blurMs = v; });
                    addCombo(i, U8("SPEED 100% のとき"), { U8("なめらかに近づける（案）"), U8("プラグインの今"), U8("いつも散らす（劣化した案）") }, 0,
                             [&p](int v) { p.exactAtNatural = v; });
                    break;
                case Method::additive:
                    addSlider(i, U8("HARM（倍音の数）"), 1, 512, 1, 512, [&p](double v) { p.harmonics = (int) v; });
                    addSlider(i, "NOISE %", 0, 200, 1, 100, [&p](double v) { p.noise = v / 100.0; });
                    addCombo(i, U8("NOISE の作り方"), { U8("帯域の雑音"), U8("元の残り（今の Resynth と同じ）") }, 1,
                             [&p](int v) { p.noiseSource = v; });
                    addSlider(i, U8("BLUR ms（ならし）"), 0, 300, 1, 0, [&p](double v) { p.blurMs = v; });
                    addCombo(i, U8("始めの位相"), { U8("元の位相"), U8("ばらばら"), "0" }, 0, [&p](int v) { p.phase = v; });
                    addSlider(i, U8("アタック ms（頭だけ元の残り）"), 0, 120, 1, 15, [&p](double v) { p.attackMs = v; });
                    break;
                case Method::harmor:
                    addSlider(i, U8("SHARP %（−：立ち上がりだけ ＋：山にもそろえる）"), -100, 100, 1, 100, [&p](double v) { p.harmorSharp = v / 100.0; });
                    addCombo(i, U8("行の間隔"), { U8("ビン 4 本に 1 本（約 86 Hz）"), U8("2 本に 1 本（約 43 Hz）") }, 0,
                             [&p](int v) { p.harmorKeepEvery = v == 0 ? 4 : 2; });
                    addSlider(i, U8("刻み ms"), 2, 20, 0.5, 6, [&p](double v) { p.harmorHopMs = v; });
                    addCombo(i, U8("立ち上がりの時間"), { U8("保つ（元の速さ）"), U8("SPEED のまま") }, 0, [&p](int v) { p.harmorTransientLock = v == 0; });
                    addSlider(i, U8("直す間隔（サンプル）"), 8, 512, 8, 64, [&p](double v) { p.harmorUpdateSamples = (int) v; });
                    addSlider(i, U8("山にそろえる基準（振幅）"), 0.01, 2, 0.01, 1, [&p](double v) { p.harmorLockReference = v; });
                    break;
                default:
                    break;
            }
        }

        deviceManager.initialiseWithDefaultDevices(0, 2);
        sourcePlayer.setSource(&player);
        deviceManager.addAudioCallback(&sourcePlayer);
        setSize(1240, 992);
        analyser.onStatus = [this](const juce::String& s) { setStatusAsync(s); };
        analyser.onDone = [this] { notify(); };
        analyser.startThread();
        startThread();
        startTimerHz(30);
    }

    ~MainComponent() override
    {
        for (auto& r : rows)
            r.cancel = true;
        analyser.stop();
        signalThreadShouldExit();
        notify();
        stopThread(10000);
        deviceManager.removeAudioCallback(&sourcePlayer);
        sourcePlayer.setSource(nullptr);
    }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff15171b));
        g.setColour(juce::Colour(0xff2a2e35));
        for (int i = 0; i < (int) Method::count; ++i)
            g.fillRect(rowBounds(i).reduced(0, 2));
        if (selected >= 0)
        {
            g.setColour(juce::Colour(0xff8fa8c8));
            g.drawRect(rowBounds(selected).reduced(0, 2), 2);
            // 再生位置
            const auto b = rowBounds(selected).reduced(0, 2);
            const int x = b.getX() + (int) (player.getFraction() * b.getWidth());
            g.drawVerticalLine(x, (float) b.getBottom() - 6.0f, (float) b.getBottom());
        }
        g.setColour(juce::Colours::grey);
        g.setFont(juce::FontOptions(fontName, 13.0f, juce::Font::plain));
        g.drawText(U8("数字キー 1〜6：方式を切り替えて鳴らす　Space：止める・鳴らす　Esc：頭へ　つまみを動かすと裏で書き出し直します（書き出し中は前の音）"),
                   12, getHeight() - 26, getWidth() - 24, 20, juce::Justification::centredLeft);
        g.drawText(U8("波形：ドラッグで範囲を切り取る（黄色の端はつかめる）　クリック：そこから鳴らす　ホイール：拡大縮小（Shift：左右へ）　ダブルクリック：全体　下の帯：ドラッグでループ（緑の端はつかめる）"),
                   12, getHeight() - 46, getWidth() - 24, 20, juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto top = getLocalBounds().reduced(12).removeFromTop(28);
        open.setBounds(top.removeFromLeft(120));
        top.removeFromLeft(8);
        save.setBounds(top.removeFromRight(130));
        top.removeFromRight(8);
        levelMatch.setBounds(top.removeFromRight(130));
        loopToggle.setBounds(top.removeFromRight(80));
        fileLabel.setBounds(top);
        statusLabel.setBounds(12, 44, getWidth() - 24, 22);
        auto globalsArea = juce::Rectangle<int>(12, 72, getWidth() - 24, 48);
        const int w = globalsArea.getWidth() / (int) globals.size();
        for (size_t i = 0; i < globals.size(); ++i)
        {
            auto cell = globalsArea.removeFromLeft(w).reduced(4, 0);
            globalLabels[i]->setBounds(cell.removeFromTop(18));
            globals[i]->setBounds(cell);
        }
        waveform.setBounds(12, 126, getWidth() - 24, 128);
        {
            auto bar = juce::Rectangle<int>(12, 258, getWidth() - 24, 46);
            const auto cell = [&bar](int width) { return bar.removeFromLeft(width).reduced(4, 0); };
            auto c = cell(150);
            loopOn.setBounds(c.withTrimmedTop(18));
            c = cell(190);
            loopLabels[0]->setBounds(c.removeFromTop(18));
            finderBox.setBounds(c.removeFromTop(26));
            c = cell(70);
            detectButton.setBounds(c.withTrimmedTop(18).removeFromTop(26));
            c = cell(36);
            prevButton.setBounds(c.withTrimmedTop(18).removeFromTop(26));
            c = cell(36);
            nextButton.setBounds(c.withTrimmedTop(18).removeFromTop(26));
            c = cell(150);
            candidateLabel.setBounds(c.withTrimmedTop(18).removeFromTop(26));
            for (int k = 0; k < 3; ++k)
            {
                c = cell(juce::jmax(120, bar.getWidth() / (3 - k)));
                loopLabels[(size_t) (2 + k)]->setBounds(c.removeFromTop(18));
                loopSliders[(size_t) k]->setBounds(c.removeFromTop(26));
            }
            auto bar2 = juce::Rectangle<int>(12, 304, getWidth() - 24, 46);
            const auto cell2 = [&bar2](int width) { return bar2.removeFromLeft(width).reduced(4, 0); };
            auto d = cell2(420);
            templateLabels[0]->setBounds(d.removeFromTop(18));
            loopModeBox.setBounds(d.removeFromTop(26));
            for (size_t k = 0; k < templateSliders.size(); ++k)
            {
                d = cell2(300);
                templateLabels[k + 1]->setBounds(d.removeFromTop(18));
                templateSliders[k]->setBounds(d.removeFromTop(26));
            }
        }
        for (int i = 0; i < (int) Method::count; ++i)
        {
            auto& row = rows[(size_t) i];
            auto b = rowBounds(i).reduced(8, 8);
            auto head = b.removeFromLeft(250);
            row.play->setBounds(head.removeFromLeft(36).withSizeKeepingCentre(36, 36));
            head.removeFromLeft(8);
            row.name->setBounds(head.removeFromTop(28));
            row.status->setBounds(b.removeFromRight(250).removeFromTop(28));
            const int n = (int) row.controls.size();
            if (n == 0)
                continue;
            const int cw = juce::jmin(190, b.getWidth() / n);
            for (int k = 0; k < n; ++k)
            {
                auto cell = b.removeFromLeft(cw).reduced(4, 0);
                row.controlLabels[(size_t) k]->setBounds(cell.removeFromTop(18));
                row.controls[(size_t) k]->setBounds(cell.removeFromTop(28));
            }
        }
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto c = key.getTextCharacter();
        if (c >= '1' && c <= '0' + (int) Method::count)
        {
            select(c - '1', true);
            return true;
        }
        if (key == juce::KeyPress::spaceKey)
        {
            player.setPlaying(! player.isPlaying());
            return true;
        }
        if (key == juce::KeyPress::escapeKey)
        {
            player.rewind();
            return true;
        }
        return false;
    }

    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& files, int, int) override
    {
        if (! files.isEmpty())
            load(juce::File(files[0]));
    }

private:
    juce::Rectangle<int> rowBounds(int i) const
    {
        const int top = 356, h = 96;
        return { 12, top + i * h, getWidth() - 24, h };
    }

    void addButton(juce::TextButton& b, const juce::String& text, std::function<void()> f)
    {
        b.setButtonText(text);
        b.onClick = std::move(f);
        b.setWantsKeyboardFocus(false);
        addAndMakeVisible(b);
    }

    void styleSlider(juce::Slider& s, double min, double max, double step, double value)
    {
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 22);
        s.setRange(min, max, step);
        s.setValue(value, juce::dontSendNotification);
        s.setDoubleClickReturnValue(true, value);
        s.setWantsKeyboardFocus(false);
    }

    void addGlobal(const juce::String& name, double min, double max, double step, double value)
    {
        auto s = std::make_unique<juce::Slider>();
        styleSlider(*s, min, max, step, value);
        s->onValueChange = [this] { changed(-1); };
        addAndMakeVisible(*s);
        auto l = std::make_unique<juce::Label>();
        l->setText(name, juce::dontSendNotification);
        addAndMakeVisible(*l);
        globals.push_back(std::move(s));
        globalLabels.push_back(std::move(l));
    }

    void addSlider(int row, const juce::String& name, double min, double max, double step, double value, std::function<void(double)> set)
    {
        auto s = std::make_unique<juce::Slider>();
        styleSlider(*s, min, max, step, value);
        auto* raw = s.get();
        s->onValueChange = [this, row, raw, set] {
            {
                const juce::ScopedLock sl(paramLock);
                set(raw->getValue());
            }
            changed(row);
        };
        addControl(row, name, std::move(s));
    }

    void addCombo(int row, const juce::String& name, const juce::StringArray& items, int value, std::function<void(int)> set)
    {
        auto c = std::make_unique<juce::ComboBox>();
        c->addItemList(items, 1);
        c->setSelectedItemIndex(value, juce::dontSendNotification);
        c->setWantsKeyboardFocus(false);
        auto* raw = c.get();
        c->onChange = [this, row, raw, set] {
            {
                const juce::ScopedLock sl(paramLock);
                set(raw->getSelectedItemIndex());
            }
            changed(row);
        };
        addControl(row, name, std::move(c));
    }

    void addControl(int row, const juce::String& name, std::unique_ptr<juce::Component> c)
    {
        auto& r = rows[(size_t) row];
        addAndMakeVisible(*c);
        auto l = std::make_unique<juce::Label>();
        l->setText(name, juce::dontSendNotification);
        l->setFont(juce::FontOptions(fontName, 12.0f, juce::Font::plain));
        addAndMakeVisible(*l);
        r.controls.push_back(std::move(c));
        r.controlLabels.push_back(std::move(l));
    }

    Globals readGlobals() const
    {
        Globals g;
        g.semitones = globals[0]->getValue();
        g.speed = globals[1]->getValue() / 100.0;
        g.keep = globals[2]->getValue() / 100.0;
        g.shift = globals[3]->getValue();
        g.from = globals[4]->getValue() / 100.0;
        g.to = globals[5]->getValue() / 100.0;
        if (g.to <= g.from)
            g.to = juce::jmin(1.0, g.from + 0.0001);
        if (g.to <= g.from)
            g.from = g.to - 0.0001;
        // ループ（範囲の中に収める）
        g.loopFrom = juce::jlimit(g.from, g.to, loopFrom);
        g.loopTo = juce::jlimit(g.from, g.to, loopTo);
        g.loop = loopOn.getToggleState() && g.loopTo > g.loopFrom;
        g.holdSeconds = loopSliders[0]->getValue();
        g.waveFade = loopSliders[1]->getValue() / 100.0;
        g.spectFadeSeconds = loopSliders[2]->getValue() / 1000.0;
        g.loopMode = loopModeBox.getSelectedItemIndex();
        g.segmentMinSeconds = templateSliders[0]->getValue() / 1000.0;
        g.trendSeconds = templateSliders[1]->getValue() / 1000.0;
        return g;
    }

    void setupLoopControls()
    {
        loopOn.setButtonText(U8("ループ（押し続け）"));
        loopOn.setWantsKeyboardFocus(false);
        loopOn.onClick = [this] {
            refreshLoopView();
            player.rewind();
            changed(-1);
        };
        addAndMakeVisible(loopOn);
        finderBox.addItemList({ U8("MADIZER（今の候補）"), U8("Wave（周期に合わせる）"), U8("Spec（安定した所）") }, 1);
        finderBox.setSelectedItemIndex(1, juce::dontSendNotification);
        finderBox.setWantsKeyboardFocus(false);
        addAndMakeVisible(finderBox);
        cyclesBox.addItemList({ "1", "2", "4", "8" }, 1);
        cyclesBox.setSelectedItemIndex(0, juce::dontSendNotification);
        cyclesBox.setWantsKeyboardFocus(false);   // 周期の数は使わない（2026-12-15 のユーザーの判断。いつも 1 周期）
        addButton(detectButton, U8("検出"), [this] { detectLoop(); });
        addButton(prevButton, U8("◀"), [this] { stepCandidate(-1); });
        addButton(nextButton, U8("▶"), [this] { stepCandidate(1); });
        candidateLabel.setText(U8("候補なし"), juce::dontSendNotification);
        addAndMakeVisible(candidateLabel);
        const char* names[] = { "検出のしかた", "周期の数（Wave）", "鳴らす長さ 秒", "FADE %（Resample・STRETCH）", "継ぎ目 ms（Additive・Resynth）" };
        for (size_t k = 0; k < loopLabels.size(); ++k)
        {
            loopLabels[k] = std::make_unique<juce::Label>();
            loopLabels[k]->setText(U8(names[k]), juce::dontSendNotification);
            loopLabels[k]->setFont(juce::FontOptions(fontName, 12.0f, juce::Font::plain));
            if (k != 1)
                addAndMakeVisible(*loopLabels[k]);
        }
        loopModeBox.addItemList({ U8("折り返し（今）"), U8("揺らぎテンプレート（ランダムな区間・ゆっくりした変化をならす）") }, 1);
        loopModeBox.setSelectedItemIndex(0, juce::dontSendNotification);
        loopModeBox.setWantsKeyboardFocus(false);
        loopModeBox.onChange = [this] { changed(-1); };
        addAndMakeVisible(loopModeBox);
        const char* templateNames[] = { "ループのしかた", "区間の最短 ms（テンプレート）", "ならす幅 ms（0 でならさない。Additive・Resynth）" };
        for (size_t k = 0; k < templateLabels.size(); ++k)
        {
            templateLabels[k] = std::make_unique<juce::Label>();
            templateLabels[k]->setText(U8(templateNames[k]), juce::dontSendNotification);
            templateLabels[k]->setFont(juce::FontOptions(fontName, 12.0f, juce::Font::plain));
            addAndMakeVisible(*templateLabels[k]);
        }
        const double templateRanges[2][4] = { { 30, 1000, 5, 150 }, { 0, 1000, 10, 200 } };
        for (size_t k = 0; k < templateSliders.size(); ++k)
        {
            templateSliders[k] = std::make_unique<juce::Slider>();
            styleSlider(*templateSliders[k], templateRanges[k][0], templateRanges[k][1], templateRanges[k][2], templateRanges[k][3]);
            templateSliders[k]->onValueChange = [this] { changed(-1); };
            addAndMakeVisible(*templateSliders[k]);
        }
        const double ranges[3][4] = { { 1, 10, 0.5, 4 }, { 0, 50, 1, 0 }, { 0, 200, 1, 30 } };
        for (size_t k = 0; k < loopSliders.size(); ++k)
        {
            loopSliders[k] = std::make_unique<juce::Slider>();
            styleSlider(*loopSliders[k], ranges[k][0], ranges[k][1], ranges[k][2], ranges[k][3]);
            loopSliders[k]->onValueChange = [this] { changed(-1); };
            addAndMakeVisible(*loopSliders[k]);
        }
    }

    void refreshLoopView()
    {
        std::vector<std::pair<double, double>> c;
        for (const auto& f : candidates)
            c.emplace_back(f.from, f.to);
        waveform.setLoop(loopOn.getToggleState(), loopFrom, loopTo);
        waveform.setCandidates(c, currentCandidate);
        juce::String text;
        if (currentCandidate >= 0)
        {
            const auto& f = candidates[(size_t) currentCandidate];
            text = U8("よい順 ") + juce::String(currentCandidate + 1) + " / " + juce::String((int) candidates.size()) + U8(" 番");
            const double seconds = (f.to - f.from) * sourceSeconds;
            if (f.cycles > 0 && seconds > 0.0)
                text += U8("（") + juce::String(f.cycles / seconds, 1) + U8(" Hz）");
        }
        else
            text = candidates.empty() ? U8("候補なし") : U8("候補 ") + juce::String((int) candidates.size()) + U8(" 個");
        candidateLabel.setText(text, juce::dontSendNotification);
    }

    // 範囲の中のループを検出し、よい順の 1 番を選ぶ（解析が要る）
    void detectLoop()
    {
        Segment seg;
        {
            const juce::ScopedLock sl(bufferLock);
            seg = segment;
        }
        const auto g = readGlobals();
        if (seg.material == nullptr || ! seg.analysed || ! covers(seg, g))
        {
            statusLabel.setText(U8("解析が済んでから検出できます（状態の欄に進み具合が出ます）"), juce::dontSendNotification);
            return;
        }
        const double segN = seg.material->audio.getNumSamples(), scale = seg.to - seg.from;
        const auto local = toSegment(g, seg);
        const auto finder = (LoopFinder) finderBox.getSelectedItemIndex();
        const int cycles = 1;
        const auto found = findLoops(finder, *seg.material, local.from * segN, local.to * segN, cycles);
        candidates.clear();
        for (const auto& f : found)
            candidates.push_back({ seg.from + f.start / segN * scale, seg.from + f.end / segN * scale, f.cycles, f.score });
        if (candidates.empty())
        {
            currentCandidate = -1;
            refreshLoopView();
            statusLabel.setText(finderBox.getText() + U8("：範囲の中にループが見つかりませんでした"), juce::dontSendNotification);
            return;
        }
        statusLabel.setText(finderBox.getText() + U8("：候補 ") + juce::String((int) candidates.size())
                                + U8(" 個。よい順の 1 番を選びました（◀ ▶ で左右の候補へ。下の帯の点）"),
                            juce::dontSendNotification);
        applyCandidate(0);
    }

    void applyCandidate(int index)
    {
        currentCandidate = index;
        loopFrom = candidates[(size_t) index].from;
        loopTo = candidates[(size_t) index].to;
        loopOn.setToggleState(true, juce::dontSendNotification);
        refreshLoopView();
        player.rewind();
        changed(-1);
    }

    // ◀ ▶：今のループの真ん中から、左（右）で一番近い候補へ（D-114 と同じ考え）
    void stepCandidate(int direction)
    {
        if (candidates.empty())
            return;
        const double centre = 0.5 * (loopFrom + loopTo);
        int best = -1;
        double bestDistance = 1e9;
        for (int i = 0; i < (int) candidates.size(); ++i)
        {
            const double c = 0.5 * (candidates[(size_t) i].from + candidates[(size_t) i].to);
            const double d = (c - centre) * direction;
            if (i != currentCandidate && d > 1e-12 && d < bestDistance)
                bestDistance = d, best = i;
        }
        if (best >= 0)
            applyCandidate(best);
    }

    // 出力の再生位置を素材の位置（割合）に直す。ループや方式の読む速さを考える
    double playPositionInSource()
    {
        if (selected < 0)
            return -1.0;
        Segment seg;
        std::shared_ptr<const juce::AudioBuffer<float>> buffer;
        {
            const juce::ScopedLock sl(bufferLock);
            seg = segment;
            buffer = rows[(size_t) selected].buffer;
        }
        const auto g = readGlobals();
        if (seg.material == nullptr || buffer == nullptr || ! covers(seg, g))
            return g.from + player.getFraction() * (g.to - g.from);
        const auto path = readPathFor(rows[(size_t) selected].method, *seg.material, toSegment(g, seg), outRate);
        const double pos = path.at((int) (player.getFraction() * buffer->getNumSamples()));
        return seg.from + pos / seg.material->audio.getNumSamples() * (seg.to - seg.from);
    }

    // 素材の中の位置（割合）から鳴らす。範囲の外なら範囲の端
    void seekToSource(double p)
    {
        if (! loaded)
            return;
        const auto g = readGlobals();
        double fraction = (juce::jlimit(g.from, g.to, p) - g.from) / (g.to - g.from);
        if (selected >= 0)
        {
            Segment seg;
            std::shared_ptr<const juce::AudioBuffer<float>> buffer;
            {
                const juce::ScopedLock sl(bufferLock);
                seg = segment;
                buffer = rows[(size_t) selected].buffer;
            }
            if (seg.material != nullptr && buffer != nullptr && covers(seg, g))
            {
                // 出力の何サンプル目がその位置か（ループの終わりより後は、ループの終わり）
                const auto path = readPathFor(rows[(size_t) selected].method, *seg.material, toSegment(g, seg), outRate);
                double pos = (juce::jlimit(g.from, g.to, p) - seg.from) / (seg.to - seg.from) * seg.material->audio.getNumSamples();
                if (path.loop)
                    pos = juce::jmin(pos, path.loopEnd - path.advance);
                fraction = juce::jlimit(0.0, 1.0, (pos - path.start) / path.advance / buffer->getNumSamples());
            }
        }
        player.setFraction(fraction);
        if (selected < 0)
            select(0, true);
        else
            player.setPlaying(true);
    }

    // row が −1 なら全部の方式（共通のつまみ）
    void changed(int row)
    {
        {
            const juce::ScopedLock sl(paramLock);
            globalsSnapshot = readGlobals();
            waveform.setRange(globalsSnapshot.from, globalsSnapshot.to);
        }
        refreshLoopView();
        for (int i = 0; i < (int) Method::count; ++i)
            if (row < 0 || row == i
                || (row == (int) Method::stretch && i == (int) Method::psola))   // PSOLA の「キーへ移す」は STRETCH の音を使う
            {
                rows[(size_t) i].wanted++;
                rows[(size_t) i].cancel = true;
            }
        notify();
    }

    void select(int i, bool play)
    {
        selected = i;
        auto& row = rows[(size_t) i];
        std::shared_ptr<const juce::AudioBuffer<float>> b;
        float g = 1.0f;
        {
            const juce::ScopedLock sl(bufferLock);
            b = row.buffer;
            g = row.matchGain;
        }
        player.setBuffer(b, levelMatch.getToggleState() ? g : 1.0f);
        if (play)
            player.setPlaying(true);
        repaint();
    }

    void refreshPlayerGain()
    {
        if (selected < 0)
            return;
        const juce::ScopedLock sl(bufferLock);
        player.setGain(levelMatch.getToggleState() ? rows[(size_t) selected].matchGain : 1.0f);
    }

    void chooseFile()
    {
        chooser = std::make_unique<juce::FileChooser>(U8("素材を選ぶ"), lastFile, formats.getWildcardForAllFormats());
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [this](const juce::FileChooser& fc) {
                                 if (fc.getResult().existsAsFile())
                                     load(fc.getResult());
                             });
    }

    void load(const juce::File& file)
    {
        {
            const juce::ScopedLock sl(paramLock);
            pendingFile = file;
        }
        lastFile = file;
        fileLabel.setText(file.getFileName() + U8("（読み込み中…）"), juce::dontSendNotification);
        for (auto& r : rows)
            r.cancel = true;
        notify();
    }

    // ---- 裏のスレッド：読み込みと書き出し（解析は Analyser） ----
    // 範囲（前後に 0.1 秒の余白）だけを切り出した素材。解析が済むまでは analysed が false で、Resample・STRETCH だけ書き出す
    struct Segment
    {
        std::shared_ptr<const Material> material;
        double from = 0.0, to = 1.0;           // 切り出した所（元の素材の長さに対する割合）
        double wantFrom = 0.0, wantTo = 1.0;   // 切り出したときの範囲
        int id = 0;
        bool analysed = false;
    };

    void run() override
    {
        while (! threadShouldExit())
        {
            wait(200);
            if (threadShouldExit())
                break;
            juce::File file;
            {
                const juce::ScopedLock sl(paramLock);
                std::swap(file, pendingFile);
            }
            if (file != juce::File())
                readFile(file);
            if (source == nullptr)
                continue;
            wait(120);   // つまみを動かしている間は待つ（動かし終わってから書き出す）
            updateSegment();
            // 鳴らしている方式を先に
            std::vector<int> order;
            if (selected >= 0)
                order.push_back(selected);
            for (int i = 0; i < (int) Method::count; ++i)
                if (i != selected)
                    order.push_back(i);
            for (const int i : order)
            {
                if (threadShouldExit() || ! pendingFileEmpty())
                    break;
                auto& row = rows[(size_t) i];
                const int version = row.wanted.load();
                if (version == row.rendered)
                    continue;
                Globals g;
                MethodParams p;
                {
                    const juce::ScopedLock sl(paramLock);
                    g = globalsSnapshot;
                    p = row.params;
                }
                Segment seg;
                {
                    const juce::ScopedLock sl(bufferLock);
                    seg = segment;
                }
                if (seg.material == nullptr || ! covers(seg, g))
                    break;   // 範囲が変わった。次の回で切り出し直す
                if (needsAnalysis(row.method) && ! seg.analysed)
                    continue;
                row.cancel = false;
                const auto local = toSegment(g, seg);
                const auto t0 = juce::Time::getMillisecondCounterHiRes();
                auto out = std::make_shared<juce::AudioBuffer<float>>(render(row.method, *seg.material, local, p, outRate, row.cancel));
                if (row.cancel || version != row.wanted.load())
                    continue;
                const float gain = matchGain(*out, *seg.material, local);
                {
                    const juce::ScopedLock sl(bufferLock);
                    row.buffer = out;
                    row.matchGain = gain;
                    row.rendered = version;
                    row.seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
                }
                if (i == selected)
                    juce::MessageManager::callAsync([this, i] { select(i, false); });
            }
        }
    }

    // 切り出した素材が今の範囲に使えるか（解析が済んでいれば、中に収まる範囲には使い回す）
    static bool covers(const Segment& seg, const Globals& g)
    {
        if (g.from < seg.from - 1e-12 || g.to > seg.to + 1e-12)
            return false;
        return seg.analysed || (g.from == seg.wantFrom && g.to == seg.wantTo);
    }

    // 元の素材の割合 → 切り出した素材の割合
    static Globals toSegment(Globals g, const Segment& seg)
    {
        const double span = seg.to - seg.from;
        g.from = (g.from - seg.from) / span;
        g.to = (g.to - seg.from) / span;
        g.loopFrom = (g.loopFrom - seg.from) / span;
        g.loopTo = (g.loopTo - seg.from) / span;
        return g;
    }

    void updateSegment()
    {
        Globals g;
        {
            const juce::ScopedLock sl(paramLock);
            g = globalsSnapshot;
        }
        Segment seg;
        {
            const juce::ScopedLock sl(bufferLock);
            seg = segment;
        }
        if (seg.material == nullptr || ! covers(seg, g))
        {
            // 範囲を切り出し、解析を頼み直す
            const auto& a = source->audio;
            const double n = a.getNumSamples();
            const double margin = 0.1 * source->sampleRate;
            const int s0 = juce::jmax(0, (int) std::floor(g.from * n - margin));
            const int s1 = juce::jmin((int) n, (int) std::ceil(g.to * n + margin));
            auto m = std::make_shared<Material>();
            m->audio.setSize(a.getNumChannels(), juce::jmax(1, s1 - s0));
            for (int c = 0; c < a.getNumChannels(); ++c)
                m->audio.copyFrom(c, 0, a, c, s0, juce::jmax(1, s1 - s0));
            m->sampleRate = source->sampleRate;
            seg = {};
            seg.material = m;
            seg.from = s0 / n;
            seg.to = s1 / n;
            seg.wantFrom = g.from;
            seg.wantTo = g.to;
            seg.id = ++segmentCounter;
            {
                const juce::ScopedLock sl(bufferLock);
                segment = seg;
            }
            analyser.request(m, seg.id);
            markRows(false);
        }
        else if (! seg.analysed)
        {
            if (auto done = analyser.take(seg.id))
            {
                seg.material = done;
                seg.analysed = true;
                {
                    const juce::ScopedLock sl(bufferLock);
                    segment = seg;
                }
                markRows(true);
            }
        }
    }

    // 書き出し直しを頼む（onlyAnalysed なら解析の要る方式だけ）
    void markRows(bool onlyAnalysed)
    {
        for (auto& r : rows)
            if (! onlyAnalysed || needsAnalysis(r.method))
            {
                r.wanted++;
                r.cancel = true;
            }
    }

    bool pendingFileEmpty()
    {
        const juce::ScopedLock sl(paramLock);
        return pendingFile == juce::File();
    }

    void readFile(const juce::File& file)
    {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr)
        {
            setStatusAsync(file.getFileName() + U8(" を読めませんでした"));
            return;
        }
        auto m = std::make_shared<Material>();
        const int channels = juce::jmin(2, (int) reader->numChannels);
        const int n = (int) juce::jmin<juce::int64>(reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
        m->audio.setSize(channels, n);
        reader->read(&m->audio, 0, n, 0, true, channels > 1);
        m->sampleRate = reader->sampleRate;
        source = m;
        {
            const juce::ScopedLock sl(paramLock);   // 新しい素材は全体から（画面のつまみは下の callAsync で合わせる）
            globalsSnapshot.from = 0.0;
            globalsSnapshot.to = 1.0;
        }
        {
            const juce::ScopedLock sl(bufferLock);
            segment = {};
            for (auto& r : rows)
                r.buffer = nullptr;   // 前の素材の音を鳴らさない
        }
        // String::formatted は UTF-8 の書式を読めないので、つないで作る
        const auto name = file.getFileName() + U8("（") + juce::String(n / m->sampleRate, 2) + U8(" 秒、") + juce::String((int) m->sampleRate) + U8(" Hz）");
        std::shared_ptr<const juce::AudioBuffer<float>> audio(m, &m->audio);   // 素材の音は読んだあと変えない
        juce::MessageManager::callAsync([this, name, audio, rate = m->sampleRate] {
            fileLabel.setText(name, juce::dontSendNotification);
            waveform.setAudio(audio, rate);
            loaded = true;
            // 新しい素材は全体から（ループと候補も消す）
            sourceSeconds = audio->getNumSamples() / rate;
            loopFrom = loopTo = 0.0;
            loopOn.setToggleState(false, juce::dontSendNotification);
            candidates.clear();
            currentCandidate = -1;
            globals[4]->setValue(0.0, juce::dontSendNotification);
            globals[5]->setValue(100.0, juce::dontSendNotification);
            player.rewind();
            changed(-1);
            select(selected < 0 ? 0 : selected.load(), false);
        });
    }

    // 音量をそろえる：範囲の元の音（Resample の ±0）の RMS に合わせる
    static float matchGain(const juce::AudioBuffer<float>& b, const Material& m, const Globals& g)
    {
        const auto& a = m.audio;
        const int from = (int) (g.from * a.getNumSamples()), to = (int) (g.to * a.getNumSamples());
        double ref = 0.0, out = 0.0;
        for (int i = from; i < to; ++i)
            ref += (double) a.getSample(0, i) * a.getSample(0, i);
        ref /= juce::jmax(1, to - from);
        for (int i = 0; i < b.getNumSamples(); ++i)
            out += (double) b.getSample(0, i) * b.getSample(0, i);
        out /= juce::jmax(1, b.getNumSamples());
        if (out <= 1e-12 || ref <= 1e-12)
            return 1.0f;
        return (float) juce::jlimit(0.1, 10.0, std::sqrt(ref / out));
    }

    void setStatusAsync(const juce::String& s)
    {
        juce::MessageManager::callAsync([this, s] { statusLabel.setText(s, juce::dontSendNotification); });
    }

    void timerCallback() override
    {
        for (auto& r : rows)
        {
            juce::String s;
            {
                const juce::ScopedLock sl(bufferLock);
                if (! loaded)
                    s = "";
                else if (needsAnalysis(r.method) && ! segment.analysed)
                    s = U8("解析待ち…（解析が済むと書き出します）");
                else if (r.rendered != r.wanted.load())
                    s = U8("書き出し中…");
                else if (r.buffer != nullptr)
                    s = juce::String(r.buffer->getNumSamples() / outRate, 2) + U8(" 秒（書き出し ") + juce::String(r.seconds, 1) + U8(" 秒）")
                        + (levelMatch.getToggleState() ? juce::String::formatted("  %+.1f dB", juce::Decibels::gainToDecibels(r.matchGain))
                                                       : juce::String());
            }
            r.status->setText(s, juce::dontSendNotification);
        }
        repaint();
    }

    void saveWavs()
    {
        if (! loaded)
            return;
        const auto g = readGlobals();
        const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("madizer_lab");
        dir.createDirectory();
        const auto tag = lastFile.getFileNameWithoutExtension()
                         + juce::String::formatted("_key%+d_speed%d_keep%d", (int) g.semitones, (int) std::lround(g.speed * 100),
                                                   (int) std::lround(g.keep * 100));
        int written = 0;
        juce::WavAudioFormat wav;
        for (auto& r : rows)
        {
            std::shared_ptr<const juce::AudioBuffer<float>> b;
            float gain = 1.0f;
            {
                const juce::ScopedLock sl(bufferLock);
                b = r.buffer;
                gain = levelMatch.getToggleState() ? r.matchGain : 1.0f;
            }
            if (b == nullptr)
                continue;
            juce::AudioBuffer<float> copy(*b);
            copy.applyGain(gain);
            auto f = dir.getChildFile(tag + "_" + methodFileName(r.method) + ".wav");
            f.deleteFile();
            if (auto stream = f.createOutputStream())
            {
                const auto options = juce::AudioFormatWriterOptions {}.withSampleRate(outRate).withNumChannels(2).withBitsPerSample(24);
                std::unique_ptr<juce::OutputStream> out(stream.release());
                if (auto writer = wav.createWriterFor(out, options))
                {
                    writer->writeFromAudioSampleBuffer(copy, 0, copy.getNumSamples());
                    ++written;
                }
            }
        }
        statusLabel.setText(juce::String(written) + U8(" 個の WAV を書き出しました：") + dir.getFullPathName(), juce::dontSendNotification);
    }

    juce::AudioFormatManager formats;
    juce::AudioDeviceManager deviceManager;
    juce::AudioSourcePlayer sourcePlayer;
    Player player;
    WaveformView waveform;
    juce::ToggleButton loopOn;
    juce::ComboBox finderBox, cyclesBox;
    juce::TextButton detectButton, prevButton, nextButton;
    juce::Label candidateLabel;
    std::array<std::unique_ptr<juce::Slider>, 3> loopSliders;   // 鳴らす長さ、FADE、継ぎ目
    std::array<std::unique_ptr<juce::Label>, 5> loopLabels;
    juce::ComboBox loopModeBox;
    std::array<std::unique_ptr<juce::Slider>, 2> templateSliders;   // 区間の最短、ならす幅
    std::array<std::unique_ptr<juce::Label>, 3> templateLabels;
    double loopFrom = 0.0, loopTo = 0.0, sourceSeconds = 0.0;   // ループ（素材の長さに対する割合）
    struct FoundLoop
    {
        double from = 0.0, to = 0.0;
        int cycles = 0;
        float score = 0.0f;
    };
    std::vector<FoundLoop> candidates;
    int currentCandidate = -1;
    juce::TextButton open, save;
    juce::ToggleButton levelMatch, loopToggle;
    juce::Label fileLabel, statusLabel;
    std::vector<std::unique_ptr<juce::Slider>> globals;
    std::vector<std::unique_ptr<juce::Label>> globalLabels;
    std::array<Row, (size_t) Method::count> rows;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastFile, pendingFile;
    juce::CriticalSection paramLock, bufferLock;
    Globals globalsSnapshot;
    std::shared_ptr<const Material> source;   // 読んだ素材全体（書き出しのスレッドだけが触る）
    Segment segment;                          // bufferLock で守る
    int segmentCounter = 0;
    Analyser analyser;
    std::atomic<bool> loaded { false };
    std::atomic<int> selected { -1 };
    const double outRate = 48000.0;
};

class LabApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "MADIZER Lab"; }
    const juce::String getApplicationVersion() override { return "0.1"; }
    void initialise(const juce::String& commandLine) override
    {
        juce::LookAndFeel::getDefaultLookAndFeel().setDefaultSansSerifTypefaceName(fontName);
        window = std::make_unique<Window>();
        auto file = juce::File::createFileWithoutCheckingPath(commandLine.unquoted().trim());
        if (commandLine.isNotEmpty() && file.existsAsFile())
            window->content->filesDropped({ file.getFullPathName() }, 0, 0);
    }
    void shutdown() override { window.reset(); }

private:
    struct Window : public juce::DocumentWindow
    {
        Window() : juce::DocumentWindow(U8("MADIZER Lab（再生方式の聞き比べ）"), juce::Colour(0xff15171b), juce::DocumentWindow::allButtons)
        {
            content = new MainComponent();
            setContentOwned(content, true);
            setUsingNativeTitleBar(true);
            setResizable(true, false);
            centreWithSize(getWidth(), getHeight());
            setVisible(true);
            content->grabKeyboardFocus();
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
        MainComponent* content = nullptr;
    };
    std::unique_ptr<Window> window;
};
} // namespace lab

// MADIZER の部品はプラグインの設定（JucePlugin_Build_Standalone）でできているので、START_JUCE_APPLICATION は WinMain を作らない。
// 中身の 2 つを直接書く
JUCE_CREATE_APPLICATION_DEFINE(lab::LabApplication)
JUCE_MAIN_FUNCTION_DEFINITION
