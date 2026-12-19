#include "ui/Preferences.h"

#include "io/AppSettings.h"

namespace syntra
{
namespace
{
    constexpr const char* kLanguageKey = "language";
    constexpr const char* kDefaultVolumeKey = "defaultVolume";
    constexpr int kLowestDefaultVolume = -24;
    constexpr const char* kFollowModeKey = "followMode";
    constexpr const char* kNotesFollowModeKey = "notesFollowMode";
    constexpr int kSameFollowMode = -1;
    constexpr const char* kPlaysSelectedPanelKey = "playsSelectedPanel";
    constexpr const char* kAsksBeforeDeletingKey = "asksBeforeDeleting";
    constexpr const char* kSavesSoundsKey = "saveSoundsInSongs";
    constexpr const char* kLoopsFromStartPointKey = "loopsFromStartPoint";
    constexpr const char* kSlicesOnceKey = "slicesOnce";
    constexpr const char* kStretchesTogetherKey = "stretchNotesTogether";
    constexpr const char* kHidesWindowsKey = "hideInactiveWindows";
    constexpr const char* kScrollValuesKey = "scrollChangesValues";
    constexpr const char* kScrollNumbersKey = "scrollNumbers";
    constexpr const char* kScrollKnobsKey = "scrollKnobs";
    constexpr const char* kScrollSlidersKey = "scrollSliders";
    constexpr const char* kScaleKey = "interfaceScale";
    constexpr const char* kThemeKey = "theme";
    constexpr const char* kKeymapKey = "keymap";
    constexpr const char* kIsSetUpKey = "firstStartDone";
    constexpr const char* kSpacePausesKey = "spacePauses";
    constexpr const char* kMatchesTempoKey = "matchesTempo";
    constexpr const char* kStretchSoundsKey = "stretchSounds";
    constexpr const char* kStretchPatternsKey = "stretchPatterns";
    constexpr const char* kVelocityHeightKey = "velocityHeight";
    constexpr const char* kKnowsMonitoringKey = "knowsMonitoring";
    constexpr const char* kFindsPluginsKey = "findPluginsAtStart";
    constexpr const char* kPluginFoldersKey = "pluginFolders";
    constexpr const char* kProjectFolderKey = "projectFolder";
    constexpr const char* kAlternativeFoldersKey = "alternativeFolders";
    constexpr const char* kMergesFoldersKey = "mergeFoldersAtStart";
    constexpr const char* kRecordMetronomeKey = "recordMetronome";
    constexpr const char* kRecordOthersKey = "recordPlaysOthers";
    constexpr const char* kRecordStartsKey = "recordStartsPlaying";
    constexpr const char* kRecordReplacesKey = "recordReplaces";
    constexpr const char* kRecordCountInKey = "recordCountIn";
    constexpr const char* kRecordQuantizeKey = "recordQuantize";
    constexpr const char* kAutosaveKey = "autosaveMinutes";
    constexpr const char* kSendsReportsKey = "sendCrashReports";
    constexpr const char* kKnowsReportsKey = "knowsCrashReports";
    constexpr const char* kAsksAfterCrashKey = "askAfterCrash";
    constexpr int kMaximumCountIn = 2;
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
    const int notesFollowMode = file.getIntValue (kNotesFollowModeKey, kSameFollowMode);
    if (juce::isPositiveAndNotGreaterThan (notesFollowMode, static_cast<int> (FollowMode::Start)))
    {
        result.notesFollowMode = static_cast<FollowMode> (notesFollowMode);
    }
    result.playsSelectedPanel = file.getBoolValue (kPlaysSelectedPanelKey, result.playsSelectedPanel);
    result.hidesInactiveWindows = file.getBoolValue (kHidesWindowsKey, result.hidesInactiveWindows);
    result.asksBeforeDeleting = file.getBoolValue (kAsksBeforeDeletingKey, result.asksBeforeDeleting);
    result.savesSounds = file.getBoolValue (kSavesSoundsKey, result.savesSounds);
    result.loopsFromStartPoint = file.getBoolValue (kLoopsFromStartPointKey, result.loopsFromStartPoint);
    result.slicesOnce = file.getBoolValue (kSlicesOnceKey, result.slicesOnce);
    result.stretchesTogether = file.getBoolValue (kStretchesTogetherKey, result.stretchesTogether);
    ScrollOptions& scrolling = result.scrolling;
    scrolling.enabled = file.getBoolValue (kScrollValuesKey, scrolling.enabled);
    scrolling.numbers = file.getBoolValue (kScrollNumbersKey, scrolling.numbers);
    scrolling.knobs = file.getBoolValue (kScrollKnobsKey, scrolling.knobs);
    scrolling.sliders = file.getBoolValue (kScrollSlidersKey, scrolling.sliders);
    result.scalePercent = juce::jlimit (kSmallestScale, kLargestScale, file.getIntValue (kScaleKey, result.scalePercent));
    result.theme = file.getValue (kThemeKey, result.theme);
    const int keymap = file.getIntValue (kKeymapKey, static_cast<int> (result.keymap));
    result.keymap = static_cast<Keymap> (juce::jlimit (0, static_cast<int> (Keymap::FlStudio), keymap));
    result.isSetUp = file.getBoolValue (kIsSetUpKey, result.isSetUp);
    result.defaultVolume = juce::jlimit (kLowestDefaultVolume, 0, file.getIntValue (kDefaultVolumeKey, result.defaultVolume));
    result.spacePauses = file.getBoolValue (kSpacePausesKey, result.spacePauses);
    result.matchesTempo = file.getBoolValue (kMatchesTempoKey, result.matchesTempo);
    result.stretching.sounds = file.getValue (kStretchSoundsKey, result.stretching.sounds);
    result.stretching.patterns = file.getValue (kStretchPatternsKey, result.stretching.patterns);
    result.velocityHeight = file.getIntValue (kVelocityHeightKey, result.velocityHeight);
    result.knowsMonitoring = file.getBoolValue (kKnowsMonitoringKey, result.knowsMonitoring);
    result.findsPlugins = file.getBoolValue (kFindsPluginsKey, result.findsPlugins);
    result.pluginFolders = juce::StringArray::fromLines (file.getValue (kPluginFoldersKey));
    result.pluginFolders.removeEmptyStrings();
    const juce::String folder = file.getValue (kProjectFolderKey);
    if (juce::File::isAbsolutePath (folder))
    {
        result.projectFolder = juce::File (folder);
    }
    for (const juce::String& alternative : juce::StringArray::fromLines (file.getValue (kAlternativeFoldersKey)))
    {
        if (juce::File::isAbsolutePath (alternative))
        {
            result.alternativeFolders.addIfNotAlreadyThere (alternative);
        }
    }
    result.mergesFolders = file.getBoolValue (kMergesFoldersKey, result.mergesFolders);
    result.autosaveMinutes = juce::jlimit (0, kLongestAutosaveMinutes, file.getIntValue (kAutosaveKey, result.autosaveMinutes));
    result.sendsCrashReports = file.getBoolValue (kSendsReportsKey, result.sendsCrashReports);
    result.knowsCrashReports = file.getBoolValue (kKnowsReportsKey, result.knowsCrashReports);
    result.asksAfterCrash = file.getBoolValue (kAsksAfterCrashKey, result.asksAfterCrash);
    result.runsMcp = file.getBoolValue (AppSettings::kMcpEnabledKey, result.runsMcp);

    RecordingOptions& recording = result.recording;
    recording.metronome = file.getBoolValue (kRecordMetronomeKey, recording.metronome);
    recording.playsOtherChannels = file.getBoolValue (kRecordOthersKey, recording.playsOtherChannels);
    recording.startsPlaying = file.getBoolValue (kRecordStartsKey, recording.startsPlaying);
    recording.replacesNotes = file.getBoolValue (kRecordReplacesKey, recording.replacesNotes);
    recording.countInBars = juce::jlimit (0, kMaximumCountIn, file.getIntValue (kRecordCountInKey, recording.countInBars));
    recording.quantizeTicks = juce::jlimit (0, static_cast<int> (kPpq), file.getIntValue (kRecordQuantizeKey, recording.quantizeTicks));
    return result;
}

juce::File Preferences::getDefaultProjectFolder()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("SYNTRA");
}

bool Preferences::isFolderAvailable (const juce::File& folder)
{
    if (folder == getDefaultProjectFolder() && !folder.exists())
        return folder.getParentDirectory().isDirectory();

    return folder.isDirectory() && folder.hasWriteAccess();
}

juce::File Preferences::getActiveProjectFolder() const
{
    if (isFolderAvailable (projectFolder))
        return projectFolder;

    for (const juce::String& alternative : alternativeFolders)
    {
        const juce::File folder (alternative);
        if (isFolderAvailable (folder))
            return folder;
    }

    return projectFolder;
}

juce::StringArray Preferences::getProjectFolders() const
{
    juce::StringArray folders{projectFolder.getFullPathName()};
    folders.addArray (alternativeFolders);
    return folders;
}

juce::File Preferences::getPluginFolder() const { return getActiveProjectFolder().getChildFile ("Plugins"); }

void Preferences::store (juce::PropertiesFile& file) const
{
    file.setValue (kLanguageKey, static_cast<int> (language));
    file.setValue (kFollowModeKey, static_cast<int> (followMode));
    file.setValue (kNotesFollowModeKey, notesFollowMode.has_value() ? static_cast<int> (*notesFollowMode) : kSameFollowMode);
    file.setValue (kPlaysSelectedPanelKey, playsSelectedPanel);
    file.setValue (kHidesWindowsKey, hidesInactiveWindows);
    file.setValue (kAsksBeforeDeletingKey, asksBeforeDeleting);
    file.setValue (kSavesSoundsKey, savesSounds);
    file.setValue (kLoopsFromStartPointKey, loopsFromStartPoint);
    file.setValue (kSlicesOnceKey, slicesOnce);
    file.setValue (kStretchesTogetherKey, stretchesTogether);
    file.setValue (kScrollValuesKey, scrolling.enabled);
    file.setValue (kScrollNumbersKey, scrolling.numbers);
    file.setValue (kScrollKnobsKey, scrolling.knobs);
    file.setValue (kScrollSlidersKey, scrolling.sliders);
    file.setValue (kScaleKey, scalePercent);
    file.setValue (kThemeKey, theme);
    file.setValue (kKeymapKey, static_cast<int> (keymap));
    file.setValue (kIsSetUpKey, isSetUp);
    file.setValue (kDefaultVolumeKey, defaultVolume);
    file.setValue (kSpacePausesKey, spacePauses);
    file.setValue (kMatchesTempoKey, matchesTempo);
    file.setValue (kStretchSoundsKey, stretching.sounds);
    file.setValue (kStretchPatternsKey, stretching.patterns);
    file.setValue (kVelocityHeightKey, velocityHeight);
    file.setValue (kKnowsMonitoringKey, knowsMonitoring);
    file.setValue (kFindsPluginsKey, findsPlugins);
    file.setValue (kPluginFoldersKey, pluginFolders.joinIntoString ("\n"));
    file.setValue (kProjectFolderKey, projectFolder == getDefaultProjectFolder() ? juce::String() : projectFolder.getFullPathName());
    file.setValue (kAlternativeFoldersKey, alternativeFolders.joinIntoString ("\n"));
    file.setValue (kMergesFoldersKey, mergesFolders);
    file.setValue (kAutosaveKey, autosaveMinutes);
    file.setValue (kSendsReportsKey, sendsCrashReports);
    file.setValue (kKnowsReportsKey, knowsCrashReports);
    file.setValue (kAsksAfterCrashKey, asksAfterCrash);
    file.setValue (AppSettings::kMcpEnabledKey, runsMcp);
    file.setValue (kRecordMetronomeKey, recording.metronome);
    file.setValue (kRecordOthersKey, recording.playsOtherChannels);
    file.setValue (kRecordStartsKey, recording.startsPlaying);
    file.setValue (kRecordReplacesKey, recording.replacesNotes);
    file.setValue (kRecordCountInKey, recording.countInBars);
    file.setValue (kRecordQuantizeKey, recording.quantizeTicks);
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
