#pragma once

#include "ui/Localisation.h"
#include "ui/Recording.h"
#include "ui/ScrollOptions.h"
#include "ui/Shortcuts.h"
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
    std::optional<FollowMode> notesFollowMode;
    bool playsSelectedPanel = true;
    bool hidesInactiveWindows = true;
    bool asksBeforeDeleting = false;
    bool savesSounds = true;
    bool loopsFromStartPoint = true;
    bool slicesOnce = true;
    bool stretchesTogether = true;
    ScrollOptions scrolling;
    int scalePercent = 100;
    juce::String theme = "dark";
    Keymap keymap = Keymap::Modern;
    int defaultVolume = -4;
    bool isSetUp = false;
    bool spacePauses = true;
    bool matchesTempo = true;
    StretchOptions stretching;
    int velocityHeight = 72;
    bool knowsMonitoring = false;
    bool findsPlugins = true;
    juce::StringArray pluginFolders;
    juce::File projectFolder = getDefaultProjectFolder();
    juce::StringArray alternativeFolders;
    bool mergesFolders = false;
    RecordingOptions recording;
    bool runsMcp = false;
    int autosaveMinutes = 2;
    bool sendsCrashReports = false;
    bool knowsCrashReports = false;
    bool asksAfterCrash = true;

    static juce::File getDefaultProjectFolder();
    static bool isFolderAvailable (const juce::File& folder);
    juce::File getActiveProjectFolder() const;
    juce::StringArray getProjectFolders() const;
    juce::File getPluginFolder() const;

    static Preferences load (const juce::PropertiesFile& file);
    void store (juce::PropertiesFile& file) const;
    Language getLanguage() const;
    bool canSendCrashReports() const { return sendsCrashReports && knowsCrashReports; }
};

constexpr int kLongestAutosaveMinutes = 120;
constexpr int kMinimumWindowWidth = 1180;
constexpr int kMinimumWindowHeight = 700;

bool doesScaleFitScreen (int scalePercent);
} // namespace syntra
