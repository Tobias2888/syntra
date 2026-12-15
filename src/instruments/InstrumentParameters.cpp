#include "instruments/InstrumentParameters.h"

namespace syntra
{
juce::AudioProcessorValueTreeState::ParameterLayout createInstrumentLayout (const InstrumentParameter* parameters, size_t count)
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    for (size_t i = 0; i < count; ++i)
    {
        const InstrumentParameter& spec = parameters[i];
        const juce::ParameterID id (spec.id, 1);
        if (spec.choices != nullptr)
        {
            layout.add (std::make_unique<juce::AudioParameterChoice> (id, spec.name, juce::StringArray::fromTokens (spec.choices, "|", ""),
                                                                      static_cast<int> (spec.initial)));
            continue;
        }

        juce::NormalisableRange<float> range (spec.minimum, spec.maximum, spec.interval);
        if (spec.centre > 0.0f)
        {
            range.setSkewForCentre (spec.centre);
        }
        layout.add (std::make_unique<juce::AudioParameterFloat> (id, spec.name, range, spec.initial,
                                                                 juce::AudioParameterFloatAttributes().withLabel (spec.unit)));
    }

    return layout;
}

juce::StringArray getInstrumentPresetNames (const std::vector<InstrumentPreset>& presets)
{
    juce::StringArray names;
    for (const InstrumentPreset& preset : presets)
    {
        names.add (preset.name);
    }
    return names;
}

void applyInstrumentPreset (juce::AudioProcessorValueTreeState& state, const InstrumentParameter* parameters, size_t count,
                            const InstrumentPreset& preset)
{
    for (size_t i = 0; i < count; ++i)
    {
        juce::RangedAudioParameter* parameter = state.getParameter (parameters[i].id);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (parameters[i].initial));
    }
    for (const std::pair<const char*, float>& value : preset.values)
    {
        juce::RangedAudioParameter* parameter = state.getParameter (value.first);
        jassert (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value.second));
    }
}
} // namespace syntra
