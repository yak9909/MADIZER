#pragma once

namespace madizer
{
// ピッチ（05 §3.2、§3.3）。範囲は段階 1 の暫定値（Q-502）
struct PitchSettings
{
    int rootNote = 60;              // リージョンの基準ピッチ。段階 1 では 60 に固定
    float keytrack = 1.0f;          // 0 か 1（Q-506 は段階 3）
    int octave = 0;                 // OCT
    int semitone = 0;               // SEM
    float fineCents = 0.0f;         // FIN
    float coarseSemitones = 0.0f;   // CRS
    float bendUpSemitones = 4.0f;   // D-012
    float bendDownSemitones = 4.0f; // 下方向の大きさ（正の値）
};

// pitchBend は -1〜+1
float computeSemitoneOffset(const PitchSettings& s, int midiNote, float pitchBend);
double playbackRatio(float semitoneOffset, double materialSampleRate, double hostSampleRate);
float normalizePitchWheel(int value14bit);   // 8192 → 0、16383 → +1、0 → -1
} // namespace madizer
