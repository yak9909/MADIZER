#pragma once

#include <memory>

namespace madizer
{
// ボイス 1 つのタイムストレッチ（Signalsmith Stretch、MIT。設計書 2026-12-12-playback-rework-design.md §1-3）。
// 高さ（transpose）と長さ（入力と出力の数の比）を別々に決め、フォルマントを保つ・動かす。
// 入力は素材の音を 1 サンプルずつ（ホストのサンプルレートに変換して）ボイスが詰め、出力はホストのサンプルレートで読む。
// 確保はすべて prepare で行い、オーディオスレッドでは確保しない
class Stretcher
{
public:
    Stretcher();
    ~Stretcher();
    Stretcher(Stretcher&&) noexcept;   // ボイスを値で動かせるように（テストの startedVoice など）
    Stretcher& operator=(Stretcher&&) noexcept;
    void prepare(double hostRate);   // メッセージスレッド（Engine::prepare）
    // モノラル（1 チャンネルで計算し、右も左と同じ）かステレオか。鳴らし始め（start の前）に決める。初期はステレオ
    void setStereo(bool stereo);
    bool isStereo() const;
    static constexpr int maxInput = 1 << 15;   // 1 回に詰められる入力の数（チャンネルごと）

    float* input(int channel);                 // 入力を詰める所（2 チャンネル）
    const float* output(int channel) const;    // process のあとの出力
    // 鳴らし始め：今の速さで、出力の頭を素材の頭にそろえるために要る入力の数
    int startLength(double playbackRate) const;
    // 鳴らし始め：startLength 個の入力を詰めてから呼ぶ（中で一度ブロックを計算する）
    void start(int inputCount);
    // inputCount 個の入力から outputCount 個を出す（outputCount は maxOutput まで）
    static constexpr int maxOutput = 4096;
    void process(int inputCount, int outputCount);
    int outputLatency() const;
    int inputLatency() const;   // 入力側の遅れ（入力のサンプル）

    void setTranspose(double factor, float tonalityLimit = 0.0f);
    // フォルマント：compensate なら高さを変えても保ち、factor 倍に動かす。base は声の高さの目安（入力の 1 サンプルあたりの周期数、0 なら自動）
    void setFormant(double factor, bool compensate, double base);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace madizer
