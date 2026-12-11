#include "core/MaterialPool.h"

namespace madizer
{
namespace
{
// original の [start, end) を写した素材を作る。範囲は収め、長さは 1 以上にする
MaterialPtr makeMaterial(MaterialId id, int version, juce::String name, juce::File file, double sampleRate,
                         std::shared_ptr<const juce::AudioBuffer<float>> original, juce::int64 start, juce::int64 end)
{
    const juce::int64 total = original->getNumSamples();
    if (end < start)
        std::swap(start, end);
    start = juce::jlimit<juce::int64>(0, juce::jmax<juce::int64>(0, total - 1), start);
    end = juce::jlimit<juce::int64>(juce::jmin(total, start + 1), total, end);

    auto m = std::make_shared<Material>();
    m->id = id;
    m->version = version;
    m->name = std::move(name);
    m->sourceFile = std::move(file);
    m->sampleRate = sampleRate;
    m->original = std::move(original);
    m->cropStart = start;
    m->cropEnd = end;
    const int channels = m->original->getNumChannels();
    m->audio.setSize(channels, (int) (end - start));
    for (int c = 0; c < channels; ++c)
        m->audio.copyFrom(c, 0, *m->original, c, (int) start, (int) (end - start));
    return m;
}

std::shared_ptr<const juce::AudioBuffer<float>> share(juce::AudioBuffer<float> audio)
{
    return std::make_shared<const juce::AudioBuffer<float>>(std::move(audio));
}
} // namespace

MaterialId MaterialPool::add(juce::String name, juce::File file, double sampleRate, juce::AudioBuffer<float> audio)
{
    const auto id = nextId++;
    const juce::int64 length = audio.getNumSamples();
    materials[id] = makeMaterial(id, ++nextVersion, std::move(name), std::move(file), sampleRate, share(std::move(audio)), 0, length);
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
    const juce::int64 length = audio.getNumSamples();
    retired.push_back(it->second);
    it->second = makeMaterial(id, ++nextVersion, std::move(name), std::move(file), sampleRate, share(std::move(audio)), 0, length);
    return true;
}

bool MaterialPool::recrop(MaterialId id, juce::int64 start, juce::int64 end)
{
    const auto it = materials.find(id);
    if (it == materials.end())
        return false;
    const auto& old = *it->second;
    auto next = makeMaterial(id, ++nextVersion, old.name, old.sourceFile, old.sampleRate, old.original, start, end);
    retired.push_back(it->second);
    it->second = std::move(next);
    return true;
}

void MaterialPool::collectGarbage()
{
    std::erase_if(retired, [](const MaterialPtr& m) { return m.use_count() == 1; });
}
} // namespace madizer
