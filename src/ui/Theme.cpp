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

std::optional<Theme> Theme::parse (const juce::String& json, const Theme* fallback)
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
        const bool isValid = value.length() == 8 && value.containsOnly ("0123456789abcdefABCDEF");
        if (!isValid && fallback == nullptr)
            return std::nullopt;

        theme.colours[i] = isValid ? juce::Colour::fromString (value) : fallback->colours[i];
    }

    return theme;
}

std::optional<Theme> Theme::fromJson (const juce::String& json) { return parse (json, nullptr); }

std::optional<Theme> Theme::fromJson (const juce::String& json, const Theme& fallback) { return parse (json, &fallback); }

juce::String Theme::toJson() const
{
    juce::DynamicObject::Ptr values = new juce::DynamicObject();
    for (size_t i = 0; i < kColourNames.size(); ++i)
    {
        values->setProperty (kColourNames[i], colours[i].toDisplayString (true).toLowerCase());
    }

    juce::DynamicObject::Ptr root = new juce::DynamicObject();
    root->setProperty ("name", name);
    root->setProperty ("colours", juce::var (values.get()));
    return juce::JSON::toString (juce::var (root.get()));
}

Theme Theme::createDark()
{
    std::optional<Theme> theme = fromJson (juce::String::fromUTF8 (syntraResources::dark_json, syntraResources::dark_jsonSize));
    jassert (theme.has_value());
    return theme.value_or (Theme());
}

Theme Theme::createLight()
{
    std::optional<Theme> theme = fromJson (juce::String::fromUTF8 (syntraResources::light_json, syntraResources::light_jsonSize));
    jassert (theme.has_value());
    return theme.value_or (Theme());
}
} // namespace syntra
