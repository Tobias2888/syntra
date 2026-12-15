#include "ui/Preferences.h"

namespace syntra
{
namespace
{
    constexpr const char* kLanguageKey = "language";
    constexpr const char* kFollowModeKey = "followMode";
    constexpr const char* kPlaysSelectedPanelKey = "playsSelectedPanel";
    constexpr const char* kScaleKey = "interfaceScale";
    constexpr int kSmallestScale = 80;
    constexpr int kLargestScale = 200;
} // namespace

Preferences Preferences::load (const juce::PropertiesFile& file)
{
    Preferences result;
    const int language = file.getIntValue (kLanguageKey, static_cast<int> (result.language));
    const int followMode = file.getIntValue (kFollowModeKey, static_cast<int> (result.followMode));
    result.language = static_cast<LanguageChoice> (juce::jlimit (0, static_cast<int> (LanguageChoice::German), language));
    result.followMode = static_cast<FollowMode> (juce::jlimit (0, static_cast<int> (FollowMode::Start), followMode));
    result.playsSelectedPanel = file.getBoolValue (kPlaysSelectedPanelKey, result.playsSelectedPanel);
    result.scalePercent = juce::jlimit (kSmallestScale, kLargestScale, file.getIntValue (kScaleKey, result.scalePercent));
    return result;
}

void Preferences::store (juce::PropertiesFile& file) const
{
    file.setValue (kLanguageKey, static_cast<int> (language));
    file.setValue (kFollowModeKey, static_cast<int> (followMode));
    file.setValue (kPlaysSelectedPanelKey, playsSelectedPanel);
    file.setValue (kScaleKey, scalePercent);
}

Language Preferences::getLanguage() const
{
    if (language == LanguageChoice::System)
        return getSystemLanguage();

    return language == LanguageChoice::German ? Language::German : Language::English;
}

bool doesScaleFitScreen (int scalePercent)
{
    if (scalePercent <= 100)
        return true;

    const juce::Desktop& desktop = juce::Desktop::getInstance();
    const juce::Displays::Display* display = desktop.getDisplays().getPrimaryDisplay();
    if (display == nullptr)
        return false;

    const double ratio = static_cast<double> (desktop.getGlobalScaleFactor()) * 100.0 / scalePercent;
    const juce::Rectangle<double> area = display->userBounds.toDouble() * ratio;
    return area.getWidth() >= kMinimumWindowWidth && area.getHeight() >= kMinimumWindowHeight;
}
} // namespace syntra
