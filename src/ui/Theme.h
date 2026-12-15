#pragma once

#include <juce_graphics/juce_graphics.h>

#include <array>
#include <optional>

namespace syntra
{
enum ThemeColour : int
{
    themeBackground = 0x5359000,
    themePanel,
    themePanelHeader,
    themeCanvas,
    themeCanvasAlt,
    themeGrid,
    themeGridStrong,
    themeControl,
    themeOutline,
    themeText,
    themeTextDim,
    themeAccent,
    themeAccentText,
    themeMeter,
    themeMeterHigh,
    themeWarning,
    themeColourEnd
};

class Theme
{
public:
    static constexpr int kNumColours = themeColourEnd - themeBackground;

    static std::optional<Theme> fromJson (const juce::String& json);
    static Theme createDark();

    const juce::String& getName() const noexcept { return name; }
    juce::Colour get (ThemeColour id) const noexcept { return colours[static_cast<size_t> (id - themeBackground)]; }

private:
    Theme() = default;

    juce::String name;
    std::array<juce::Colour, static_cast<size_t> (kNumColours)> colours;
};
} // namespace syntra
