#include "core/Pitch.h"

#include <cmath>

namespace madizer
{
float computeSemitoneOffset(const PitchSettings& s, int midiNote, float pitchBend)
{
    const float bend = pitchBend >= 0.0f ? pitchBend * s.bendUpSemitones : pitchBend * s.bendDownSemitones;
    return (float) (midiNote - s.rootNote) * s.keytrack + (float) (s.octave * 12 + s.semitone) + s.coarseSemitones
         + s.fineCents / 100.0f + bend;
}

double playbackRatio(float semitoneOffset, double materialSampleRate, double hostSampleRate)
{
    return std::pow(2.0, (double) semitoneOffset / 12.0) * materialSampleRate / hostSampleRate;
}

float normalizePitchWheel(int value14bit)
{
    const int v = value14bit - 8192;
    return v >= 0 ? (float) v / 8191.0f : (float) v / 8192.0f;
}
} // namespace madizer
