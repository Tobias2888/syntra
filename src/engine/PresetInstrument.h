#pragma once

#include <juce_core/juce_core.h>

namespace syntra
{
/** A built-in instrument with ready-made sounds. Lives here so that code without the instruments (the MCP tools) can
    use it; find it with a dynamic_cast from the processor. */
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

    /** False while the instrument is silent because its recorded sounds are missing. */
    virtual bool isLoaded() const noexcept { return true; }
};
} // namespace syntra
