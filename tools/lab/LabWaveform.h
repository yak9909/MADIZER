#pragma once

// Lab の素材の波形：ドラッグで範囲（FROM〜TO）を切り取り、クリックで再生位置を変える。ホイールで拡大縮小
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace lab
{
class WaveformView : public juce::Component
{
public:
    // 範囲が動いた（final は手を離したとき）。値は素材の長さに対する割合
    std::function<void(double from, double to, bool final)> onRangeChanged;
    // クリックした所（素材の長さに対する割合）
    std::function<void(double position)> onSeek;
    // 今の再生位置（素材の長さに対する割合。鳴っていなければ負）
    std::function<double()> getPlayPosition;

    void setAudio(std::shared_ptr<const juce::AudioBuffer<float>> a, double rate)
    {
        audio = std::move(a);
        sampleRate = rate;
        peaksMin.clear();
        peaksMax.clear();
        peak = 1e-6f;
        if (audio != nullptr)
        {
            const int n = audio->getNumSamples();
            const int blocks = (n + blockSize - 1) / blockSize;
            peaksMin.assign((size_t) blocks, 0.0f);
            peaksMax.assign((size_t) blocks, 0.0f);
            for (int b = 0; b < blocks; ++b)
            {
                float lo = 0.0f, hi = 0.0f;
                for (int i = b * blockSize; i < juce::jmin(n, (b + 1) * blockSize); ++i)
                {
                    const float v = sampleAt(i);
                    lo = juce::jmin(lo, v);
                    hi = juce::jmax(hi, v);
                }
                peaksMin[(size_t) b] = lo;
                peaksMax[(size_t) b] = hi;
                peak = juce::jmax(peak, -lo, hi);
            }
        }
        viewStart = 0.0;
        viewEnd = 1.0;
        repaint();
    }

    void setRange(double f, double t)
    {
        from = f;
        to = t;
        repaint();
    }

    void paint(juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour(juce::Colour(0xff1d2026));
        g.fillRect(area);
        if (audio == nullptr || audio->getNumSamples() == 0)
        {
            g.setColour(juce::Colours::grey);
            g.drawText(juce::String::fromUTF8("素材を読むと波形が出ます"), getLocalBounds(), juce::Justification::centred);
            return;
        }
        const int w = getWidth();
        const float mid = area.getCentreY(), half = (area.getHeight() * 0.5f - 16.0f) / peak;   // 素材の最大値で高さをそろえる
        const double n = audio->getNumSamples();
        const double spp = (viewEnd - viewStart) * n / juce::jmax(1, w);   // 1 px あたりのサンプル数

        // 範囲の外は暗く
        const float xf = (float) toX(from), xt = (float) toX(to);
        g.setColour(juce::Colour(0xff262b33));
        g.fillRect(juce::Rectangle<float>(xf, 0.0f, xt - xf, area.getHeight()).getIntersection(area));

        // 波形：1 px に 1 サンプルより細かいときはサンプルを線でつなぎ、ほかは最小・最大
        if (spp < 1.0)
        {
            const int i0 = juce::jmax(0, (int) std::floor(viewStart * n) - 1);
            const int i1 = juce::jmin((int) n - 1, (int) std::ceil(viewEnd * n) + 1);
            juce::Path line;
            g.setColour(juce::Colour(0xff8fa8c8));
            for (int i = i0; i <= i1; ++i)
            {
                const auto pt = juce::Point<float>((float) toX(i / n), mid - sampleAt(i) * half);
                if (i == i0)
                    line.startNewSubPath(pt);
                else
                    line.lineTo(pt);
                if (spp < 0.12)
                    g.fillEllipse(pt.x - 2.0f, pt.y - 2.0f, 4.0f, 4.0f);
            }
            g.strokePath(line, juce::PathStrokeType(1.3f));
        }
        else
        for (int x = 0; x < w; ++x)
        {
            const double s0 = (viewStart + (viewEnd - viewStart) * x / w) * n;
            const double s1 = s0 + spp;
            float lo = 0.0f, hi = 0.0f;
            if (spp >= blockSize)
            {
                for (int b = (int) (s0 / blockSize); b < juce::jmin((int) peaksMin.size(), (int) std::ceil(s1 / blockSize)); ++b)
                {
                    lo = juce::jmin(lo, peaksMin[(size_t) b]);
                    hi = juce::jmax(hi, peaksMax[(size_t) b]);
                }
            }
            else
            {
                const int i0 = juce::jlimit(0, (int) n - 1, (int) s0);
                const int i1 = juce::jlimit(i0 + 1, (int) n, (int) std::ceil(s1) + 1);
                lo = hi = sampleAt(i0);
                for (int i = i0; i < i1; ++i)
                {
                    lo = juce::jmin(lo, sampleAt(i));
                    hi = juce::jmax(hi, sampleAt(i));
                }
            }
            const bool inside = x >= xf && x <= xt;
            g.setColour(inside ? juce::Colour(0xff8fa8c8) : juce::Colour(0xff4a5361));
            g.drawVerticalLine(x, mid - hi * half, mid - lo * half + 1.0f);
        }

        // 範囲の端
        g.setColour(juce::Colour(0xffe0b050));
        g.fillRect(xf - 1.0f, 0.0f, 2.0f, area.getHeight());
        g.fillRect(xt - 1.0f, 0.0f, 2.0f, area.getHeight());

        // 再生位置
        if (getPlayPosition)
        {
            const double p = getPlayPosition();
            if (p >= 0.0)
            {
                g.setColour(juce::Colours::white);
                g.fillRect((float) toX(p) - 0.5f, 0.0f, 1.5f, area.getHeight());
            }
        }

        // 時刻
        g.setFont(juce::FontOptions(12.0f));
        g.setColour(juce::Colours::lightgrey);
        const double len = n / sampleRate;
        g.drawText(seconds(viewStart * len), 6, 2, 120, 14, juce::Justification::centredLeft);
        g.drawText(seconds(viewEnd * len), w - 126, 2, 120, 14, juce::Justification::centredRight);
        g.setColour(juce::Colour(0xffe0b050));
        g.drawText(juce::String::fromUTF8("範囲 ") + seconds(from * len) + juce::String::fromUTF8(" 〜 ") + seconds(to * len)
                       + juce::String::fromUTF8("（") + seconds((to - from) * len) + juce::String::fromUTF8("）"),
                   0, getHeight() - 15, w, 14, juce::Justification::centred);
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        setMouseCursor(edgeAt(e.x) != Drag::none ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (audio == nullptr)
            return;
        downX = e.x;
        drag = edgeAt(e.x);
        if (drag == Drag::none)
            drag = Drag::pending;
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (audio == nullptr || drag == Drag::none)
            return;
        const double p = toPosition(e.x);
        if (drag == Drag::pending)
        {
            if (std::abs(e.x - downX) < 4)
                return;
            drag = Drag::create;
            anchor = toPosition(downX);
        }
        const double minLength = juce::jmin(0.5, 0.01 * sampleRate / audio->getNumSamples());   // 10 ms より短くしない
        if (drag == Drag::from)
            from = juce::jlimit(0.0, to - minLength, p);
        else if (drag == Drag::to)
            to = juce::jlimit(from + minLength, 1.0, p);
        else if (drag == Drag::create)
        {
            from = juce::jmin(anchor, p);
            to = juce::jmax(anchor, p);
            if (to - from < minLength)
                to = juce::jmin(1.0, from + minLength), from = to - minLength;
        }
        if (onRangeChanged)
            onRangeChanged(from, to, false);
        repaint();
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (audio == nullptr)
            return;
        if (drag == Drag::pending)
        {
            if (onSeek)
                onSeek(toPosition(e.x));
        }
        else if (drag != Drag::none && onRangeChanged)
            onRangeChanged(from, to, true);
        drag = Drag::none;
    }

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        viewStart = 0.0;
        viewEnd = 1.0;
        repaint();
    }

    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        if (audio == nullptr)
            return;
        const double span = viewEnd - viewStart;
        if (std::abs(wheel.deltaX) > std::abs(wheel.deltaY) || e.mods.isShiftDown())   // 横に送る
        {
            const double d = -(std::abs(wheel.deltaX) > std::abs(wheel.deltaY) ? wheel.deltaX : wheel.deltaY) * span * 0.5;
            const double s = juce::jlimit(0.0, 1.0 - span, viewStart + d);
            viewStart = s;
            viewEnd = s + span;
        }
        else
        {
            const double at = toPosition(e.x);
            const double minSpan = juce::jmin(1.0, 0.25 * juce::jmax(1, getWidth()) / audio->getNumSamples());   // 1 px に 1/4 サンプルまで
            const double newSpan = juce::jlimit(minSpan, 1.0, span * (wheel.deltaY > 0 ? 0.8 : 1.25));
            const double ratio = (at - viewStart) / span;
            viewStart = juce::jlimit(0.0, 1.0 - newSpan, at - ratio * newSpan);
            viewEnd = viewStart + newSpan;
        }
        repaint();
    }

private:
    enum class Drag
    {
        none,
        pending,   // 押しただけ（動かさずに離せば再生位置）
        create,
        from,
        to
    };

    float sampleAt(int i) const
    {
        float v = 0.0f;
        for (int c = 0; c < audio->getNumChannels(); ++c)
            v += audio->getSample(c, i);
        return v / (float) audio->getNumChannels();
    }

    double toX(double p) const { return (p - viewStart) / (viewEnd - viewStart) * getWidth(); }
    double toPosition(int x) const { return juce::jlimit(0.0, 1.0, viewStart + (viewEnd - viewStart) * x / juce::jmax(1, getWidth())); }

    Drag edgeAt(int x) const
    {
        if (audio == nullptr)
            return Drag::none;
        const double df = std::abs(x - toX(from)), dt = std::abs(x - toX(to));
        if (juce::jmin(df, dt) > 6.0)
            return Drag::none;
        return df <= dt ? Drag::from : Drag::to;
    }

    juce::String seconds(double s) const { return juce::String(s, 3) + "s"; }

    static constexpr int blockSize = 256;
    std::shared_ptr<const juce::AudioBuffer<float>> audio;
    double sampleRate = 44100.0;
    std::vector<float> peaksMin, peaksMax;
    float peak = 1e-6f;
    double from = 0.0, to = 1.0, viewStart = 0.0, viewEnd = 1.0, anchor = 0.0;
    int downX = 0;
    Drag drag = Drag::none;
};
} // namespace lab
