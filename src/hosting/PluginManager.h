#pragma once
// Plugin discovery and creation (Session A, M4). One instance per process: PluginManager::getInstance().
// Formats: VST3 and LV2 (JUCE), CLAP (own host, added separately). Scanning runs in the `syntra-scanner`
// helper process, so a plugin that crashes while being scanned cannot take SYNTRA down.
//
// processorType for plugins: "plugin:<format>:<fileOrIdentifier>:<uniqueId>" (fileOrIdentifier may contain ':').

#include "hosting/PluginDocuments.h"
#include "hosting/WindowsPlugins.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>

namespace syntra
{
class AppSettings;

class PluginManager : private juce::DeletedAtShutdown
{
public:
    /** Created on first use, deleted when JUCE shuts down (before static destructors). Message thread. */
    static PluginManager& getInstance();
    ~PluginManager() override;

    juce::AudioPluginFormatManager& getFormatManager() noexcept { return formatManager; }
    juce::KnownPluginList& getKnownPluginList() noexcept { return knownPlugins; }

    static juce::String processorTypeFor (const juce::PluginDescription&);
    /** Splits a plugin processorType; false if it is not one. */
    static bool parseProcessorType (const juce::String& type, juce::String& format, juce::String& fileOrIdentifier, int& uniqueId);

    struct ScanResult
    {
        juce::Array<juce::PluginDescription> found;
        juce::String error; // empty on success
    };

    /** Scans one plugin file/identifier in the helper process (falls back to in-process if no helper is found). */
    ScanResult scanFile (const juce::String& formatName, const juce::String& fileOrIdentifier, int timeoutMs = 60000);

    /** Scans the default plugin folders of all formats (plus `extraFolders`). Files already known and unchanged are
        skipped. Returns the number of new plugin types. `progress` (may be null) gets (done, total, current file). */
    int scanAll (const juce::StringArray& extraFolders = {}, std::function<void (int, int, const juce::String&)> progress = nullptr);

    juce::StringArray findPluginFiles (juce::AudioPluginFormat& format, const juce::StringArray& extraFolders);
    bool hasWindowsPlugins (const juce::StringArray& extraFolders);
    bool isWindowsPlugin (const juce::String& processorType) const;
    void removeMissingPlugins();
    const WindowsPlugins& getWindowsPlugins() const noexcept { return windowsPlugins; }

    /** Creates a plugin instance for a processorType (message thread). nullptr + error if it cannot be loaded. */
    std::unique_ptr<juce::AudioPluginInstance> createInstance (const juce::String& processorType, juce::String& error);

    /** Goes up whenever plugins are found or loaded from the settings. Lets callers retry a missing plugin only when
        something changed. Message thread. */
    int getPluginListVersion() const noexcept { return listVersion; }

    /** Path of the scanner helper; by default `syntra-scanner` next to the running executable. */
    void setScannerExecutable (const juce::File& f) { scanner = f; }
    juce::File getScannerExecutable() const;

    void loadFrom (AppSettings&);
    void saveTo (AppSettings&) const;

private:
    PluginManager();
    juce::StringArray getEnvironment (const juce::String& fileOrIdentifier) const;

    /** LV2 plugins are identified by URI; remember which bundle folder each URI came from so it can be loaded
        again even outside the standard LV2 folders. Discovery only reads the bundle's TTL files (no plugin code). */
    void loadLv2Bundle (const juce::String& bundlePath);

    juce::AudioPluginFormatManager formatManager;
    juce::KnownPluginList knownPlugins;
    juce::File scanner;
    WindowsPlugins windowsPlugins;
    PluginDocuments pluginDocuments;
    std::map<juce::String, juce::String> lv2Bundles; // URI -> bundle path
    int listVersion = 0;
    static PluginManager* instance;

    JUCE_DECLARE_NON_COPYABLE (PluginManager)
};
} // namespace syntra
