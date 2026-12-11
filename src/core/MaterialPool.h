#pragma once

#include "core/Material.h"

#include <map>
#include <vector>

namespace madizer
{
// 素材プール（01、D-001）。メッセージスレッドから使う。
// 差し替えた古い素材はすぐには解放せず、退避しておく。鳴っているボイスがまだ持っているかもしれないため
// （オーディオスレッドで最後の参照が消えて解放が起きないようにする）。collectGarbage で、プールしか持っていないものだけ解放する
class MaterialPool
{
public:
    MaterialId add(juce::String name, juce::File file, double sampleRate, juce::AudioBuffer<float> audio);
    MaterialPtr get(MaterialId id) const;   // 無ければ nullptr
    bool replace(MaterialId id, juce::File file, double sampleRate, juce::AudioBuffer<float> audio);
    // 使う範囲だけを変えた素材を作り、同じ ID で入れ替える（D-048。元の音声は共有する）。
    // 範囲は元の音声の中に収め、逆向きなら入れ替え、長さは 1 以上にする
    bool recrop(MaterialId id, juce::int64 start, juce::int64 end);
    void collectGarbage();
    std::size_t size() const { return materials.size(); }
    std::size_t retiredCount() const { return retired.size(); }

private:
    std::map<MaterialId, MaterialPtr> materials;
    std::vector<MaterialPtr> retired;
    MaterialId nextId = 1;
    int nextVersion = 0;
};
} // namespace madizer
