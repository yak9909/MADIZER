#include "plugin/ParamBridge.h"
#include "plugin/Parameters.h"

namespace params = madizer::params;
using madizer::gui::envscale::Adsr;

namespace
{
// パラメータの刻み（ms は 1、サステインは 0.01）より細かい違いは同じとみなす
bool same(const Adsr& a, const Adsr& b)
{
    const auto near = [](double x, double y, double tolerance) { return std::abs(x - y) <= tolerance; };
    return near(a.attack, b.attack, 0.5) && near(a.decay, b.decay, 0.5) && near(a.sustain, b.sustain, 0.005)
        && near(a.release, b.release, 0.5) && near(a.attackCurve, b.attackCurve, 1e-3)
        && near(a.decayCurve, b.decayCurve, 1e-3) && near(a.releaseCurve, b.releaseCurve, 1e-3);
}
} // namespace

ParamBridge::ParamBridge(juce::AudioProcessorValueTreeState& s, madizer::gui::EnvPanel& e) : state(s), env(e)
{
    pullFromParameters();
    startTimerHz(30);
}

ParamBridge::~ParamBridge()
{
    stopTimer();
}

Adsr ParamBridge::fromParameters() const
{
    const auto v = [this](const char* id) { return (double) state.getRawParameterValue(id)->load(); };
    return { v(params::attack), v(params::decay), v(params::sustain), v(params::release),
             v(params::attackCurve), v(params::decayCurve), v(params::releaseCurve) };
}

void ParamBridge::toParameters(const Adsr& e)
{
    const auto write = [this](const char* id, double value) {
        auto* p = state.getParameter(id);
        const float normalised = p->convertTo0to1((float) value);
        if (std::abs(p->getValue() - normalised) < 1e-7f)
            return;
        p->beginChangeGesture();
        p->setValueNotifyingHost(normalised);
        p->endChangeGesture();
    };
    write(params::attack, e.attack);
    write(params::decay, e.decay);
    write(params::sustain, e.sustain);
    write(params::release, e.release);
    write(params::attackCurve, e.attackCurve);
    write(params::decayCurve, e.decayCurve);
    write(params::releaseCurve, e.releaseCurve);
}

void ParamBridge::pullFromParameters()
{
    last = fromParameters();
    env.setSet(env.getShownSet(), last);
}

void ParamBridge::sync()
{
    const auto gui = env.getSet(env.getShownSet());
    if (!same(gui, last))
    {
        toParameters(gui);
        last = gui;
        return;
    }
    const auto fromHost = fromParameters();
    if (!same(fromHost, last))
    {
        env.setSet(env.getShownSet(), fromHost);
        last = fromHost;
    }
}
