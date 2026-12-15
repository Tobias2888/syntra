#pragma once

#include "ui/ClipActions.h"
#include "ui/Theme.h"

namespace syntra
{
class StretchSettings final : public juce::Component
{
public:
    explicit StretchSettings (UiContext& context);

    juce::ComboBox& getSoundModes() { return sounds.modes; }
    juce::ComboBox& getPatternModes() { return patterns.modes; }

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    struct Row
    {
        juce::ComboBox modes;
        juce::String description;
    };

    void setUp (Row& row, bool isPattern);
    void paintRow (juce::Graphics& g, const Row& row, const juce::String& title) const;

    UiContext& context;
    Row sounds;
    Row patterns;
};
} // namespace syntra
