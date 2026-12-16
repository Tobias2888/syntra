#pragma once

#include "ui/Localisation.h"
#include "ui/Recording.h"
#include "ui/ScrollOptions.h"
#include "ui/StretchOptions.h"
#include "ui/TimeGrid.h"

#include <juce_data_structures/juce_data_structures.h>

namespace syntra
{
enum class LanguageChoice
{
    System,
    English,
    German
};

struct Preferences
{
    LanguageChoice language = LanguageChoice::System;
    FollowMode followMode = FollowMode::Centre;
    bool playsSelectedPanel = true;
    bool hidesInactiveWindows = true;
    bool asksBeforeDeleting = false;
    ScrollOptions scrolling;
    int scalePercent = 100;
    bool spacePauses = false;
    bool matchesTempo = true;
    StretchOptions stretching;
    int velocityHeight = 72;
    bool knowsMonitoring = false;
    bool findsPlugins = true;
    juce::StringArray pluginFolders;
    juce::File projectFolder = getDefaultProjectFolder();
    RecordingOptions recording;

    static juce::File getDefaultProjectFolder();

    static Preferences load (const juce::PropertiesFile& file);
    void store (juce::PropertiesFile& file) const;
    Language getLanguage() const;
};

constexpr int kMinimumWindowWidth = 1180;
constexpr int kMinimumWindowHeight = 700;

bool doesScaleFitScreen (int scalePercent);
} // namespace syntra
