#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
void paintThemePreview (juce::Graphics& g, juce::Rectangle<float> area, const Theme& theme);

class ThemeCard final : public juce::Button
{
public:
    static constexpr int kLabelHeight = 26;

    ThemeCard (const juce::String& title, const Theme& theme);

    void setTheme (const Theme& newTheme);
    void setTitle (const juce::String& title);

private:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override;

    Theme theme;
};
} // namespace syntra
