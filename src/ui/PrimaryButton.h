#pragma once

#include "ui/Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace syntra
{
class PrimaryButton final : public juce::TextButton
{
public:
    explicit PrimaryButton (const juce::String& title) : TextButton (title) { useThemeColours(); }

    void lookAndFeelChanged() override { useThemeColours(); }

private:
    void useThemeColours()
    {
        setColour (buttonColourId, findColour (themeAccent));
        setColour (textColourOffId, findColour (themeAccentText));
    }
};
} // namespace syntra
