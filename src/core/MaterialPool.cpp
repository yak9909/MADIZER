#include "core/MaterialPool.h"

namespace madizer
{
namespace
{
MaterialPtr makeMaterial(MaterialId id, juce::String name, juce::File file, double sampleRate, juce::AudioBuffer<float> audio)
{
    auto m = std::make_shared<Material>();
    m->id = id;
    m->name = std::move(name);
    m->sourceFile = std::move(file);
    m->sampleRate = sampleRate;
    m->audio = std::move(audio);
    return m;
}
} // namespace

MaterialId MaterialPool::add(juce::String name, juce::File file, double sampleRate, juce::AudioBuffer<float> audio)
{
    const auto id = nextId++;
    materials[id] = makeMaterial(id, std::move(name), std::move(file), sampleRate, std::move(audio));
    return id;
}

MaterialPtr MaterialPool::get(MaterialId id) const
{
    const auto it = materials.find(id);
    return it == materials.end() ? nullptr : it->second;
}

bool MaterialPool::replace(MaterialId id, juce::File file, double sampleRate, juce::AudioBuffer<float> audio)
{
    const auto it = materials.find(id);
    if (it == materials.end())
        return false;
    auto name = file.getFileName();
    retired.push_back(it->second);
    it->second = makeMaterial(id, std::move(name), std::move(file), sampleRate, std::move(audio));
    return true;
}

void MaterialPool::collectGarbage()
{
    std::erase_if(retired, [](const MaterialPtr& m) { return m.use_count() == 1; });
}
} // namespace madizer
