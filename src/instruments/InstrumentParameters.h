#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <vector>

namespace syntra
{
struct InstrumentParameter
{
    const char* id;
    const char* name;
    float minimum;
    float maximum;
    float interval;
    float centre;
    float initial;
    const char* unit;
    const char* choices;
};

struct InstrumentPreset
{
    const char* name;
    std::vector<std::pair<const char*, float>> values;
};

class PresetInstrument
{
public:
    virtual ~PresetInstrument() = default;

    virtual juce::StringArray listPresets() const = 0;
    virtual juce::String getPresetGroup (int presetIndex) const
    {
        juce::ignoreUnused (presetIndex);
        return {};
    }
    virtual void applyPreset (int presetIndex) = 0;
    virtual const juce::String& getPresetName() const noexcept = 0;
};

juce::AudioProcessorValueTreeState::ParameterLayout createInstrumentLayout (const InstrumentParameter* parameters, size_t count);
juce::StringArray getInstrumentPresetNames (const std::vector<InstrumentPreset>& presets);
void applyInstrumentPreset (juce::AudioProcessorValueTreeState& state, const InstrumentParameter* parameters, size_t count,
                            const InstrumentPreset& preset);

inline float wrap (float phase) noexcept { return phase >= 1.0f ? phase - 1.0f : phase; }

inline float smoothStep (float phase, float step) noexcept
{
    if (phase < step)
    {
        const float t = phase / step;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - step)
    {
        const float t = (phase - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }

    return 0.0f;
}

inline juce::uint32 nextRandom (juce::uint32& state) noexcept
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

inline float toBipolar (juce::uint32 value) noexcept { return static_cast<float> (value >> 8) / 8388608.0f - 1.0f; }
} // namespace syntra
