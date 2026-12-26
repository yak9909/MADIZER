#pragma once

#include <algorithm>
#include <cmath>

namespace madizer
{
// Keep sibilants in band when preserving the vocal envelope. Above the
// transition Signalsmith translates frequencies instead of scaling them.
inline float voiceTonalityLimit(double rate, double keep)
{
    if (keep <= 0.0)
        return 0.0f;
    const double limit = std::min(4800.0 / rate, 0.24);
    return (float) (0.5 + (limit - 0.5) * std::min(1.0, keep));
}

template<class Stretch>
void configureVoiceStretch(Stretch& st, int channels, double sampleRate, bool split)
{
    // Four overlaps, with a shorter window for consonants and quick pitch changes.
    st.configure(channels, (int) (sampleRate * 0.080), (int) (sampleRate * 0.020), split);
}

// Reflect only missing pre-roll at the selection edge. The incoming head
// reaches loopStart exactly on the wrap, without shortening the loop.
inline double fadeSource(double pos, double offset, double start)
{
    return start + std::abs(pos - offset - start);
}

template<class Read>
double fadeCorrelation(double end, double length, double fade, double start, int channels, Read read)
{
    // Sum channel energies independently so side information survives even
    // for opposite-polarity stereo. Both channels use the same gains.
    const int step = std::max(1, (int) std::ceil(fade / 1024.0));
    double ab = 0, aa = 0, bb = 0;
    for (double d = 0; d < fade; d += step)
    {
        const double pos = end - fade + d;
        for (int c = 0; c < channels; ++c)
        {
            const double a = read(c, pos), b = read(c, fadeSource(pos, length, start));
            ab += a * b;
            aa += a * a;
            bb += b * b;
        }
    }
    return aa > 1e-12 && bb > 1e-12 ? std::clamp(ab / std::sqrt(aa * bb), 0.0, 1.0) : 0.0;
}
} // namespace madizer
