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
    static std::optional<Theme> fromJson (const juce::String& json, const Theme& fallback);
    static Theme createDark();
    static Theme createLight();

    const juce::String& getName() const noexcept { return name; }
    void setName (const juce::String& newName) { name = newName; }
    juce::Colour get (ThemeColour id) const noexcept { return colours[static_cast<size_t> (id - themeBackground)]; }
    void set (ThemeColour id, juce::Colour colour) { colours[static_cast<size_t> (id - themeBackground)] = colour; }
    bool isLight() const { return get (themePanel).getPerceivedBrightness() > 0.5f; }
    juce::String toJson() const;

    bool operator== (const Theme&) const = default;

private:
    Theme() = default;

    static std::optional<Theme> parse (const juce::String& json, const Theme* fallback);

    juce::String name;
    std::array<juce::Colour, static_cast<size_t> (kNumColours)> colours;
};
} // namespace syntra
