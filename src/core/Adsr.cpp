#include "core/Adsr.h"

#include <algorithm>
#include <cmath>

namespace madizer
{
float adsrCurve(float t, float power)
{
    if (std::abs(power) < 1e-4f)
        return t;
    return (float) ((std::exp((double) power * t) - 1.0) / (std::exp((double) power) - 1.0));
}

void Adsr::noteOn()
{
    enter(Stage::Attack);
}

void Adsr::noteOff()
{
    if (current != Stage::Idle)
        enter(Stage::Release);
}

void Adsr::reset()
{
    current = Stage::Idle;
    value = 0.0f;
}

void Adsr::enter(Stage s)
{
    current = s;
    startLevel = value;
    position = 0.0;
}

double Adsr::lengthOf(Stage s) const
{
    switch (s)
    {
        case Stage::Attack: return settings.attackSec * sampleRate;
        case Stage::Decay: return settings.decaySec * sampleRate;
        case Stage::Release: return settings.releaseSec * sampleRate;
        default: return 0.0;
    }
}

float Adsr::next()
{
    const auto segment = [this](float from, float to, float curve, Stage after) {
        const double length = lengthOf(current);
        position += 1.0;
        if (length < 1.0 || position >= length)
        {
            value = to;
            enter(after);
            value = to;
        }
        else
            value = from + (to - from) * adsrCurve((float) (position / length), curve);
    };

    switch (current)
    {
        case Stage::Idle:
            value = 0.0f;
            break;
        case Stage::Attack:
            segment(startLevel, 1.0f, settings.attackCurve, Stage::Decay);
            break;
        case Stage::Decay:
            segment(1.0f, settings.sustainLevel, settings.decayCurve, Stage::Sustain);
            break;
        case Stage::Sustain:
            value = settings.sustainLevel;
            break;
        case Stage::Release:
            segment(startLevel, 0.0f, settings.releaseCurve, Stage::Idle);
            break;
    }
    return value;
}
} // namespace madizer
