#pragma once

namespace madizer
{
// 区間の曲がり具合（D-077）。画面の LfoShape::curve と同じ式：(e^(p t) − 1) / (e^p − 1)。|p| がとても小さければ直線
float adsrCurve(float t, float power);

struct AdsrSettings
{
    float attackSec = 0.012f, decaySec = 0.32f, sustainLevel = 0.72f, releaseSec = 0.18f;
    float attackCurve = 0.0f, decayCurve = 0.0f, releaseCurve = 0.0f;   // -10〜10。0 で直線
    bool operator==(const AdsrSettings&) const = default;
};

// ENV 1（音量。D-010）。各区間は「始まりの値 + (終わりの値 − 始まりの値) × adsrCurve(進み具合, カーブ)」。
// Attack は今の値から 1 へ、Decay は 1 からサステインへ、Release は noteOff したときの値から 0 へ。
// 時間 0 の区間は、次の next() で終わりの値になる
class Adsr
{
public:
    enum class Stage { Idle, Attack, Decay, Sustain, Release };
    void setSampleRate(double sr) { sampleRate = sr; }
    void setSettings(const AdsrSettings& s) { settings = s; }
    void noteOn();
    void noteOff();
    void reset();
    float next();
    Stage stage() const { return current; }
    bool isActive() const { return current != Stage::Idle; }
    float level() const { return value; }

private:
    void enter(Stage s);
    double lengthOf(Stage s) const;

    double sampleRate = 44100.0;
    AdsrSettings settings;
    Stage current = Stage::Idle;
    float value = 0.0f, startLevel = 0.0f;
    double position = 0.0;   // 区間の中で進んだサンプル数
};
} // namespace madizer
