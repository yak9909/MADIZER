#include "gui/FxPage.h"
#include "gui/FxParams.h"
#include "gui/Layout.h"

namespace madizer::gui
{
FxPage::FxPage()
{
    setComponentID("page-fx");

    // チェーンは saveState で A/B に入れる（PRE と同じ理由で、中の部品は値の集め方から外す）
    for (juce::Component* c : { (juce::Component*) &voicePanel, (juce::Component*) &masterPanel, (juce::Component*) &stack })
    {
        c->getProperties().set("ab-skip", true);
        addAndMakeVisible(c);
    }

    // 初めの状態（見本）：ボイスFX に Saturation、マスターFX に Compressor と Reverb
    voice.add(PreOp::saturation, PreStage::voiceFx);
    master.add(PreOp::compressor, PreStage::masterFx);
    master.add(PreOp::reverb, PreStage::masterFx);

    stack.setStages(PreStage::voiceFx, "VOICE FX", PreStage::masterFx);

    // どちらかのチェーンで選ぶと、もう片方の選択を外し、設定の欄のその帯に印を付ける
    voicePanel.onSelect = [this](int index) {
        if (index >= 0)
            masterPanel.select(-1);
        stack.setSelected(PreStage::voiceFx, index);
    };
    masterPanel.onSelect = [this](int index) {
        if (index >= 0)
            voicePanel.select(-1);
        stack.setSelected(PreStage::masterFx, index);
    };
    stack.onSelect = [this](PreStage stage, int index) {
        panelFor(stage).select(index);
        panelFor(stage == PreStage::voiceFx ? PreStage::masterFx : PreStage::voiceFx).select(-1);
    };
    voicePanel.onChanged = [this] { chainsChanged(); };
    masterPanel.onChanged = [this] { chainsChanged(); };
    stack.onMove = [this](PreStage stage, int from, int insertIndex) { panelFor(stage).moveStep(from, insertIndex); };
    stack.onToggled = [this] {
        voicePanel.setChain(&voice);
        masterPanel.setChain(&master);
    };

    voicePanel.setChain(&voice);
    masterPanel.setChain(&master);
    chainsChanged();
}

void FxPage::assignUids()
{
    for (auto* chain : { &voice, &master })
        for (int i = 0; i < chain->size(); ++i)
            if (chain->step(i).uid == 0)
                chain->step(i).uid = nextUid++;
}

void FxPage::dropDeadLinks()
{
    auto* hub = findModulationHub(*this);
    if (hub == nullptr)
        return;
    juce::StringArray alive;
    for (auto [chain, stage] : { std::pair { &voice, PreStage::voiceFx }, { &master, PreStage::masterFx } })
        for (int i = 0; i < chain->size(); ++i)
            for (auto& p : fxparams::paramsOf(chain->step(i).op))
                alive.add(fxparams::modTarget(stage, chain->step(i).uid, p));
    juce::StringArray dead;
    for (auto& l : hub->matrix.all())
        if (fxparams::isFxTarget(l.target) && !alive.contains(l.target))
            dead.addIfNotAlreadyThere(l.target);
    for (auto& t : dead)
        hub->matrix.removeAllTo(t);
    if (!dead.isEmpty())
        hub->changed();
}

void FxPage::chainsChanged()
{
    assignUids();
    stack.setChains(&voice, &master, "MASTER FX");
    stack.setSelected(voicePanel.getSelected() >= 0 ? PreStage::voiceFx : PreStage::masterFx,
                      voicePanel.getSelected() >= 0 ? voicePanel.getSelected() : masterPanel.getSelected(), false);
    dropDeadLinks();
}

juce::var FxPage::saveState() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty("voice", voice.toVar());
    o->setProperty("master", master.toVar());
    o->setProperty("nextUid", nextUid);
    return juce::var(o);
}

void FxPage::loadState(const juce::var& state)
{
    voice.fromVar(state["voice"]);
    master.fromVar(state["master"]);
    nextUid = juce::jmax(nextUid, (int) state.getProperty("nextUid", 1));
    voicePanel.setChain(&voice);
    masterPanel.setChain(&master);
    voicePanel.select(-1);
    masterPanel.select(-1);
    assignUids();
    stack.setChains(&voice, &master, "MASTER FX");
    // モジュレーションの一覧は A/B で一緒に戻るので、ここでは外さない
}

void FxPage::paint(juce::Graphics& g)
{
    paintPanelSurfaces(g, *this);
}

void FxPage::resized()
{
    using namespace layout;
    // 08 と 10 §3.5.1 の予定どおり：左に VOICE FX、右に MASTER FX、中央に設定（音の流れの順に左から右）
    auto area = getLocalBounds().reduced(margin);
    voicePanel.setBounds(area.removeFromLeft(fxChainColumn));
    area.removeFromLeft(gap);
    masterPanel.setBounds(area.removeFromRight(fxChainColumn));
    area.removeFromRight(gap);
    stack.setBounds(area);
}
} // namespace madizer::gui
