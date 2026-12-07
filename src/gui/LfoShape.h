#pragma once

#include <juce_core/juce_core.h>

#include <cmath>
#include <vector>

// LFO の形（09 §3.3、10 §3.5.1。Vital の LFO と同じく、点と、点の間のカーブで描く。D-070）。
// x は 1 周期の中の位置（0〜1）、y は値（0〜1。1 が上）。最初の点は x = 0、最後の点は x = 1 に固定する。
namespace madizer::gui
{
class LfoShape
{
public:
    struct Point
    {
        double x = 0.0, y = 0.0;
    };

    enum Preset { sine = 0, triangle, sawDown, sawUp, square };
    static juce::StringArray presetNames() { return { "Sine", "Triangle", "Saw Down", "Saw Up", "Square" }; }

    static constexpr double maxPower = 10.0;

    LfoShape() { *this = preset(sine); }

    static LfoShape preset(int kind)
    {
        LfoShape s { Empty {} };
        const auto add = [&s](double x, double y, double power) {
            s.points.push_back({ x, y });
            s.powers.push_back(power);
        };
        switch (kind)
        {
            case triangle: add(0.0, 0.5, 0.0); add(0.25, 1.0, 0.0); add(0.75, 0.0, 0.0); add(1.0, 0.5, 0.0); break;
            case sawDown:  add(0.0, 1.0, 0.0); add(1.0, 0.0, 0.0); break;
            case sawUp:    add(0.0, 0.0, 0.0); add(1.0, 1.0, 0.0); break;
            case square:   add(0.0, 1.0, 0.0); add(0.5, 1.0, 0.0); add(0.5, 0.0, 0.0); add(1.0, 0.0, 0.0); break;
            default:
                // サイン：4 つの区間のカーブで近づける（区間の中ほどで、サインとの差は 0.01 ほど）
                add(0.0, 0.5, -1.8); add(0.25, 1.0, 1.8); add(0.5, 0.5, -1.8); add(0.75, 0.0, 1.8); add(1.0, 0.5, 0.0);
                break;
        }
        s.powers.pop_back(); // 区間の数は点の数 - 1
        return s;
    }

    // 区間の中の進み方。power が 0 なら直線、マイナスは始めに速く、プラスは終わりに速く進む（Vital と同じ考え方）
    static double curve(double t, double power)
    {
        if (std::abs(power) < 1e-4)
            return t;
        return (std::exp(power * t) - 1.0) / (std::exp(power) - 1.0);
    }

    int numPoints() const { return (int) points.size(); }
    const Point& point(int i) const { return points[(size_t) i]; }
    double power(int segment) const { return powers[(size_t) segment]; }

    // x を含む区間の番号
    int segmentAt(double x) const
    {
        for (int i = 0; i + 1 < numPoints(); ++i)
            if (x < points[(size_t) i + 1].x || i + 2 == numPoints())
                return i;
        return 0;
    }

    double valueAt(double phase) const
    {
        const double x = phase - std::floor(phase);
        const int i = segmentAt(x);
        const auto& a = points[(size_t) i];
        const auto& b = points[(size_t) i + 1];
        const double width = b.x - a.x;
        if (width <= 1e-9)
            return b.y;
        return a.y + (b.y - a.y) * curve((x - a.x) / width, powers[(size_t) i]);
    }

    // 区間の真ん中の点（カーブを曲げる丸を置く位置）
    Point segmentHandle(int segment) const
    {
        const auto& a = points[(size_t) segment];
        const auto& b = points[(size_t) segment + 1];
        const double t = 0.5;
        return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * curve(t, powers[(size_t) segment]) };
    }

    // 点を足す（ダブルクリック）。足した点の番号を返す。分けた区間は 2 つとも直線にする
    int addPoint(double x, double y)
    {
        x = juce::jlimit(0.0, 1.0, x);
        y = juce::jlimit(0.0, 1.0, y);
        const int seg = segmentAt(x);
        const int index = seg + 1;
        points.insert(points.begin() + index, { juce::jlimit(points[(size_t) seg].x, points[(size_t) seg + 1].x, x), y });
        powers[(size_t) seg] = 0.0;
        powers.insert(powers.begin() + seg + 1, 0.0);
        return index;
    }

    // 点を消す（点をダブルクリック）。両端の点は消さない
    bool removePoint(int i)
    {
        if (i <= 0 || i >= numPoints() - 1)
            return false;
        points.erase(points.begin() + i);
        powers.erase(powers.begin() + i);
        powers[(size_t) i - 1] = 0.0;
        return true;
    }

    // 点を動かす。x は隣の点を越えない。両端の点は x を動かさない
    void movePoint(int i, double x, double y)
    {
        auto& p = points[(size_t) i];
        if (i == 0)
            x = 0.0;
        else if (i == numPoints() - 1)
            x = 1.0;
        else
            x = juce::jlimit(points[(size_t) i - 1].x, points[(size_t) i + 1].x, x);
        p = { x, juce::jlimit(0.0, 1.0, y) };
    }

    void setPower(int segment, double p) { powers[(size_t) segment] = juce::jlimit(-maxPower, maxPower, p); }

    // 格子に寄せる（cells は格子の数。Alt を押している間は寄せない）
    static double snap(double v, int cells) { return cells <= 0 ? v : std::round(v * cells) / cells; }

    juce::var toVar() const
    {
        juce::Array<juce::var> list;
        for (size_t i = 0; i < points.size(); ++i)
            list.add(juce::Array<juce::var> { points[i].x, points[i].y, i < powers.size() ? powers[i] : 0.0 });
        return list;
    }

    void fromVar(const juce::var& v)
    {
        auto* list = v.getArray();
        if (list == nullptr || list->size() < 2)
            return;
        points.clear();
        powers.clear();
        for (auto& item : *list)
        {
            points.push_back({ (double) item[0], (double) item[1] });
            powers.push_back((double) item[2]);
        }
        powers.pop_back();
    }

    bool operator==(const LfoShape& other) const
    {
        if (points.size() != other.points.size() || powers != other.powers)
            return false;
        for (size_t i = 0; i < points.size(); ++i)
            if (points[i].x != other.points[i].x || points[i].y != other.points[i].y)
                return false;
        return true;
    }

private:
    struct Empty {};
    explicit LfoShape(Empty) {}   // preset() の中で使う、点のない形（既定のコンストラクタは preset() を呼ぶため）

    std::vector<Point> points;
    std::vector<double> powers;
};
} // namespace madizer::gui
