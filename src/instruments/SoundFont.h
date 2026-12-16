#pragma once

#include "instruments/SampleProgram.h"

#include <juce_core/juce_core.h>

#include <array>
#include <map>

namespace syntra
{
class SoundFont final
{
public:
    struct Preset
    {
        int bank = 0;
        int program = 0;
        int firstBag = 0;
        int endBag = 0;
    };

    explicit SoundFont (const juce::File& file);

    bool isValid() const noexcept { return !presets.empty(); }
    const std::vector<Preset>& getPresets() const noexcept { return presets; }
    std::shared_ptr<SampleProgram> load (int bank, int program) const;

private:
    static constexpr int kNumGenerators = 61;

    struct Generators
    {
        std::array<int, kNumGenerators> values{};
        std::array<bool, kNumGenerators> given{};
    };

    struct Generator
    {
        int type = 0;
        int amount = 0;
    };

    struct Instrument
    {
        int firstBag = 0;
        int endBag = 0;
    };

    struct SampleHeader
    {
        juce::int64 start = 0;
        juce::int64 end = 0;
        juce::int64 loopStart = 0;
        juce::int64 loopEnd = 0;
        int rate = 44100;
        int key = 60;
        int correction = 0;
        int type = 1;
    };

    using AudioCache = std::map<int, std::shared_ptr<const juce::AudioBuffer<float>>>;

    void readPresetData (juce::InputStream& stream, juce::int64 end);
    static Generators applyBag (const std::vector<int>& bags, const std::vector<Generator>& generators, int bag, Generators zone);
    void addRegion (const Generators& instrument, const Generators& preset, juce::InputStream& stream, AudioCache& audio,
                    SampleProgram& program) const;
    std::shared_ptr<const juce::AudioBuffer<float>> readAudio (int sample, juce::InputStream& stream, AudioCache& audio) const;

    juce::File file;
    juce::int64 audioStart = 0;
    juce::int64 audioLength = 0;
    std::vector<Preset> presets;
    std::vector<Instrument> instruments;
    std::vector<int> presetBags;
    std::vector<int> instrumentBags;
    std::vector<Generator> presetGenerators;
    std::vector<Generator> instrumentGenerators;
    std::vector<SampleHeader> samples;
};
} // namespace syntra
