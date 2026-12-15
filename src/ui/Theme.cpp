#include "ui/Theme.h"

#include "SyntraResources.h"

namespace syntra
{
namespace
{
    constexpr std::array<const char*, static_cast<size_t> (Theme::kNumColours)> kColourNames{
        "background", "panel", "panelHeader", "canvas", "canvasAlt",  "grid",  "gridStrong", "control",
        "outline",    "text",  "textDim",     "accent", "accentText", "meter", "meterHigh",  "warning"};
} // namespace

std::optional<Theme> Theme::fromJson (const juce::String& json)
{
    const juce::var root = juce::JSON::parse (json);
    const juce::var values = root["colours"];
    if (!values.isObject())
        return std::nullopt;

    Theme theme;
    theme.name = root["name"].toString();

    for (size_t i = 0; i < kColourNames.size(); ++i)
    {
        const juce::String value = values[kColourNames[i]].toString();
        if (value.length() != 8 || !value.containsOnly ("0123456789abcdefABCDEF"))
            return std::nullopt;

        theme.colours[i] = juce::Colour::fromString (value);
    }

    return theme;
}

Theme Theme::createDark()
{
    std::optional<Theme> theme = fromJson (juce::String::fromUTF8 (syntraResources::dark_json, syntraResources::dark_jsonSize));
    jassert (theme.has_value());
    return theme.value_or (Theme());
}
} // namespace syntra
